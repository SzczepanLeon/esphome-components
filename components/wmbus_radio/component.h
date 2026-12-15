#pragma once

#include <functional>

#include "freertos/FreeRTOS.h"

#include "esphome/core/component.h"
#include "esphome/core/gpio.h"

#include "esphome/components/spi/spi.h"
#include "esphome/components/wmbus_common/wmbus.h"

#include "packet.h"
#include "transceiver.h"

namespace esphome {
namespace wmbus_radio {

class Radio : public Component {
public:
  void set_radio(RadioTransceiver *radio) { this->radio = radio; };

  void setup() override;
  void loop() override;
  void receive_frame();

  void add_frame_handler(std::function<void(Frame *)> &&callback);

protected:
  static void wakeup_receiver_task_from_isr(Radio *arg);
  static void receiver_task(Radio *arg);
  // Receiver task only: counts interrupts that had no frame behind them.
  void note_spurious_wakeup_();
  uint32_t spurious_wakeups_{0};
  uint32_t last_spurious_log_{0};
  // Falling/rising edges seen on the IRQ pin, written by the ISR only.
  volatile uint32_t irq_edges_{0};
  uint32_t last_irq_edges_{0};
  uint32_t last_config_check_{0};

  RadioTransceiver *radio{nullptr};
  TaskHandle_t receiver_task_handle_{nullptr};
  QueueHandle_t packet_queue_{nullptr};

  std::vector<std::function<void(Frame *)>> handlers_;
};
} // namespace wmbus_radio
} // namespace esphome
