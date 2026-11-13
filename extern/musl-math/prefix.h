/* tgg: forced into every musl file (CMakeLists.txt). The same arithmetic on
 * every target: no fused multiply-add path (arm64 compilers define
 * __FP_FAST_FMA, x86-64 ones don't), and every symbol renamed so nothing
 * meets the system's libm. */
/* The system headers first, as they are: the renames are for musl's own code */
#include <float.h>
#include <math.h>
#include <stdint.h>
/* musl computes in double_t, which MinGW defines as long double: x87 precision */
#define double_t double
#define float_t float
#undef __FP_FAST_FMA
#define hidden
#define sin tgg_libm_sin
#define cos tgg_libm_cos
#define tan tgg_libm_tan
#define asin tgg_libm_asin
#define acos tgg_libm_acos
#define atan tgg_libm_atan
#define atan2 tgg_libm_atan2
#define exp tgg_libm_exp
#define log tgg_libm_log
#define log2 tgg_libm_log2
#define log10 tgg_libm_log10
#define pow tgg_libm_pow
#define sinh tgg_libm_sinh
#define cosh tgg_libm_cosh
#define tanh tgg_libm_tanh
#define expm1 tgg_libm_expm1
#define __sin tgg_libm___sin
#define __cos tgg_libm___cos
#define __tan tgg_libm___tan
#define __rem_pio2 tgg_libm___rem_pio2
#define __rem_pio2_large tgg_libm___rem_pio2_large
#define __expo2 tgg_libm___expo2
#define __math_oflow tgg_libm___math_oflow
#define __math_uflow tgg_libm___math_uflow
#define __math_xflow tgg_libm___math_xflow
#define __math_invalid tgg_libm___math_invalid
#define __math_divzero tgg_libm___math_divzero
#define __exp_data tgg_libm___exp_data
#define __log_data tgg_libm___log_data
#define __log2_data tgg_libm___log2_data
#define __pow_log_data tgg_libm___pow_log_data

/* The renamed functions, which the system math.h above declared by their own names */
#include "tgg_libm.h"
double tgg_libm_expm1(double);
#define modf tgg_libm_modf
#define fmod tgg_libm_fmod
#define frexp tgg_libm_frexp
#define ldexp tgg_libm_ldexp
#define scalbn tgg_libm_scalbn
double tgg_libm_scalbn(double, int);
