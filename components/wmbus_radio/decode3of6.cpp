#include "decode3of6.h"

#include <map>

#include "esphome/core/helpers.h"
#include "esphome/core/log.h"

namespace esphome {
namespace wmbus_radio {
static const char *TAG = "3of6";
std::optional<std::vector<uint8_t>>
decode3of6(std::vector<uint8_t> &coded_data) {

  static const std::map<uint8_t, uint8_t> lookupTable = {
      {0b010110, 0x0}, {0b001101, 0x1}, {0b001110, 0x2}, {0b001011, 0x3},
      {0b011100, 0x4}, {0b011001, 0x5}, {0b011010, 0x6}, {0b010011, 0x7},
      {0b101100, 0x8}, {0b100101, 0x9}, {0b100110, 0xA}, {0b100011, 0xB},
      {0b110100, 0xC}, {0b110001, 0xD}, {0b110010, 0xE}, {0b101001, 0xF},
  };

  // ESP_LOGD(TAG, "Decoding 3of6 data: %s", format_hex(coded_data).c_str());

  std::vector<uint8_t> decodedBytes;
  auto segments = coded_data.size() * 8 / 6;
  auto data = coded_data.data();

  for (size_t i = 0; i < segments; i++) {
    auto bit_idx = i * 6;
    auto byte_idx = bit_idx / 8;
    auto bit_offset = bit_idx % 8;

    uint8_t code = (data[byte_idx] << bit_offset);
    // Only symbols at offsets 4 and 6 span two bytes.
    if (bit_offset > 2)
      code |= (data[byte_idx + 1] >> (8 - bit_offset));
    code >>= 2;

    auto it = lookupTable.find(code);
    if (it == lookupTable.end()) {
      ESP_LOGV(TAG, "Invalid code 0x%02X at byte %zu of %zu", code, byte_idx,
               coded_data.size());
      return {};
    }

    if (i % 2 == 0)
      decodedBytes.push_back(it->second << 4);
    else
      decodedBytes.back() |= it->second;
  }

  // ESP_LOGV(TAG, "Successfully decoded %zu bytes", decodedBytes.size());
  return decodedBytes;
}

static const uint8_t CODE_WORDS[16] = {
    0b010110, 0b001101, 0b001110, 0b001011, 0b011100, 0b011001,
    0b011010, 0b010011, 0b101100, 0b100101, 0b100110, 0b100011,
    0b110100, 0b110001, 0b110010, 0b101001,
};

std::optional<std::vector<uint8_t>>
repair3of6(const std::vector<uint8_t> &coded_data,
           const std::function<bool(std::vector<uint8_t> &)> &is_valid,
           size_t max_bad, size_t *repaired) {
  const size_t segments = coded_data.size() * 8 / 6;
  const uint8_t *data = coded_data.data();
  std::vector<uint8_t> nibbles(segments);
  std::vector<size_t> bad;                        // positions of invalid symbols
  std::vector<std::vector<uint8_t>> candidates;   // nibbles one chip away

  for (size_t i = 0; i < segments; i++) {
    size_t bit_idx = i * 6, byte_idx = bit_idx / 8, bit_offset = bit_idx % 8;
    uint8_t code = (data[byte_idx] << bit_offset);
    if (bit_offset > 2)
      code |= (data[byte_idx + 1] >> (8 - bit_offset));
    code = (code >> 2) & 0x3F;

    std::vector<uint8_t> near;
    bool valid = false;
    for (uint8_t v = 0; v < 16; v++) {
      if (CODE_WORDS[v] == code) {
        nibbles[i] = v;
        valid = true;
        break;
      }
      if (__builtin_popcount(CODE_WORDS[v] ^ code) == 1)
        near.push_back(v);
    }
    if (valid)
      continue;
    if (near.empty() || bad.size() == max_bad)
      return {};
    bad.push_back(i);
    candidates.push_back(std::move(near));
  }
  if (bad.empty())
    return {};

  // Try every combination of candidates, odometer style.
  std::vector<size_t> pick(bad.size(), 0);
  while (true) {
    for (size_t k = 0; k < bad.size(); k++)
      nibbles[bad[k]] = candidates[k][pick[k]];

    std::vector<uint8_t> decoded;
    for (size_t i = 0; i < segments; i++) {
      if (i % 2 == 0)
        decoded.push_back(nibbles[i] << 4);
      else
        decoded.back() |= nibbles[i];
    }
    std::vector<uint8_t> check = decoded;
    if (is_valid(check)) {
      if (repaired)
        *repaired = bad.size();
      return decoded;
    }

    size_t k = 0;
    while (k < pick.size() && ++pick[k] == candidates[k].size())
      pick[k++] = 0;
    if (k == pick.size())
      return {};
  }
}

size_t encoded_size(size_t decoded_size) {
  // Every 2 bytes (4 nibbles by 6 bits = 24b) of decoded data is encoded into 3
  // bytes of coded data +1 for rounding up
  return (3 * decoded_size + 1) / 2;
}
} // namespace wmbus_radio
} // namespace esphome