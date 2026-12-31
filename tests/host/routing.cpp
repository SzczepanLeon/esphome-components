#ifdef NDEBUG
#undef NDEBUG
#endif
#include <cassert>
#include <string>
#include <vector>

#include "meters.h"
#include "meters_common_implementation.h"
#include "util.h"
#include "wmbus.h"
#include "esphome/components/wmbus_radio/packet.h"

struct TestPacket : esphome::wmbus_radio::Packet {
  explicit TestPacket(const std::vector<uchar> &data) { data_ = data; }
};

extern std::unordered_map<uint16_t, std::vector<uchar>> hash_to_format_;

static void check(const char *driver, const char *id, const char *hex,
                  bool expected_match) {
  std::vector<uchar> frame;
  assert(hex2bin(hex, &frame));

  Telegram full_header;
  Telegram shared_header;
  assert(full_header.parseHeader(frame));
  assert(shared_header.parseWMBUSHeader(frame, true));
  assert(shared_header.dv_entries.empty());
  assert(full_header.addresses.size() == shared_header.addresses.size());
  for (size_t i = 0; i < full_header.addresses.size(); i++) {
    const Address &a = full_header.addresses[i];
    const Address &b = shared_header.addresses[i];
    assert(a.id == b.id && a.mfct == b.mfct && a.type == b.type &&
           a.version == b.version);
  }
  assert(full_header.tpl_id_found == shared_header.tpl_id_found);

  MeterInfo info;
  assert(info.parse("test", driver, std::string(id) + ",", ""));
  auto normal = createMeter(&info);
  auto shared = createMeter(&info);
  assert(normal && shared);
  AboutTelegram about("test", -60, LinkMode::UNKNOWN, FrameType::WMBUS, 1700000000);
  std::vector<Address> normal_addresses, shared_addresses;
  bool normal_match = false, shared_match = false;
  Telegram normal_result, shared_result(false);
  bool normal_handled = normal->handleTelegram(
      about, frame, true, &normal_addresses, &normal_match, &normal_result);
  bool shared_handled = shared->handleTelegram(
      about, frame, true, &shared_addresses, &shared_match, &shared_result,
      &shared_header);
  assert(normal_match == expected_match && shared_match == normal_match);
  assert(shared_handled == normal_handled);
  assert(normal_addresses.size() == shared_addresses.size());
  if (normal_handled) {
    assert(!normal_result.explanations.empty());
    assert(shared_result.explanations.empty());
    assert(shared_result.explanations.capacity() == 0);
    assert(normal_result.parsed == shared_result.parsed);
    assert(normal_result.dv_entries.size() == shared_result.dv_entries.size());
    for (const auto &entry : normal_result.dv_entries) {
      auto found = shared_result.dv_entries.find(entry.first);
      assert(found != shared_result.dv_entries.end());
      assert(found->second.first == entry.second.first);
      assert(found->second.second.value == entry.second.second.value);
    }

    int content_length = 0, understood_length = 0;
    assert(!normal_result.analyzeParse(OutputFormat::PLAIN, &content_length,
                                       &understood_length).empty());
    assert(content_length >= 0 && understood_length >= 0);
    std::string error = shared_result.analyzeParse(
        OutputFormat::JSON, &content_length, &understood_length);
    assert(error == "{\"error\":\"explanations were not collected\"}\n");
    assert(content_length == -1 && understood_length == -1);

    std::string normal_json, shared_json;
    normal->printMeter(&normal_result, nullptr, nullptr, ';', &normal_json,
                       nullptr, nullptr, nullptr, false);
    shared->printMeter(&shared_result, nullptr, nullptr, ';', &shared_json,
                       nullptr, nullptr, nullptr, false);
    assert(normal_json == shared_json);

    auto fallback = createMeter(&info);
    bool fallback_match = false;
    std::vector<Address> fallback_addresses;
    Telegram fallback_result(false);
    assert(fallback->handleTelegram(about, frame, true, &fallback_addresses,
                                    &fallback_match, &fallback_result));
    assert(fallback_match && fallback_result.explanations.empty());
    assert(fallback_result.parsed == normal_result.parsed);
  }
}

int main() {
  const char *short_header =
      "394493449400231218077ad30000200c13536712004c1307920500426cbf2c"
      "cc081373621200c2086cde2b02bb560000326cffff046d3714c32c";
  const char *long_header =
      "3c449344682268363537726666666693443507720000200c13670512004c"
      "1361100300426cbf2ccc081344501100c2086cdf28326cffff046d0813cf29";
  const char *compact =
      "23442d2c998734761b168d2087d19ead217f1779eda86ab6"
      "710008190000081900007f13";
  const char *compact5 =
      "37446850336633663943a210672c866100181c01000480794435d500000000"
      "00000000000000000000000000000000000000000000000000";
  const char *vario451 =
      "374468506549235827c3a2129f25383300a8622600008200800a2af8621151"
      "75552877a36f26c9ab1cb24400000004000000000004908002";
  check("qwater", "12230094", short_header, true);
  check("qwater", "12230095", short_header, false);
  check("qwater", "1223*", short_header, true);
  check("qwater", "66666666", long_header, true);
  check("qwater", "36682268", long_header, true);
  check("multical21", "76348799", compact, true);
  check("compact5", "66336633", compact5, true);
  check("vario451", "58234965", vario451, true);

  std::vector<uchar> bytes;
  assert(hex2bin(short_header, &bytes));
  TestPacket packet(bytes);
  esphome::wmbus_radio::Frame frame(&packet);
  Telegram *header = frame.address_header();
  assert(header != nullptr && header->addresses.front().id == "12230094");
  assert(header->explanations.empty() && !header->collectsExplanations());
  assert(frame.address_header() == header);

  MeterInfo other_info, matching_info;
  assert(other_info.parse("other", "qwater", "12230095,", ""));
  assert(matching_info.parse("matching", "qwater", "12230094,", ""));
  auto other = createMeter(&other_info);
  auto matching = createMeter(&matching_info);
  assert(other && matching);
  AboutTelegram about("test", -60, LinkMode::UNKNOWN, FrameType::WMBUS, 1700000000);
  std::vector<Address> addresses;
  bool id_match = false;
  Telegram result;
  assert(!other->handleTelegram(about, frame.data(), true, &addresses, &id_match,
                                &result, header));
  assert(!id_match);
  assert(matching->handleTelegram(about, frame.data(), true, &addresses,
                                  &id_match, &result, header));
  assert(id_match && frame.address_header() == header);

  esphome::wmbus_radio::Frame copied = frame;
  assert(copied.address_header()->addresses.front().id == "12230094");
  frame.data()[4] = 0x95;
  header = frame.address_header();
  assert(header != nullptr && header->addresses.front().id == "12230095");
  assert(copied.address_header()->addresses.front().id == "12230094");
  copied = frame;
  assert(copied.address_header()->addresses.front().id == "12230095");
  frame.data().clear();
  assert(frame.address_header() == nullptr);
  assert(frame.address_header() == nullptr);

  std::vector<uchar> full_frame, compact_frame;
  assert(hex2bin("2a442d2c998734761b168d2091d37cac21576c78"
                 "02ff207100041308190000441308190000615b7f616713",
                 &full_frame));
  assert(hex2bin(compact, &compact_frame));
  hash_to_format_.clear();
  Telegram full_address_header, compact_address_header;
  assert(full_address_header.parseWMBUSHeader(full_frame, true));
  assert(hash_to_format_.empty());
  MeterInfo compact_info;
  assert(compact_info.parse("compact", "multical21", "76348799,", ""));
  auto compact_meter = createMeter(&compact_info);
  assert(compact_meter);
  id_match = false;
  assert(compact_meter->handleTelegram(about, full_frame, true, &addresses,
                                      &id_match, &result, &full_address_header));
  assert(id_match && !hash_to_format_.empty());
  assert(compact_address_header.parseWMBUSHeader(compact_frame, true));
  id_match = false;
  assert(compact_meter->handleTelegram(about, compact_frame, true, &addresses,
                                      &id_match, &result, &compact_address_header));
  assert(id_match);

  assert(sizeof(NumericField) < sizeof(DVEntry));
  return 0;
}
