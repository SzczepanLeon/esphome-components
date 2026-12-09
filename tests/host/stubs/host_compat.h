// Force-included in host builds. glibc and the ESP toolchains define `uint`
// (via <sys/types.h>); macOS does not, and a few drivers use it.
#pragma once
#include <sys/types.h>
#if defined(__APPLE__)
typedef unsigned int uint;
#endif
