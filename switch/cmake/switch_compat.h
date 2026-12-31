// Switch (newlib) compatibility shim, force-included into every source file of the
// Switch build (cmake/switch-aarch64.cmake puts it on every compile line with
// -include).
//
// The Switch's C library is newlib and the game is built as strict ISO C++ (-std=c++20,
// so __STRICT_ANSI__ is defined). newlib hides every POSIX name behind its feature-test
// macros in that mode: strnlen, timegm, setenv, popen and the rest stop being declared
// altogether. _DEFAULT_SOURCE turns POSIX.1-2024 with the BSD and SVr4 extensions back
// on. It has to be defined before any system header is read, which is why it comes
// before this file's own includes.

#ifndef _DEFAULT_SOURCE
#define _DEFAULT_SOURCE 1
#endif

// The platform's own macro. devkitPro's Platform/NintendoSwitch.cmake puts -D__SWITCH__
// on the command line; SDL keys SDL_PLATFORM_SWITCH (and the game's own platform
// branches) off it.
#ifndef __SWITCH__
#define __SWITCH__ 1
#endif

#pragma once

#include <limits.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

// Strict ISO C++20 (-std=c++20 sets __STRICT_ANSI__) can hide C99 LLONG_* macros in
// newlib's <limits.h>, which Lua 5.5.1's luaconf.h checks as a proxy for `long long`.
#ifndef LLONG_MAX
#define LLONG_MAX __LONG_LONG_MAX__
#endif
#ifndef LLONG_MIN
#define LLONG_MIN (-LLONG_MAX - 1LL)
#endif
#ifndef ULLONG_MAX
#define ULLONG_MAX (LLONG_MAX * 2ULL + 1ULL)
#endif

// libnx's <netinet/in.h> is FreeBSD's: the address families (AF_INET and AF_INET6) live
// in <sys/socket.h>, which newlib does not have. The engine's net code includes
// <netinet/in.h> and expects the families there.
#if defined(__cplusplus)
#include <sys/socket.h>
#endif

// timegm() is POSIX.1-2024 and neither newlib nor libnx has it, but the memory card
// timestamps and the licence test's dates need it. days_from_civil, exact for the
// proleptic Gregorian calendar, so this is timegm's UTC result.
#ifndef GT4R_HAVE_TIMEGM
static inline time_t gt4r_timegm(struct tm* tm) {
    long long y = tm->tm_year + 1900;
    long long m = tm->tm_mon + 1;
    long long d = tm->tm_mday;
    const long long h = tm->tm_hour, mi = tm->tm_min, s = tm->tm_sec;
    y -= (m <= 2);                                       // March starts the year here
    const long long era = (y >= 0 ? y : y - 399) / 400;  // 400-year cycles
    const long long yoe = y - era * 400;                 // the year inside the cycle
    const long long doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
    const long long doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    const long long days = era * 146097 + doe - 719468; // days since 1970-01-01
    return (time_t)(days * 86400LL + h * 3600LL + mi * 60LL + s);
}
#define timegm gt4r_timegm
#endif
