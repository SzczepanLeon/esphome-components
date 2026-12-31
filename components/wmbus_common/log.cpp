/*
 Copyright (C) 2017-2026 Fredrik Öhrström (gpl-3.0-or-later)

 This program is free software: you can redistribute it and/or modify
 it under the terms of the GNU General Public License as published by
 the Free Software Foundation, either version 3 of the License, or
 (at your option) any later version.

 This program is distributed in the hope that it will be useful,
 but WITHOUT ANY WARRANTY; without even the implied warranty of
 MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 GNU General Public License for more details.

 You should have received a copy of the GNU General Public License
 along with this program.  If not, see <http://www.gnu.org/licenses/>.
*/

#include "log.h"
#include "util.h"

#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <vector>

namespace {

static const char *const LOG_TAG = "wmbusmeters";

static bool silent_enabled_ = false;
#if defined(ESPHOME_LOG_LEVEL)
static bool verbose_enabled_ = (ESPHOME_LOG_LEVEL >= ESPHOME_LOG_LEVEL_DEBUG);
static bool debug_enabled_ = (ESPHOME_LOG_LEVEL >= ESPHOME_LOG_LEVEL_VERBOSE);
static bool trace_enabled_ = (ESPHOME_LOG_LEVEL >= ESPHOME_LOG_LEVEL_VERY_VERBOSE);
#else
static bool verbose_enabled_ = true;
static bool debug_enabled_ = true;
static bool trace_enabled_ = true;
#endif
static bool log_telegrams_enabled_ = false;

static std::string format_log_message(const char *fmt, va_list args) {
  char local[256];
  va_list copy;
  va_copy(copy, args);
  int n = vsnprintf(local, sizeof(local), fmt, copy);
  va_end(copy);

  if (n <= 0)
    return {};

  std::string out;
  if (n < static_cast<int>(sizeof(local))) {
    out.assign(local, static_cast<size_t>(n));
  } else {
    std::vector<char> buf(static_cast<size_t>(n) + 1);
    va_copy(copy, args);
    int written = vsnprintf(buf.data(), buf.size(), fmt, copy);
    va_end(copy);
    if (written <= 0)
      return {};
    out.assign(buf.data(), static_cast<size_t>(written));
  }

  while (!out.empty() && (out.back() == '\n' || out.back() == '\r'))
    out.pop_back();
  return out;
}

}  // namespace

void silentLogging(bool b) { silent_enabled_ = b; }
void verboseEnabled(bool b) { verbose_enabled_ = b; }
void debugEnabled(bool b) { debug_enabled_ = b; }
void traceEnabled(bool b) { trace_enabled_ = b; }
void logTelegramsEnabled(bool b) { log_telegrams_enabled_ = b; }

bool isVerboseEnabled() { return verbose_enabled_ && !silent_enabled_; }
bool isDebugEnabled() { return debug_enabled_ && !silent_enabled_; }
bool isTraceEnabled() { return trace_enabled_ && !silent_enabled_; }
bool isLogTelegramsEnabled() { return log_telegrams_enabled_ && !silent_enabled_; }

void info(const char *fmt, ...) {
  if (silent_enabled_)
    return;
  va_list args;
  va_start(args, fmt);
  std::string msg = format_log_message(fmt, args);
  va_end(args);
  ESP_LOGI(LOG_TAG, "%s", msg.c_str());
}

void notice(const char *fmt, ...) {
  if (silent_enabled_)
    return;
  va_list args;
  va_start(args, fmt);
  std::string msg = format_log_message(fmt, args);
  va_end(args);
  ESP_LOGI(LOG_TAG, "%s", msg.c_str());
}

void notice_always(const char *fmt, ...) {
  va_list args;
  va_start(args, fmt);
  std::string msg = format_log_message(fmt, args);
  va_end(args);
  ESP_LOGI(LOG_TAG, "%s", msg.c_str());
}

void notice_timestamp(const char *fmt, ...) {
  if (silent_enabled_)
    return;
  va_list args;
  va_start(args, fmt);
  std::string msg = format_log_message(fmt, args);
  va_end(args);
  ESP_LOGI(LOG_TAG, "%s", msg.c_str());
}

void warning(const char *fmt, ...) {
  if (silent_enabled_)
    return;
  va_list args;
  va_start(args, fmt);
  std::string msg = format_log_message(fmt, args);
  va_end(args);
  ESP_LOGW(LOG_TAG, "%s", msg.c_str());
}

void error(const char *fmt, ...) {
  va_list args;
  va_start(args, fmt);
  std::string msg = format_log_message(fmt, args);
  va_end(args);
  ESP_LOGE(LOG_TAG, "%s", msg.c_str());
}

void errorAndExit(int /*status*/, const char *fmt, ...) {
  va_list args;
  va_start(args, fmt);
  std::string msg = format_log_message(fmt, args);
  va_end(args);
  ESP_LOGE(LOG_TAG, "%s", msg.c_str());
}

void verbose_int(const char *fmt, ...) {
  va_list args;
  va_start(args, fmt);
  std::string msg = format_log_message(fmt, args);
  va_end(args);
  ESP_LOGD(LOG_TAG, "%s", msg.c_str());
}

void debug_int(const char *fmt, ...) {
  va_list args;
  va_start(args, fmt);
  std::string msg = format_log_message(fmt, args);
  va_end(args);
  ESP_LOGV(LOG_TAG, "%s", msg.c_str());
}

void trace_int(const char *fmt, ...) {
  va_list args;
  va_start(args, fmt);
  std::string msg = format_log_message(fmt, args);
  va_end(args);
  ESP_LOGV(LOG_TAG, "%s", msg.c_str());
}

void debug_prefixed_int(const char *prefix, const char *content) {
  if (content == nullptr)
    return;
  const char *p = content;
  while (*p != '\0') {
    const char *nl = std::strchr(p, '\n');
    if (nl == nullptr) {
      ESP_LOGV(LOG_TAG, "%s%s", prefix ? prefix : "", p);
      break;
    }
    std::string line(p, static_cast<size_t>(nl - p));
    ESP_LOGV(LOG_TAG, "%s%s", prefix ? prefix : "", line.c_str());
    p = nl + 1;
  }
}

void debugPayload(const std::string &intro, std::vector<uchar> &payload) {
  if (isDebugEnabled()) {
    std::string msg = bin2hex(payload);
    debug("%s \"%s\"\n", intro.c_str(), msg.c_str());
  }
}

void debugPayload(const std::string &intro, std::vector<uchar> &payload,
                  std::vector<uchar>::iterator &pos) {
  if (isDebugEnabled()) {
    std::string msg = bin2hex(pos, payload.end(), 1024);
    debug("%s \"%s\"\n", intro.c_str(), msg.c_str());
  }
}

void debugPayloadSplit(const std::string &intro, std::vector<uchar> &payload,
                       std::vector<uchar>::iterator &pos) {
  if (isDebugEnabled()) {
    std::string first = bin2hex(payload.begin(), pos, 1024);
    std::string second = bin2hex(pos, payload.end(), 1024);
    debug("%s \"%s_%s\"\n", intro.c_str(), first.c_str(), second.c_str());
  }
}

void logTelegram(std::vector<uchar> &original, std::vector<uchar> &parsed,
                 int header_size, int suffix_size) {
  if (!isLogTelegramsEnabled() && !isDebugEnabled())
    return;
  std::vector<uchar> content;
  if (header_size >= 0 && suffix_size >= 0 &&
      static_cast<size_t>(header_size + suffix_size) <= parsed.size()) {
    content.insert(content.end(), parsed.begin() + header_size,
                   parsed.end() - suffix_size);
  }
  std::string orig = bin2hex(original);
  std::string body = bin2hex(content);
  debug("(wmbus) telegram original=\"%s\" content=\"%s\"\n", orig.c_str(),
        body.c_str());
}
