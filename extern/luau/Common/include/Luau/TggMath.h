// tgg: the math functions whose results differ between C libraries, routed to
// the port's (host/luau_spike.cpp), which give the same bits on every
// platform. Included after <math.h> by the VM's math library, its fastcalls
// and the compiler's constant folding, so a script, its fastcalls and its
// folded constants all get the same answers. fmod, frexp, ldexp, sqrt, floor,
// ceil and fabs stay the C library's: IEEE makes them exact everywhere.
#pragma once

#include <math.h>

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
