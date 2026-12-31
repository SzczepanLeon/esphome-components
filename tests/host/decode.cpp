// Host-side decoder used by tests/run_driver_tests.py.
//
//   decode <driver> <id> <key|NOKEY> <telegram hex[,telegram hex...]> [meter name [text field ...]]
//
// Feeds one or more comma-separated telegrams to the wmbus_common library
// like the wmbus_meter component does on the device, then prints:
//   1. the meter as JSON
//   2. the driver's default fields, separated by ';'
//   3. one "<field>=<value>" line per requested text field, read the way the
//      wmbus_meter text sensor reads it ("<field>=<none>" if it has no value)
// Exit code 0 if the meter handled the last telegram, 1 if it did not, 2 on bad usage.
// WMBUS_TEST_SHARED_HEADER exercises the radio's shared address-header path.
// WMBUS_TEST_NO_EXPLANATIONS exercises normal low-memory meter processing.

#include <cctype>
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

static bool parse_telegram_hex(const std::string &raw, std::vector<uchar> *frame) {
  std::string hex;
  for (char c : raw)
    if (std::isxdigit(static_cast<unsigned char>(c))) hex += c;

  frame->clear();
  if (!hex2bin(hex, frame) || frame->empty())
    return false;

  // Upstream test cases may include DLL CRCs or shortened synthetic L-fields.
  // Normalize frames the same way wmbusmeters does on raw hex input.
  size_t frame_length = 0;
  int payload_len = 0;
  int payload_offset = 0;
  if (frame->size() > static_cast<size_t>((*frame)[0]) + 1) {
    std::vector<uchar> copy = *frame;
    if (trimCRCsFrameFormatA(copy)) {
      *frame = std::move(copy);
    } else {
      copy = *frame;
      if (trimCRCsFrameFormatB(copy))
        *frame = std::move(copy);
    }
  } else if (frame->size() == static_cast<size_t>((*frame)[0]) + 1) {
    std::vector<uchar> copy = *frame;
    if (trimCRCsFrameFormatB(copy))
      *frame = std::move(copy);
  }
  if (frame->size() < static_cast<size_t>((*frame)[0]) + 1) {
    (*frame)[0] = static_cast<uchar>(frame->size() - 1);
  }
  checkWMBusFrame(*frame, &frame_length, &payload_len, &payload_offset, false);
  return true;
}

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

  std::vector<std::vector<uchar>> frames;
  std::string raw_arg = argv[4];
  size_t start = 0;
  while (start <= raw_arg.size()) {
    size_t comma = raw_arg.find(',', start);
    std::string part = (comma == std::string::npos)
                           ? raw_arg.substr(start)
                           : raw_arg.substr(start, comma - start);
    std::vector<uchar> frame;
    if (!parse_telegram_hex(part, &frame)) {
      std::fprintf(stderr, "invalid telegram hex\n");
      return 2;
    }
    frames.push_back(std::move(frame));
    if (comma == std::string::npos) break;
    start = comma + 1;
  }

  AboutTelegram about("test", 0, LinkMode::UNKNOWN, FrameType::WMBUS);

  if (driver == "auto") {
    Telegram probe;
    probe.about = about;
    if (probe.parseHeader(frames[0])) {
      DriverInfo di = pickMeterDriver(&probe);
      if (!di.name().str().empty())
        driver = di.name().str();
    }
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

  bool collect_explanations = (std::getenv("WMBUS_TEST_NO_EXPLANATIONS") == nullptr);
  bool shared_header = (std::getenv("WMBUS_TEST_SHARED_HEADER") != nullptr);

  Telegram last_t(collect_explanations);
  bool handled = false;
  bool id_match = false;
  for (auto &frame : frames) {
    std::vector<Address> addresses;
    id_match = false;
    Telegram t(collect_explanations);
    Telegram header(collect_explanations);
    Telegram *parsed_header = nullptr;
    if (shared_header) {
      if (!header.parseWMBUSHeader(frame, true)) {
        std::fprintf(stderr, "cannot parse telegram header\n");
        return 1;
      }
      parsed_header = &header;
    }
    handled = meter->handleTelegram(about, frame, true, &addresses, &id_match,
                                    &t, parsed_header);
    if (!handled) {
      std::fprintf(stderr, "telegram not handled (id_match=%d)\n", id_match ? 1 : 0);
      return 1;
    }
    last_t = std::move(t);
  }

  std::string json, fields;
  meter->printMeter(&last_t, nullptr, &fields, ';', &json, nullptr, nullptr, nullptr, false);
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
