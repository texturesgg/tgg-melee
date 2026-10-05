/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * Keeps a mod loadable on every glibc tgg-melee runs on (2.34 and later).
 *
 * glibc gives a function a new symbol version when it changes it, and a
 * library built against a newer glibc asks for that version, which an older
 * glibc doesn't have: the mod would load on the machine it was built on and
 * be refused on a player's. The SDK force-includes this header into every mod
 * source (tgg-game-sdk.json "force_includes"), so calls to these functions
 * bind to the oldest version of the same function instead. Mods link with
 * -lm, which the versions of the math functions need.
 *
 * It includes no system header: a mod's own feature macros (_GNU_SOURCE)
 * still apply to the headers it includes.
 */
#ifndef TGG_GLIBC_H
#define TGG_GLIBC_H

#if defined(__x86_64__) && defined(__linux__)

#define TGG_GLIBC_PIN_(ref, name, version) \
    __asm__(".symver " #ref ", " #name "@" version)

/* libm: new versions in glibc 2.35 to 2.44 */
TGG_GLIBC_PIN_(acosf, acosf, "GLIBC_2.2.5");
TGG_GLIBC_PIN_(acoshf, acoshf, "GLIBC_2.2.5");
TGG_GLIBC_PIN_(asinf, asinf, "GLIBC_2.2.5");
TGG_GLIBC_PIN_(atan2f, atan2f, "GLIBC_2.2.5");
TGG_GLIBC_PIN_(atanhf, atanhf, "GLIBC_2.2.5");
TGG_GLIBC_PIN_(cosh, cosh, "GLIBC_2.2.5");
TGG_GLIBC_PIN_(coshf, coshf, "GLIBC_2.2.5");
TGG_GLIBC_PIN_(exp10, exp10, "GLIBC_2.2.5");
TGG_GLIBC_PIN_(fmod, fmod, "GLIBC_2.2.5");
TGG_GLIBC_PIN_(fmodf, fmodf, "GLIBC_2.2.5");
TGG_GLIBC_PIN_(hypot, hypot, "GLIBC_2.2.5");
TGG_GLIBC_PIN_(hypotf, hypotf, "GLIBC_2.2.5");
TGG_GLIBC_PIN_(j0f, j0f, "GLIBC_2.2.5");
TGG_GLIBC_PIN_(j1f, j1f, "GLIBC_2.2.5");
TGG_GLIBC_PIN_(jnf, jnf, "GLIBC_2.2.5");
TGG_GLIBC_PIN_(lgammaf, lgammaf, "GLIBC_2.23");
TGG_GLIBC_PIN_(lgammaf_r, lgammaf_r, "GLIBC_2.2.5");
TGG_GLIBC_PIN_(log10f, log10f, "GLIBC_2.2.5");
TGG_GLIBC_PIN_(remainder, remainder, "GLIBC_2.2.5");
TGG_GLIBC_PIN_(remainderf, remainderf, "GLIBC_2.2.5");
TGG_GLIBC_PIN_(sinh, sinh, "GLIBC_2.2.5");
TGG_GLIBC_PIN_(sinhf, sinhf, "GLIBC_2.2.5");
TGG_GLIBC_PIN_(sqrtf, sqrtf, "GLIBC_2.2.5");
TGG_GLIBC_PIN_(tgammaf, tgammaf, "GLIBC_2.2.5");
TGG_GLIBC_PIN_(y0f, y0f, "GLIBC_2.2.5");
TGG_GLIBC_PIN_(y1f, y1f, "GLIBC_2.2.5");
TGG_GLIBC_PIN_(ynf, ynf, "GLIBC_2.2.5");

/* libc: glibc 2.38's headers send these to C23 versions (which also take
 * 0b prefixes) whenever _GNU_SOURCE is on */
TGG_GLIBC_PIN_(__isoc23_strtol, strtol, "GLIBC_2.2.5");
TGG_GLIBC_PIN_(__isoc23_strtoll, strtoll, "GLIBC_2.2.5");
TGG_GLIBC_PIN_(__isoc23_strtoul, strtoul, "GLIBC_2.2.5");
TGG_GLIBC_PIN_(__isoc23_strtoull, strtoull, "GLIBC_2.2.5");
TGG_GLIBC_PIN_(__isoc23_strtoimax, strtoimax, "GLIBC_2.2.5");
TGG_GLIBC_PIN_(__isoc23_strtoumax, strtoumax, "GLIBC_2.2.5");
TGG_GLIBC_PIN_(__isoc23_wcstol, wcstol, "GLIBC_2.2.5");
TGG_GLIBC_PIN_(__isoc23_wcstoll, wcstoll, "GLIBC_2.2.5");
TGG_GLIBC_PIN_(__isoc23_wcstoul, wcstoul, "GLIBC_2.2.5");
TGG_GLIBC_PIN_(__isoc23_wcstoull, wcstoull, "GLIBC_2.2.5");
TGG_GLIBC_PIN_(__isoc23_scanf, __isoc99_scanf, "GLIBC_2.7");
TGG_GLIBC_PIN_(__isoc23_sscanf, __isoc99_sscanf, "GLIBC_2.7");
TGG_GLIBC_PIN_(__isoc23_fscanf, __isoc99_fscanf, "GLIBC_2.7");
TGG_GLIBC_PIN_(__isoc23_vscanf, __isoc99_vscanf, "GLIBC_2.7");
TGG_GLIBC_PIN_(__isoc23_vsscanf, __isoc99_vsscanf, "GLIBC_2.7");
TGG_GLIBC_PIN_(__isoc23_vfscanf, __isoc99_vfscanf, "GLIBC_2.7");
TGG_GLIBC_PIN_(__isoc23_swscanf, __isoc99_swscanf, "GLIBC_2.7");
TGG_GLIBC_PIN_(__isoc23_vswscanf, __isoc99_vswscanf, "GLIBC_2.7");
/* GCC calls it for memcmp(...) == 0 when glibc declares it (2.35) */
TGG_GLIBC_PIN_(__memcmpeq, memcmp, "GLIBC_2.2.5");

#undef TGG_GLIBC_PIN_

#endif
#endif
