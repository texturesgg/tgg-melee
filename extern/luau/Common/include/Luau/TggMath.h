// tgg: the math functions whose results differ between C libraries, routed to
// the port's (host/luau_spike.cpp), which give the same bits on every
// platform. Included after <math.h> by the VM's math library, its fastcalls
// and the compiler's constant folding, so a script, its fastcalls and its
// folded constants all get the same answers. fmod, modf, frexp and ldexp are
// exact in IEEE but C runtimes get their edges wrong, so they go there too;
// sqrt, floor, ceil and fabs stay the C library's.
#pragma once

#include <math.h>
#include <stdint.h>

// tgg: number to integer, one way everywhere (the VM's conversions, its
// fastcalls, the compiler's folding). C's cast is undefined out of range, and
// x86 and arm64 answer differently (INT_MIN against saturation, NaN as
// INT_MIN against 0): truncate, anything not in int64 range (NaN too) is 0,
// then wrap to 32 bits
inline int64_t tgg_num2i64(double d)
{
    return (d > -9223372036854775808.0 && d < 9223372036854775808.0) ? (int64_t)d : 0;
}
inline int tgg_num2int(double d)
{
    return (int)(uint32_t)(uint64_t)tgg_num2i64(d);
}

extern "C" {
double tgg_luau_sin(double x);
double tgg_luau_cos(double x);
double tgg_luau_tan(double x);
double tgg_luau_asin(double x);
double tgg_luau_acos(double x);
double tgg_luau_atan(double x);
double tgg_luau_atan2(double y, double x);
double tgg_luau_sinh(double x);
double tgg_luau_cosh(double x);
double tgg_luau_tanh(double x);
double tgg_luau_exp(double x);
double tgg_luau_log(double x);
double tgg_luau_log2(double x);
double tgg_luau_log10(double x);
double tgg_luau_pow(double x, double y);
double tgg_libm_modf(double x, double* ip);
double tgg_libm_fmod(double x, double y);
double tgg_luau_frexp(double x, int* e);
double tgg_libm_ldexp(double x, int n);
}

#define sin tgg_luau_sin
#define cos tgg_luau_cos
#define tan tgg_luau_tan
#define asin tgg_luau_asin
#define acos tgg_luau_acos
#define atan tgg_luau_atan
#define atan2 tgg_luau_atan2
#define sinh tgg_luau_sinh
#define cosh tgg_luau_cosh
#define tanh tgg_luau_tanh
#define exp tgg_luau_exp
#define log tgg_luau_log
#define log2 tgg_luau_log2
#define log10 tgg_luau_log10
#define pow tgg_luau_pow
#define modf tgg_libm_modf
#define fmod tgg_libm_fmod
#define frexp tgg_luau_frexp
#define ldexp tgg_libm_ldexp
