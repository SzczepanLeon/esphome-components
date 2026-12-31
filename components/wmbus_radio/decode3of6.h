#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <vector>

namespace esphome {
namespace wmbus_radio {
std::optional<std::vector<uint8_t>>
decode3of6(std::vector<uint8_t> &coded_data);
size_t encoded_size(size_t decoded_size);

// Repairs a 3-of-6 coded frame that has up to max_bad invalid symbols.
// A single wrong chip turns a valid code word into an invalid one with two or
// four ones, so every valid code word one chip away is a candidate. Each
// combination of candidates is decoded and passed to is_valid (for example the
// block CRC check); the first one it accepts is returned. is_valid gets a copy
// it may modify. Returns nothing if the frame has no invalid symbols, has more
// than max_bad of them, or no combination is accepted.
std::optional<std::vector<uint8_t>>
repair3of6(const std::vector<uint8_t> &coded_data,
           const std::function<bool(std::vector<uint8_t> &)> &is_valid,
           size_t max_bad, size_t *repaired = nullptr);
} // namespace wmbus_radio
} // namespace esphome