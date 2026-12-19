// Host-side decoder used by tests/run_driver_tests.py.
//
//   decode <driver> <id> <key|NOKEY> <telegram hex> [meter name [text field ...]]
//
// Feeds one telegram (DLL CRCs already removed, as in the "// Test:" blocks of
// the driver sources) to the wmbus_common library exactly like the
// wmbus_meter component does on the device, then prints two lines:
//   1. the meter as JSON
//   2. the driver's default fields, separated by ';'
//   3. one "<field>=<value>" line per requested text field, read the way the
//      wmbus_meter text sensor reads it ("<field>=<none>" if it has no value)
// Exit code 0 if the meter handled the telegram, 1 if it did not, 2 on bad usage.
// WMBUS_TEST_SHARED_HEADER exercises the radio's shared address-header path.
// WMBUS_TEST_NO_EXPLANATIONS exercises normal low-memory meter processing.

#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

#include "meters.h"
#include "util.h"
#include "wmbus.h"
// On the device, esphome::wmbus_meter has its own Meter class (the component).
// Declare it here too, so the host build catches code in field_text.h that
// says Meter where it means the wmbusmeters ::Meter.
namespace esphome {
namespace wmbus_meter {
class Meter;
}  // namespace wmbus_meter
}  // namespace esphome
#include "esphome/components/wmbus_meter/field_text.h"

int main(int argc, char **argv) {
  if (argc < 5) {
    std::fprintf(stderr, "usage: %s <driver> <id> <key|NOKEY> <telegram hex> [meter name [text field ...]]\n", argv[0]);
    return 2;
  }
  std::string driver = argv[1];
  std::string id = argv[2];
  std::string key = argv[3];
  std::string name = argc >= 6 ? argv[5] : driver + "-" + id;
  if (key == "NOKEY") key = "";

  std::string hex;
  for (const char *p = argv[4]; *p; p++)
    if (std::isxdigit(static_cast<unsigned char>(*p))) hex += *p;

  std::vector<uchar> frame;
  if (!hex2bin(hex, &frame) || frame.empty()) {
    std::fprintf(stderr, "invalid telegram hex\n");
    return 2;
  }

  MeterInfo mi;
  if (!mi.parse(name, driver, id + ",", key)) {
    std::fprintf(stderr, "cannot parse meter (driver '%s', id '%s')\n", driver.c_str(), id.c_str());
    return 2;
  }
  auto meter = createMeter(&mi);
  if (!meter) {
    std::fprintf(stderr, "no driver '%s'\n", driver.c_str());
    return 2;
  }

  AboutTelegram about("test", 0, FrameType::WMBUS);
  std::vector<Address> addresses;
  bool id_match = false;
  Telegram t(std::getenv("WMBUS_TEST_NO_EXPLANATIONS") == nullptr);
  Telegram header(std::getenv("WMBUS_TEST_NO_EXPLANATIONS") == nullptr);
  Telegram *parsed_header = nullptr;
  if (std::getenv("WMBUS_TEST_SHARED_HEADER") != nullptr) {
    if (!header.parseWMBUSHeader(frame, true)) {
      std::fprintf(stderr, "cannot parse telegram header\n");
      return 1;
    }
    parsed_header = &header;
  }
  bool handled = meter->handleTelegram(about, frame, true, &addresses, &id_match,
                                       &t, parsed_header);
  if (!handled) {
    std::fprintf(stderr, "telegram not handled (id_match=%d)\n", id_match ? 1 : 0);
    return 1;
  }

  std::string json, fields;
  meter->printMeter(&t, nullptr, &fields, ';', &json, nullptr, nullptr, nullptr, false);
  std::printf("%s\n%s\n", json.c_str(), fields.c_str());
  for (int i = 6; i < argc; i++) {
    std::string text;
    if (esphome::wmbus_meter::field_as_text(meter.get(), argv[i], &text))
      std::printf("%s=%s\n", argv[i], text.c_str());
    else
      std::printf("%s=<none>\n", argv[i]);
  }
  return 0;
}
