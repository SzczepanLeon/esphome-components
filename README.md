Version 5 based on Kuba's dirty [fork](https://github.com/IoTLabs-pl/esphome-components).

# TODO:
- Prepare packages for ready made boards (like UltimateReader) with displays, leds etc.
- Aggresive cleanup of wmbusmeters classes/structs
- Refactor traces/logs

# DONE:
- Add long frame (>255 bytes) reception for SX1262
- Add configurable frequency for CC1101 (300–928 MHz, default 868.95 MHz)
- Add CC1101 support with FIFO overflow handling and errata workaround
- Add support for SX1262 (with limited frame length)
- Reuse CRCs and frame parsers from wmbusmeters
- Refactor 3out6 decoder
- Migrate to esp-idf and drop Arduino!
- Add support for SX1276
- Run receiver in separate task
- Drop all non wmbus related components from rf code part
- Allow to specify ASCII decription key
- Divide codebase to separate components (radio for radio communication, meter for meters (on which sensor may subscribe) and common for wmbusmeters code)
- Add triggers:
  - Radio->on packet (allow to blink on frame/telegram)
  - Meter->on telegram (allow e.g. to send whole telegram to MQTT)
- Re-pull of wmbusmeters code from upstream
- Reimplement TCP and UCP senders. Should be classes with common interface to use as action under Radio->on packet trigger
- Reimplement HEX and RTLWMBUS formatter to use as parameter of TCP/UDP action


# Usage example:
```yaml
esphome:
  name: wmbus
  friendly_name: WMBus
  platformio_options:
    upload_speed: 921600

external_components:
  - source: github://SzczepanLeon/esphome-components@main

esp32:
  board: heltec_wifi_lora_32_V2
  flash_size: 8MB
  framework:
    type: esp-idf
  
logger:
  id: component_logger
  level: DEBUG
  baud_rate: 115200

wifi:
  networks:
    - ssid: !secret wifi_ssid
      password: !secret wifi_password

api:

web_server:
  version: 3 

# Optional - only needed for the timestamp / timestamp_zulu fields below
time:
  - platform: homeassistant

spi:
  clk_pin:
    number: GPIO5
    ignore_strapping_warning: true
  mosi_pin: GPIO27
  miso_pin: GPIO19

socket_transmitter:
  id: my_socket
  ip_address: 192.168.1.1
  port: 3333
  protocol: TCP

mqtt:
  broker: test.mosquitto.org
  port: 1883
  client_id: some_client_id

wmbus_radio:
  radio_type: SX1276
  cs_pin: GPIO18
  reset_pin: GPIO14
  irq_pin: GPIO35
  on_frame:
    - then:
        - logger.log:
            format: "RSSI: %ddBm T: %s (%d)"
            args: [ frame->rssi(), frame->as_hex().c_str(), frame->data().size() ]
    - then:
        - repeat:
            count: 3
            then:
              - output.turn_on: status_led
              - delay: 100ms
              - output.turn_off: status_led
              - delay: 100ms
    - mark_as_handled: True
      then:
        - mqtt.publish:
            topic: wmbus-test/telegram_rtl
            payload: !lambda return frame->as_rtlwmbus();
    - mark_as_handled: True
      then:
        - socket_transmitter.send:
            data: !lambda return frame->as_hex();

wmbus_meter:
  - id: electricity_meter
    meter_id: 0x0101010101
    type: amiplus
    key: 00000000000000000000000000000000
    mode: 
      - T1
      - C1
  - id: heat_meter
    meter_id: 12321
    type: hydrocalm3
    on_telegram:
      then:
        - wmbus_meter.send_telegram_with_mqtt:
            topic: wmbus-test/telegram

output:
  - platform: gpio
    id: vext_output
    pin: GPIO21
  - platform: gpio
    id: oled_reset
    pin: GPIO16
    inverted: True
  - platform: gpio
    id: status_led
    pin: GPIO25

sensor:
  - platform: wmbus_meter
    parent_id: heat_meter
    field: total_heating_kwh
    device_class: energy
    name: Zużycie energii cieplnej
    accuracy_decimals: 4
    state_class: total_increasing

  - platform: wmbus_meter
    parent_id: electricity_meter
    field: current_power_consumption_kw
    name: Moc aktualna
    accuracy_decimals: 0
    device_class: power
    unit_of_measurement: W
    state_class: measurement
    filters:
      - multiply: 1000

  - platform: wmbus_meter
    parent_id: electricity_meter
    field: total_energy_consumption_kwh
    name: Zużycie energii
    accuracy_decimals: 3
    device_class: energy
    state_class: total_increasing

  - platform: wmbus_meter
    parent_id: electricity_meter
    field: rssi_dbm
    name: Electricity Meter RSSI

text_sensor:
  - platform: wmbus_meter
    parent_id: electricity_meter
    field: timestamp
    name: Electricity Meter timestamp

  - platform: wmbus_meter
    parent_id: electricity_meter
    field: timestamp_zulu
    name: Electricity Meter timestamp zulu

  - platform: wmbus_meter
    parent_id: electricity_meter
    field: current_alarms
    name: Electricity Meter alarms
```

## Radio Configuration

### CC1101
For CC1101 radio, configure the SPI bus and specify the chip select and IRQ (GDO0) pins. The CC1101 has no hardware reset pin — it uses a software reset (SRES strobe) automatically. See [ESP32-C3_SuperMini_CC1101.yaml](ESP32-C3_SuperMini_CC1101.yaml) for a complete working example.

```yaml
spi:
  clk_pin: GPIO5
  mosi_pin: GPIO6
  miso_pin: GPIO7

wmbus_radio:
  radio_type: CC1101
  cs_pin: GPIO4
  irq_pin: GPIO3
  frequency: 868.95MHz   # Optional. Range: 300–928 MHz. Default: 868.95 MHz
```

| Option | Required | Default | Description |
|---|---|---|---|
| `radio_type` | yes | — | Must be `CC1101` |
| `cs_pin` | yes | — | SPI chip select pin |
| `irq_pin` | yes | — | Interrupt pin (GDO0) |
| `frequency` | no | `868.95MHz` | Operating frequency, 300–928 MHz |
| `cc1101_registers` | no | — | Raw CC1101 register values written over the driver defaults, see below |

Tested on ESP32-C3 Super Mini + CC1101 v2.0 (E07-M1101D-SMA) blue board.

#### Tuning the CC1101 modem (`cc1101_registers`)

CC1101 modules differ in crystal accuracy, matching network and antenna. If a meter's frames are seen only now and
then, you can replace modem registers without changing the code. Each entry is `address: value`. The entries are
written after the driver's defaults and before calibration. The registers the driver depends on cannot be changed:
GDO and FIFO setup, sync word, packet control (`0x00`–`0x08`), and the frequency word (`0x0D`–`0x0F`, use
`frequency`). The values in use are printed in the config dump.

Example: the modem settings that the [wM-Buster](https://github.com/i12bp8/wmbuster) Flipper Zero app uses for T1
(wider channel filter and frequency offset compensation, 99.97 kBaud):

```yaml
wmbus_radio:
  radio_type: CC1101
  cs_pin: GPIO4
  irq_pin: GPIO3
  cc1101_registers:
    0x0B: 0x06   # FSCTRL1
    0x10: 0x5B   # MDMCFG4
    0x11: 0xF8   # MDMCFG3
    0x19: 0x16   # FOCCFG
    0x1A: 0x6C   # BSCFG
    0x1C: 0x40   # AGCCTRL1
    0x1D: 0x91   # AGCCTRL0
    0x21: 0x56   # FREND1
```

On an ESP32-C3 Super Mini with a green CC1101 module and a spring antenna, these settings raised the share of
transmissions received from a Diehl IZAR water meter (RSSI about −75 dBm, one frame every 8 s) from about 1 in 8
to nearly all of them. That module's frequency offset estimate (`FREQEST`) is about +70 kHz. With the default
registers the driver also saw about one noise "frame" per second; with these settings there were almost none.


Another tested device: NodeMCU-32S (ESP-32S) Development Board, ESP-WROOM-32, ESP32 Dev Board + CC1101:

```yaml
spi:
  clk_pin: GPIO33
  mosi_pin: GPIO32
  miso_pin: GPIO19

wmbus_radio:
  radio_type: CC1101
  cs_pin: GPIO23
  irq_pin: GPIO22
  frequency: 868.95MHz   # Optional. Range: 300–928 MHz. Default: 868.95 MHz
```

For full example see: [ESP32-NodeMcu-32s_CC1101.yaml](ESP32-NodeMcu-32s_CC1101.yaml)


### SX1276
For SX1276 radio you need to configure SPI instance as usual in ESPHome and additionally specify reset pin and IRQ pin (as DIO1). Interrupts are triggered on non empty FIFO.

### SX1262
For SX1262 radio, the configuration is similar but with additional options:

```yaml
wmbus_radio:
  radio_type: SX1262
  cs_pin: GPIO23
  reset_pin: GPIO4
  irq_pin: GPIO7
  busy_pin: GPIO19           # Optional but recommended for proper timing
  rx_gain: BOOSTED           # BOOSTED (default) or POWER_SAVING
  rf_switch: false           # Set to true if DIO2 controls RF switch
  has_tcxo: true             # By default, DIO3 controls an external TCXO
```

**SX1262-specific options:**
- `busy_pin`: Optional GPIO for BUSY signal. Recommended for reliable operation.
- `rx_gain`: RX gain mode - `BOOSTED` (better sensitivity, default) or `POWER_SAVING` (lower power)
- `rf_switch`: Set to `true` if your board uses DIO2 to control the RF switch
- `has_tcxo`: Set to `false` if your borad does not use DIO3 for control of an external TCXO

Tested on M5Stack Stamp C6LoRa (ESP32-C6). 

## Upstream wmbusmeters sync

`components/wmbus_common` is synced from [wmbusmeters](https://github.com/wmbusmeters/wmbusmeters) (currently `3.1.1-8ea41f1`), including the slimmed `libxmq` / `driver_dynamic` runtime (`xmq.c`/`xmq.h`, `driver_dynamic.cpp`) and all 144 builtin XMQ drivers (`generated_database.cpp`) plus the 6 remaining C++ drivers. During ESPHome builds, `components/wmbus_common/__init__.py` excludes `generated_database.cpp` and embeds only the drivers configured in your YAML to keep flash usage small.

## Driver tests

Driver test telegrams live in `tests/driver_tests.json` (extracted from upstream `drivers/src/*.xmq`) and as `// Test:` comment blocks in the remaining C++ drivers in `components/wmbus_common`. They can be run on a PC (Linux or macOS, no ESP32 needed): the library is built for the host with a tiny stub of `esphome/core/log.h`, and each telegram is decoded and compared with the expected JSON and default fields.

```
make -C tests/host test                 # all drivers
make -C tests/host test ARGS=hydrus     # one driver
```

CI runs the same on every change to `components/wmbus_common` or `components/wmbus_meter` under both `UTC` and `Europe/Berlin`. `make test` runs everything across the normal decoder, shared address-header path, no-explanations low-memory mode, and a stand-in for ESPHome's `localtime_r()` override (ESPHome 2026.x replaces it, while `mktime()` stays in UTC), so date handling is checked as it runs on the device.
Set `WMBUS_TEST_VERBOSE=1` to see the library's log output. On macOS, if the compiler cannot find system headers, run `export SDKROOT=$(xcrun --show-sdk-path)`.
