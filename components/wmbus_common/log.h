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

#ifndef LOG_H
#define LOG_H

#include "always.h"
#include "exitcodes.h"
#include "esphome/core/log.h"

#include <string>
#include <vector>

enum class AddLogTimestamps {
  NotSet, Never, Always, Important
};

// Map wmbusmeters logging calls to ESPHome's logger.
void info(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
void notice(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
void notice_always(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
void notice_timestamp(const char *fmt, ...) __attribute__((format(printf, 1, 2)));

void warning(const char *fmt, ...) __attribute__((format(printf, 1, 2)));

// On ESP32 we log the error rather than terminating the firmware.
void errorAndExit(int status, const char *fmt, ...) __attribute__((format(printf, 2, 3)));
void error(const char *fmt, ...) __attribute__((format(printf, 1, 2)));

#define verbose(...) do { if (isVerboseEnabled()) { verbose_int(__VA_ARGS__); } } while (0)
void verbose_int(const char *fmt, ...) __attribute__((format(printf, 1, 2)));

#define trace(...) do { if (isTraceEnabled()) { trace_int(__VA_ARGS__); } } while (0)
void trace_int(const char *fmt, ...) __attribute__((format(printf, 1, 2)));

#define debug(...) do { if (isDebugEnabled()) { debug_int(__VA_ARGS__); } } while (0)
void debug_int(const char *fmt, ...) __attribute__((format(printf, 1, 2)));

#define debugPrefixed(prefix, content) do { if (isDebugEnabled()) { debug_prefixed_int(prefix, content); } } while (0)
void debug_prefixed_int(const char *prefix, const char *content);

void silentLogging(bool b);
void verboseEnabled(bool b);
void debugEnabled(bool b);
void traceEnabled(bool b);
void logTelegramsEnabled(bool b);
void internalTestingEnabled(bool b);
bool isInternalTestingEnabled();

bool isVerboseEnabled();
bool isDebugEnabled();
bool isTraceEnabled();
bool isLogTelegramsEnabled();

void debugPayload(const std::string &intro, std::vector<uchar> &payload);
void debugPayload(const std::string &intro, std::vector<uchar> &payload,
                  std::vector<uchar>::iterator &pos);
void debugPayloadSplit(const std::string &intro, std::vector<uchar> &payload,
                       std::vector<uchar>::iterator &pos);
void logTelegram(std::vector<uchar> &original, std::vector<uchar> &parsed,
                 int header_size, int suffix_size);

#endif  // LOG_H
