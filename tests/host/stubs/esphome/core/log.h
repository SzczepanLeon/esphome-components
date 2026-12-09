// Host build stub for esphome/core/log.h, used only by tests/host.
// wmbus_common only needs the logging macros; on the host they print to stderr
// when WMBUS_TEST_VERBOSE is set and are discarded otherwise.
#pragma once
#include <cstdio>
#include <cstdlib>

namespace wmbus_test {
inline bool log_enabled() {
  static const bool v = std::getenv("WMBUS_TEST_VERBOSE") != nullptr;
  return v;
}
}  // namespace wmbus_test

#define WMBUS_TEST_LOG_(lvl, tag, fmt, ...)                                        \
  do {                                                                             \
    if (wmbus_test::log_enabled())                                                     \
      std::fprintf(stderr, "[" lvl "][%s] " fmt "\n", tag, ##__VA_ARGS__);         \
  } while (0)

#define ESP_LOGE(tag, fmt, ...) WMBUS_TEST_LOG_("E", tag, fmt, ##__VA_ARGS__)
#define ESP_LOGW(tag, fmt, ...) WMBUS_TEST_LOG_("W", tag, fmt, ##__VA_ARGS__)
#define ESP_LOGI(tag, fmt, ...) WMBUS_TEST_LOG_("I", tag, fmt, ##__VA_ARGS__)
#define ESP_LOGD(tag, fmt, ...) WMBUS_TEST_LOG_("D", tag, fmt, ##__VA_ARGS__)
#define ESP_LOGV(tag, fmt, ...) WMBUS_TEST_LOG_("V", tag, fmt, ##__VA_ARGS__)
#define ESP_LOGCONFIG(tag, fmt, ...) WMBUS_TEST_LOG_("C", tag, fmt, ##__VA_ARGS__)
#define esph_log_e(tag, fmt, ...) ESP_LOGE(tag, fmt, ##__VA_ARGS__)
#define esph_log_w(tag, fmt, ...) ESP_LOGW(tag, fmt, ##__VA_ARGS__)
#define esph_log_i(tag, fmt, ...) ESP_LOGI(tag, fmt, ##__VA_ARGS__)
#define esph_log_d(tag, fmt, ...) ESP_LOGD(tag, fmt, ##__VA_ARGS__)
#define esph_log_v(tag, fmt, ...) ESP_LOGV(tag, fmt, ##__VA_ARGS__)
