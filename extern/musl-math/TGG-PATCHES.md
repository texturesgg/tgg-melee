# musl 1.2.5's math, for Luau sim scripts

From git.musl-libc.org/git/musl tag v1.2.5 (0784374d561435f7c787a555aeab8ede699ed298),
`src/math`: the double `sin cos tan asin acos atan atan2 exp log log2 log10 pow sinh cosh tanh`
and what they use. MIT (COPYRIGHT).

- `prefix.h` (new), forced into every file: `__FP_FAST_FMA` undefined, so `exp`, `log`,
  `log2` and `pow` take their unfused path on every target (arm64 compilers define it);
  every symbol renamed `tgg_libm_*`.
- `internal/libm.h`: no `<endian.h>` or `fp_arch.h` (little-endian targets only); the
  float, long double and lgamma helpers' declarations removed.
- Built with `-ffp-contract=off -fno-fast-math` (and `-fno-tree-vectorize` on GCC).
- `src/exp_data.h`, `log_data.h`, `log2_data.h`, `pow_data.h`: no `<features.h>` (musl's own; glibc's is a different file, and Windows and macOS have none).
- `src/fmt_fp.c` (new): `src/stdio/vfprintf.c`'s `fmt_fp`, `pad`, `out` and `fmt_u`, with `double` for
  `long double` and `DBL_` for `LDBL_` (the form musl builds where the two are one type), writing
  to a buffer: `tgg_libm_fmt_fp`, for `string.format`'s `%e`, `%f` and `%g`.
