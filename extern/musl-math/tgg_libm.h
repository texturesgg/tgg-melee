/* tgg: musl 1.2.5's double math (extern/musl-math), the same bits on every
 * target */
#ifndef TGG_LIBM_H
#define TGG_LIBM_H
#include <stddef.h>
#ifdef __cplusplus
extern "C" {
#endif
double tgg_libm_sin(double), tgg_libm_cos(double), tgg_libm_tan(double);
double tgg_libm_asin(double), tgg_libm_acos(double), tgg_libm_atan(double), tgg_libm_atan2(double, double);
double tgg_libm_exp(double), tgg_libm_log(double), tgg_libm_log2(double), tgg_libm_log10(double);
double tgg_libm_pow(double, double);
/* Exact everywhere in IEEE, but C runtimes get the edges wrong (Wine's modf
 * gives +0 as the fraction of -0) */
double tgg_libm_modf(double, double*), tgg_libm_fmod(double, double);
double tgg_libm_frexp(double, int*), tgg_libm_ldexp(double, int);
double tgg_libm_sinh(double), tgg_libm_cosh(double), tgg_libm_tanh(double);
/* printf's %e, %f and %g (src/fmt_fp.c): fl is the flags "#0- +" as bits of (c - ' '), p < 0 for none */
size_t tgg_libm_fmt_fp(char *buf, size_t cap, double y, int w, int p, unsigned fl, int t);
#ifdef __cplusplus
}
#endif
#endif
