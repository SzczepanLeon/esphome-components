#include "component.h"

#include "freertos/queue.h"
#include "freertos/task.h"

#define ASSERT(expr, expected, before_exit)                                    \
  {                                                                            \
    auto result = (expr);                                                      \
    if (!!result != expected) {                                                \
      ESP_LOGE(TAG, "Assertion failed: %s -> %d", #expr, (int)(uintptr_t)result);              \
      before_exit;                                                             \
      return;                                                                  \
    }                                                                          \
  }

#define ASSERT_SETUP(expr) ASSERT(expr, 1, this->mark_failed())

namespace esphome {
namespace wmbus_radio {
static const char *TAG = "wmbus";

void Radio::setup() {
  ASSERT_SETUP(this->packet_queue_ = xQueueCreate(3, sizeof(Packet *)));

  // High priority to avoid FIFO overflow (fills in 5.12ms at 100kbps).
  // Pin to core 1 on dual-core to avoid WiFi ISR preemption on core 0.
#if portNUM_PROCESSORS > 1
  ASSERT_SETUP(xTaskCreatePinnedToCore((TaskFunction_t)this->receiver_task, "radio_recv",
                           8 * 1024, this, 24, &(this->receiver_task_handle_), 1));
#else
  ASSERT_SETUP(xTaskCreate((TaskFunction_t)this->receiver_task, "radio_recv",
                           8 * 1024, this, 24, &(this->receiver_task_handle_)));
#endif

  ESP_LOGI(TAG, "Receiver task created [%p]", this->receiver_task_handle_);

  this->radio->attach_data_interrupt(Radio::wakeup_receiver_task_from_isr, this);
}

void Radio::loop() {
  Packet *p;
  if (xQueueReceive(this->packet_queue_, &p, 0) != pdPASS)
    return;

  // ESP_LOGI(TAG, "Have RAW data from radio (%zu bytes)",
  //          p->calculate_payload_size());

  auto frame = p->convert_to_frame();

  if (!frame)
    return;

  ESP_LOGV(TAG, "Have data (%zu bytes) [RSSI: %ddBm, mode: %s %s]",
           frame->data().size(), frame->rssi(), toString(frame->link_mode()),
           frame->format().c_str());

  uint8_t packet_handled = 0;
  for (auto &handler : this->handlers_)
    handler(&frame.value());

  if (frame->handlers_count())
    ESP_LOGV(TAG, "Telegram handled by %d handlers", frame->handlers_count());
  else {
    ESP_LOGW(TAG, "Telegram not handled by any handler");
    Telegram *header = frame->address_header();
    if (header == nullptr || header->addresses.empty()) {
      ESP_LOGW(TAG, "Check if telegram can be parsed on:");
    } else {
      ESP_LOGW(TAG, "Check if telegram with address %s can be parsed on:",
               header->addresses.back().id.c_str());
    }
    ESP_LOGW(TAG,
             (std::string{"https://wmbusmeters.org/analyze/"} + frame->as_hex())
                 .c_str());
  }
}

void Radio::wakeup_receiver_task_from_isr(Radio *arg) {
  arg->irq_edges_ = arg->irq_edges_ + 1;
  BaseType_t xHigherPriorityTaskWoken = pdFALSE;
  vTaskNotifyGiveFromISR(arg->receiver_task_handle_, &xHigherPriorityTaskWoken);
  portYIELD_FROM_ISR(xHigherPriorityTaskWoken);
}

void Radio::receive_frame() {
  // A radio may ask for its receiver to be restarted at a short interval while it
  // waits for a frame (CC1101 does, as version_3 did). It is only restarted while idle,
  // never once a sync word or FIFO data was seen. The overall 60 s timeout is kept.
  const uint32_t refresh_ms = this->radio->idle_refresh_interval_ms();
  uint32_t got = 0;
  if (refresh_ms == 0) {
    got = ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(60000));
  } else {
    const uint32_t start = millis();
    while (true) {
      got = ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(refresh_ms));
      if (got)
        break;
      if (this->radio->idle_restart_ready()) {
        // An interrupt may have arrived during the check: keep that packet.
        got = ulTaskNotifyTake(pdTRUE, 0);
        if (got)
          break;
        this->radio->restart_rx();
      }
      if (millis() - start >= 60000)
        break;
    }
  }
  if (!got) {
    this->radio->restart_rx();
    return;
  }

  // The interrupt can fire with no frame behind it (noise on the IRQ line, an edge
  // around a restart). Go back to waiting without restarting the receiver, as a
  // restart may be what raised the interrupt. Blocking for a tick keeps a burst of
  // such interrupts from starving the main loop, which this task outranks.
  if (this->radio->idle_restart_ready()) {
    this->note_spurious_wakeup_();
    // Many such interrupts are what a radio that lost its configuration looks like.
    const uint32_t now = millis();
    if (now - this->last_config_check_ >= 1000) {
      this->last_config_check_ = now;
      this->radio->restore_config();
    }
    vTaskDelay(1);
    return;
  }

  auto packet = std::make_unique<Packet>();

  // rx_capacity() grows the buffer to its capacity, and rx_data_ptr() points
  // at its end, so the pointer must be taken first. As two arguments of one
  // call their evaluation order would be unspecified.
  uint8_t *data = packet->rx_data_ptr();
  size_t capacity = packet->rx_capacity();
  if (!this->radio->read_in_task(data, capacity, 0)) {
    this->radio->restart_rx();
    return;
  }

  if (!packet->calculate_payload_size()) {
    this->radio->restart_rx();
    return;
  }

  data = packet->rx_data_ptr();
  capacity = packet->rx_capacity();
  if (!this->radio->read_in_task(data, capacity, 3)) {
    this->radio->restart_rx();
    return;
  }

  packet->set_rssi(this->radio->get_rssi());

  // Re-arm sync word detector for next packet
  this->radio->restart_rx();

  auto packet_ptr = packet.get();

  if (xQueueSend(this->packet_queue_, &packet_ptr, 0) == pdTRUE) {
    ESP_LOGV(TAG, "Queue items: %zu",
             uxQueueMessagesWaiting(this->packet_queue_));
    ESP_LOGV(TAG, "Queue send success");
    packet.release();
  } else
    ESP_LOGW(TAG, "Queue send failed");
}

void Radio::note_spurious_wakeup_() {
  this->spurious_wakeups_++;
  const uint32_t now = millis();
  if (now - this->last_spurious_log_ < 60000)
    return;
  // The task handles at most one wakeup per tick, so the edge count tells a line
  // that toggles on its own (far more edges than wakeups) from one that follows
  // this task's own SPI traffic (about as many).
  const uint32_t edges = this->irq_edges_;
  const uint32_t seconds = (now - this->last_spurious_log_) / 1000;
  const int level = this->spurious_wakeups_ > 10 * seconds ? ESPHOME_LOG_LEVEL_WARN
                                                           : ESPHOME_LOG_LEVEL_DEBUG;
  esp_log_printf_(level, TAG, __LINE__,
                  "%lu radio interrupts without data in the last %lu s (%lu edges on the IRQ pin)",
                  (unsigned long)this->spurious_wakeups_, (unsigned long)seconds,
                  (unsigned long)(edges - this->last_irq_edges_));
  this->last_irq_edges_ = edges;
  this->last_spurious_log_ = now;
  this->spurious_wakeups_ = 0;
}

void Radio::receiver_task(Radio *arg) {
  while (true)
    arg->receive_frame();
}

void Radio::add_frame_handler(std::function<void(Frame *)> &&callback) {
  this->handlers_.push_back(std::move(callback));
}

} // namespace wmbus_radio
} // namespace esphome
