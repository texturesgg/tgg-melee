/* SPDX-License-Identifier: GPL-3.0-or-later */
/* The register block of one hooked call on x86-64 Microsoft x64: what
 * windows/win64_x86_64.S saves at a hooked function's entry and replays into
 * the next callee. Four integer and four floating-point argument registers,
 * and the caller's stack arguments, which sit above the 32 bytes of shadow
 * space. The offsets are fixed: the assembly addresses every field by number. */
#ifndef TGG_ABI_H
#define TGG_ABI_H

#include <stddef.h>
#include <stdint.h>

typedef struct tgg_regs {
    uint64_t gpr[4];        /*   0: rcx rdx r8 r9 */
    uint8_t xmm[4][16];     /*  32: xmm0-xmm3 */
    uint64_t ret_rax;       /*  96 */
    uint64_t pad0;          /* 104 */
    uint8_t ret_xmm0[16];   /* 112 */
    const uint8_t* stack;   /* 128: the caller's stack arguments */
    uint64_t pad1;          /* 136 */
} __attribute__((aligned(16))) tgg_regs;

_Static_assert(sizeof(tgg_regs) == 144, "tgg_regs layout is fixed by the dispatcher");
_Static_assert(offsetof(tgg_regs, ret_rax) == 96, "tgg_regs layout");
_Static_assert(offsetof(tgg_regs, stack) == 128, "tgg_regs layout");

/* The return registers, which a hook's own call must not disturb (hooks.c keeps
 * them around the after hooks). */
#define TGG_REGS_RET(r) ((void*) &(r)->ret_rax)
#define TGG_REGS_RET_SIZE 32

#endif
