#include "transceiver_cc1101.h"

#include "esphome/core/log.h"

namespace esphome {
namespace wmbus_radio {
static const char *TAG = "CC1101";

// CC1101 crystal frequency (standard 26 MHz)
#define F_XTAL 26000000

// Give up on a frame when no byte arrived for this long. Covers a 10 ms tick.
static const uint32_t RX_STALL_TIMEOUT_MS = 25;

// GDO0: RXFIFO threshold reached (IRQ pin), active low (inverted)
static const uint8_t IOCFG0_VALUE = CC1101_GDO_RXFIFO_THR | 0x40;

void CC1101::setup() {
  this->common_setup();
  this->configure_();
}

bool CC1101::restore_config() {
  // After a reset (power dip, chip powered up after setup) the registers hold their
  // defaults, and GDO0 then outputs a 135 kHz clock that floods the IRQ pin.
  const uint8_t iocfg0 = this->read_register(CC1101_IOCFG0);
  if (iocfg0 == IOCFG0_VALUE)
    return false;
  ESP_LOGW(TAG, "CC1101 lost its configuration (IOCFG0 reads 0x%02X), configuring it again", iocfg0);
  this->configure_();
  return true;
}

bool CC1101::configure_() {
  ESP_LOGV(TAG, "Setup");

  // CC1101 has no hardware reset pin — skip hardware reset, use software reset only
  ESP_LOGVV(TAG, "software reset (SRES)");
  this->strobe(CC1101_SRES);
  delay(10);

  ESP_LOGVV(TAG, "checking part number");
  uint8_t partnum = this->read_status_register(CC1101_PARTNUM);
  uint8_t version = this->read_status_register(CC1101_VERSION);
  ESP_LOGVV(TAG, "part: %02X, version: %02X", partnum, version);
  if (partnum != 0x00) {
    ESP_LOGE(TAG, "Invalid part number: %02X (expected 0x00)", partnum);
    return false;
  }

  // Configure for wM-Bus Mode C/T at 868.95 MHz, 100 kbps, 2-FSK
  // RF settings based on TI Design Note DN022 and wmbusmeters reference

  ESP_LOGVV(TAG, "configuring GDO pins");
  // GDO2: Sync word sent/received (active low, inverted)
  this->write_register(CC1101_IOCFG2, CC1101_GDO_SYNC_WORD | 0x40);
  // GDO1: High impedance (unused, default)
  this->write_register(CC1101_IOCFG1, CC1101_GDO_HI_Z);
  this->write_register(CC1101_IOCFG0, IOCFG0_VALUE);

  ESP_LOGVV(TAG, "configuring FIFO threshold");
  // FIFO threshold: 7 = RX FIFO >= 32 bytes, TX FIFO <= 31 bytes
  this->write_register(CC1101_FIFOTHR, 0x07);

  ESP_LOGVV(TAG, "configuring sync word");
  // Sync word for wM-Bus: 0x543D (with Manchester encoding: preamble 0x54)
  this->write_register(CC1101_SYNC1, WMBUS_SYNC_WORD_HIGH);
  this->write_register(CC1101_SYNC0, WMBUS_SYNC_WORD_LOW);

  ESP_LOGVV(TAG, "configuring packet control");
  // Packet length: 0xFF for infinite/variable
  this->write_register(CC1101_PKTLEN, 0xFF);
  // Packet control 1: No address check, no append status, no CRC autoflush
  this->write_register(CC1101_PKTCTRL1, 0x00);
  // Packet control 0: Variable packet length, no whitening, no CRC
  this->write_register(CC1101_PKTCTRL0, 0x02);

  // No device address filtering
  this->write_register(CC1101_ADDR, 0x00);
  // Channel number 0
  this->write_register(CC1101_CHANNR, 0x00);

  ESP_LOGVV(TAG, "configuring frequency synthesizer");
  // IF frequency: ~152 kHz (typical for 100 kbps)
  this->write_register(CC1101_FSCTRL1, 0x08);
  this->write_register(CC1101_FSCTRL0, 0x00);

  ESP_LOGVV(TAG, "setting radio frequency");
  // FREQ = (f_carrier * 2^16) / f_xtal
  uint32_t freq_reg = ((uint64_t)this->frequency_hz_ << 16) / F_XTAL;
  this->write_register(CC1101_FREQ2, BYTE(freq_reg, 2));
  this->write_register(CC1101_FREQ1, BYTE(freq_reg, 1));
  this->write_register(CC1101_FREQ0, BYTE(freq_reg, 0));

  ESP_LOGVV(TAG, "configuring modem");
  // Modem configuration for 100 kbps, 2-FSK, 50 kHz deviation
  // MDMCFG4: Channel bandwidth and data rate exponent
  // BW = f_xtal / (8 * (4 + CHANBW_M) * 2^CHANBW_E) = 26M / (8 * 4 * 4) = ~203 kHz
  this->write_register(CC1101_MDMCFG4, 0x5C);
  // MDMCFG3: Data rate mantissa
  // DRATE = ((256 + DRATE_M) * 2^DRATE_E) * f_xtal / 2^28 = 100 kbps
  this->write_register(CC1101_MDMCFG3, 0x04);
  // MDMCFG2: Modulation format (2-FSK), sync mode (16/16 sync word bits)
  this->write_register(CC1101_MDMCFG2, 0x06);
  // MDMCFG1: FEC disabled, preamble 4 bytes
  this->write_register(CC1101_MDMCFG1, 0x22);
  // MDMCFG0: Channel spacing exponent
  this->write_register(CC1101_MDMCFG0, 0xF8);

  ESP_LOGVV(TAG, "configuring deviation");
  // Deviation: ~50 kHz
  // DEVIATION = (f_xtal / 2^17) * (8 + DEVIATION_M) * 2^DEVIATION_E
  this->write_register(CC1101_DEVIATN, 0x44);

  ESP_LOGVV(TAG, "configuring state machine");
  // MCSM2: RX time qualifier enabled
  this->write_register(CC1101_MCSM2, 0x07);
  // MCSM1: CCA mode, RX after RX, IDLE after TX
  this->write_register(CC1101_MCSM1, 0x00);
  // MCSM0: Auto calibrate from IDLE to RX/TX, PO timeout
  this->write_register(CC1101_MCSM0, 0x18);

  ESP_LOGVV(TAG, "configuring AFC/AGC");
  // FOCCFG: Frequency offset compensation
  this->write_register(CC1101_FOCCFG, 0x2E);
  // BSCFG: Bit synchronization
  this->write_register(CC1101_BSCFG, 0xBF);
  // AGC control
  this->write_register(CC1101_AGCCTRL2, 0x43);
  this->write_register(CC1101_AGCCTRL1, 0x09);
  this->write_register(CC1101_AGCCTRL0, 0xB5);

  ESP_LOGVV(TAG, "configuring WOR");
  // Wake-on-Radio: disabled (but configured for compatibility)
  this->write_register(CC1101_WOREVT1, 0x87);
  this->write_register(CC1101_WOREVT0, 0x6B);
  this->write_register(CC1101_WORCTRL, 0xFB);

  ESP_LOGVV(TAG, "configuring front end");
  // Front end RX: LNA and mixer current
  this->write_register(CC1101_FREND1, 0xB6);
  // Front end TX: PA power index
  this->write_register(CC1101_FREND0, 0x10);

  ESP_LOGVV(TAG, "configuring frequency calibration");
  // Frequency synthesizer calibration
  this->write_register(CC1101_FSCAL3, 0xEA);
  this->write_register(CC1101_FSCAL2, 0x2A);
  this->write_register(CC1101_FSCAL1, 0x00);
  this->write_register(CC1101_FSCAL0, 0x1F);

  // RC oscillator configuration
  this->write_register(CC1101_RCCTRL1, 0x41);
  this->write_register(CC1101_RCCTRL0, 0x00);

  ESP_LOGVV(TAG, "configuring test registers");
  // Test registers for optimal performance
  this->write_register(CC1101_FSTEST, 0x59);
  this->write_register(CC1101_PTEST, 0x7F);
  this->write_register(CC1101_AGCTEST, 0x3F);
  this->write_register(CC1101_TEST2, 0x81);
  this->write_register(CC1101_TEST1, 0x35);
  this->write_register(CC1101_TEST0, 0x09);

  ESP_LOGVV(TAG, "calibrating");
  // Calibrate frequency synthesizer
  this->strobe(CC1101_SCAL);
  delay(1);

  ESP_LOGVV(TAG, "entering RX mode");
  // Flush RX FIFO and enter RX mode
  this->strobe(CC1101_SFRX);
  this->strobe(CC1101_SRX);

  // An unpowered or unconnected chip also reads part number 0x00, so check that a
  // register kept what was written.
  const uint8_t iocfg0 = this->read_register(CC1101_IOCFG0);
  if (iocfg0 != IOCFG0_VALUE) {
    ESP_LOGE(TAG, "CC1101 did not keep its configuration (IOCFG0 reads 0x%02X, version 0x%02X): "
                  "check its power supply and the SPI wiring", iocfg0, version);
    return false;
  }

  ESP_LOGV(TAG, "CC1101 setup done");
  return true;
}

uint8_t CC1101::strobe(uint8_t cmd) {
  this->delegate_->begin_transaction();
  uint8_t status = this->delegate_->transfer(cmd);
  this->delegate_->end_transaction();
  return status;
}

uint8_t CC1101::read_register(uint8_t address) {
  this->delegate_->begin_transaction();
  this->delegate_->transfer(address | CC1101_READ_SINGLE);
  uint8_t value = this->delegate_->transfer(0x00);
  this->delegate_->end_transaction();
  return value;
}

uint8_t CC1101::read_status_register(uint8_t address) {
  this->delegate_->begin_transaction();
  this->delegate_->transfer(address | CC1101_READ_BURST);
  uint8_t value = this->delegate_->transfer(0x00);
  this->delegate_->end_transaction();
  return value;
}

void CC1101::write_register(uint8_t address, uint8_t value) {
  this->delegate_->begin_transaction();
  this->delegate_->transfer(address | CC1101_WRITE_SINGLE);
  this->delegate_->transfer(value);
  this->delegate_->end_transaction();
}

void CC1101::write_burst(uint8_t address, const uint8_t *data, size_t length) {
  this->delegate_->begin_transaction();
  this->delegate_->transfer(address | CC1101_WRITE_BURST);
  for (size_t i = 0; i < length; i++) {
    this->delegate_->transfer(data[i]);
  }
  this->delegate_->end_transaction();
}

void CC1101::read_burst(uint8_t address, uint8_t *data, size_t length) {
  this->delegate_->begin_transaction();
  this->delegate_->transfer(address | CC1101_READ_BURST);
  for (size_t i = 0; i < length; i++) {
    data[i] = this->delegate_->transfer(0x00);
  }
  this->delegate_->end_transaction();
}

uint8_t CC1101::get_rx_bytes() {
  return this->read_status_register(CC1101_RXBYTES) & 0x7F;
}

optional<uint8_t> CC1101::read() {
  // Check if IRQ pin indicates data available (active low = FIFO threshold reached)
  if (this->irq_pin_->digital_read() == false) {
    uint8_t rx_bytes = this->get_rx_bytes();
    if (rx_bytes > 0) {
      // Read RSSI before reading data byte (RSSI is valid after sync word)
      this->last_rssi_ = (int8_t)this->read_status_register(CC1101_RSSI);

      // Read single byte from RX FIFO
      uint8_t data;
      this->read_burst(CC1101_RXFIFO, &data, 1);
      return data;
    }
  }
  return {};
}

size_t CC1101::get_frame(uint8_t *buffer, size_t length, uint32_t offset) {
  // CC1101 reads byte-by-byte from FIFO (offset is ignored for FIFO-based reading)
  // Returns 1 on success, 0 if FIFO is empty (waiting for more data)
  auto byte = this->read();
  if (!byte.has_value())
    return 0;

  *buffer = *byte;
  return 1;
}

void CC1101::restart_rx() {
  ESP_LOGVV(TAG, "Restarting RX");

  // Go to IDLE state. Poll MARCSTATE instead of delay(1), bounded at 5 ms so a
  // missing or stuck chip cannot hang the radio task.
  this->strobe(CC1101_SIDLE);
  const uint8_t state = this->wait_marcstate_(CC1101_MARCSTATE_IDLE, 5000);
  if (state != CC1101_MARCSTATE_IDLE && state != CC1101_MARCSTATE_RXFIFO_OVERFLOW) {
    // SFRX is only valid in IDLE or RXFIFO_OVERFLOW: try again on the next restart.
    const uint32_t now = millis();
    if (now - this->last_idle_timeout_log_ >= 60000) {
      this->last_idle_timeout_log_ = now;
      ESP_LOGW(TAG, "CC1101 did not enter IDLE (MARCSTATE 0x%02X)", state);
    }
    ulTaskNotifyTake(pdTRUE, 0);
    return;
  }

  // Flush RX FIFO (also leaves RXFIFO_OVERFLOW)
  this->strobe(CC1101_SFRX);

  // Enter RX mode (calibrates on IDLE -> RX with FS_AUTOCAL)
  this->strobe(CC1101_SRX);
  this->wait_marcstate_(CC1101_MARCSTATE_RX, 5000);

  // Drop GDO0 edges seen up to here: the ones left over from the frame just read
  // and any edge caused by the restart itself. A frame cannot be behind them, as
  // GDO0 needs a sync word plus 32 received bytes (2.5 ms at 100 kbps), which is
  // longer than the receiver has been back in RX.
  ulTaskNotifyTake(pdTRUE, 0);
}

// Polls MARCSTATE until it equals `state` or RXFIFO_OVERFLOW, or the timeout passes.
// Returns the last state read.
uint8_t CC1101::wait_marcstate_(uint8_t state, uint32_t timeout_us) {
  const uint32_t start = micros();
  uint8_t current;
  do {
    current = this->read_status_register(CC1101_MARCSTATE) & 0x1F;
  } while (current != state && current != CC1101_MARCSTATE_RXFIFO_OVERFLOW &&
           micros() - start < timeout_us);
  return current;
}

bool CC1101::idle_restart_ready() {
  // TI SWRS061I, PKTSTATUS: SFD bit 3, GDO2 bit 2, GDO0 bit 0.
  // GDO status is non-inverted, even with IOCFG2=0x46 and IOCFG0=0x40.
  // A set bit means sync/FIFO activity; do not refresh in that case.
  constexpr uint8_t active_mask = (1u << 3) | (1u << 2) | (1u << 0);
  if (this->read_status_register(CC1101_PKTSTATUS) & active_mask)
    return false;
  // Include the overflow bit: 0x80 must not look like an empty FIFO.
  return this->read_status_register(CC1101_RXBYTES) == 0;
}

int8_t CC1101::get_rssi() {
  // Convert RSSI_dec to dBm: RSSI_dBm = (RSSI_dec / 2) - RSSI_offset
  // RSSI offset per TI DN505: 74 dBm for 868 MHz, 76 dBm for 433 MHz
  int8_t rssi_offset = (this->frequency_hz_ < 600000000u) ? 76 : 74;
  uint8_t rssi_dec = this->last_rssi_;
  int16_t rssi_dbm;
  if (rssi_dec >= 128) {
    rssi_dbm = ((int16_t)(rssi_dec - 256) / 2) - rssi_offset;
  } else {
    rssi_dbm = (rssi_dec / 2) - rssi_offset;
  }
  return (int8_t)rssi_dbm;
}

const char *CC1101::get_name() { return TAG; }

bool CC1101::read_in_task(uint8_t *buffer, size_t length, uint32_t offset) {
  size_t total = 0;
  uint32_t last_progress = millis();

  while (total < length) {
    // Check for FIFO overflow
    uint8_t rxbytes_raw = this->read_status_register(CC1101_RXBYTES);
    if (rxbytes_raw & 0x80) {
      // The caller restarts the receiver when a read fails.
      ESP_LOGW(TAG, "RX FIFO overflow");
      return false;
    }

    uint8_t available = rxbytes_raw & 0x7F;
    size_t remaining = length - total;

    if (available > 0) {
      // CC1101 errata: don't empty FIFO completely when more data expected
      size_t to_read = (remaining > 1 && available > 1)
                       ? std::min((size_t)(available - 1), remaining)
                       : std::min((size_t)available, remaining);

      if (to_read > 0) {
        if (total == 0 && offset == 0) {
          this->last_rssi_ = (int8_t)this->read_status_register(CC1101_RSSI);
        }
        this->read_burst(CC1101_RXFIFO, buffer + total, to_read);
        total += to_read;
        last_progress = millis();
      }
    }

    // Check end-of-packet via MARCSTATE (IDLE or RX_END = packet done)
    if (total > 0 && total < length) {
      uint8_t marcstate = this->read_status_register(CC1101_MARCSTATE) & 0x1F;
      if (marcstate == CC1101_MARCSTATE_IDLE || marcstate == CC1101_MARCSTATE_RX_END) {
        // Packet finished, drain remaining FIFO
        uint8_t final_bytes = this->read_status_register(CC1101_RXBYTES) & 0x7F;
        if (final_bytes > 0 && total + final_bytes <= length) {
          this->read_burst(CC1101_RXFIFO, buffer + total, final_bytes);
          total += final_bytes;
        }
        break;
      }
    }

    // A byte takes 80 us on air, so a FIFO that stays empty this long means the
    // reception has ended. The FIFO was read again just above, after the last wait.
    if (millis() - last_progress > RX_STALL_TIMEOUT_MS) {
      ESP_LOGW(TAG, "RX timeout after %lu bytes (need %lu)", (unsigned long)(total + offset), (unsigned long)(length + offset));
      return false;
    }

    // Sleep until GDO0 reports the FIFO at its threshold again, or for one tick.
    // This task outranks the main loop on the same core, so it must block here
    // and not spin: a busy-wait starves the loop and trips the task watchdog.
    ulTaskNotifyTake(pdTRUE, 1);
  }

  return (total == length);
}

} // namespace wmbus_radio
} // namespace esphome
