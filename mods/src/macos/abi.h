/* SPDX-License-Identifier: GPL-3.0-or-later */
/* The register block of one hooked call on AArch64 (Apple's variant of the
 * AAPCS64): what macos/apple_arm64.S saves at a hooked function's entry and
 * replays into the next callee. Eight integer and eight vector argument
 * registers, x8 (where a struct returned in memory goes, which no argument
 * uses), and the caller's stack arguments. The offsets are fixed: the assembly
 * addresses every field by number. */
#ifndef TGG_ABI_H
#define TGG_ABI_H

#include <stddef.h>
#include <stdint.h>

typedef struct tgg_regs {
    uint64_t gpr[9];        /*   0: x0-x7, x8 */
    uint64_t pad0;          /*  72 */
    uint8_t v[8][16];       /*  80: q0-q7 */
    uint64_t ret_x[2];      /* 208: x0 x1 */
    uint8_t ret_v[4][16];   /* 224: q0-q3 (a struct of up to four floats or doubles) */
    const uint8_t* stack;   /* 288: the caller's stack arguments */
    uint64_t pad1;          /* 296 */
} __attribute__((aligned(16))) tgg_regs;

_Static_assert(sizeof(tgg_regs) == 304, "tgg_regs layout is fixed by the dispatcher");
_Static_assert(offsetof(tgg_regs, v) == 80, "tgg_regs layout");
_Static_assert(offsetof(tgg_regs, ret_x) == 208, "tgg_regs layout");
_Static_assert(offsetof(tgg_regs, stack) == 288, "tgg_regs layout");

/* The return registers, which a hook's own call must not disturb (hooks.c keeps
 * them around the after hooks). */
#define TGG_REGS_RET(r) ((void*) &(r)->ret_x)
#define TGG_REGS_RET_SIZE 80

#endif
