// Force-included in host builds. glibc and the ESP toolchains define `uint`
// (via <sys/types.h>); macOS does not, and a few drivers use it.
#pragma once
#include <sys/types.h>
#if defined(__APPLE__)
typedef unsigned int uint;
#endif
// Simulate ESP-IDF / picolibc <sys/param.h> HZ macro (pulled in by time/sntp)
// so host CI catches any regression if units.h drops its #undef HZ guard.
#ifndef HZ
#define HZ (100)
#endif
