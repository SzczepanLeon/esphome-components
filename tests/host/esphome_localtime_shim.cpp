// Linked only into build/decode_esphome_tz.
//
// Reproduces how ESPHome 2026.x runs on the device: ESPHome replaces
// localtime_r()/localtime() with its own timezone code, while mktime() stays
// the C library's and, with no TZ set, works in UTC. The tests run this
// decoder with TZ=UTC and a fixed local offset of +1 h (like CET), so code
// that pairs mktime() with localtime_r() shows dates one hour off here, just
// as on a real ESP32.
#include <time.h>

extern "C" struct tm *localtime_r(const time_t *timer, struct tm *result) {
  time_t local = *timer + 3600;
  return gmtime_r(&local, result);
}

extern "C" struct tm *localtime(const time_t *timer) {
  static struct tm buf;
  return localtime_r(timer, &buf);
}
