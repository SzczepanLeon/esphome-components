#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace esphome {
inline std::string format_hex(const std::vector<uint8_t> &data) {
  const char *digits = "0123456789ABCDEF";
  std::string result;
  for (uint8_t byte : data) {
    result += digits[byte >> 4];
    result += digits[byte & 0x0f];
  }
  return result;
}
}  // namespace esphome
