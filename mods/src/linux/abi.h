/* SPDX-License-Identifier: GPL-3.0-or-later */
/* The register block of one hooked call on x86-64 System V: what linux/sysv_x86_64.S
 * saves at a hooked function's entry and replays into the next callee. The offsets
 * are fixed: the assembly addresses every field by number. */
#ifndef TGG_ABI_H
#define TGG_ABI_H

#include <stddef.h>
#include <stdint.h>

typedef struct tgg_regs {
    uint64_t gpr[6];        /*   0: rdi rsi rdx rcx r8 r9 */
    uint64_t rax;           /*  48: vector-register count for variadics */
    uint64_t pad0;          /*  56 */
    uint8_t xmm[8][16];     /*  64: xmm0-xmm7 */
    uint64_t ret_rax;       /* 192 */
    uint64_t ret_rdx;       /* 200 */
    uint8_t ret_xmm0[16];   /* 208 */
    uint8_t ret_xmm1[16];   /* 224 */
    const uint8_t* stack;   /* 240: the caller's stack arguments */
    uint64_t pad1;          /* 248 */
} __attribute__((aligned(16))) tgg_regs;

_Static_assert(sizeof(tgg_regs) == 256, "tgg_regs layout is fixed by the dispatcher");
_Static_assert(offsetof(tgg_regs, ret_rax) == 192, "tgg_regs layout");
_Static_assert(offsetof(tgg_regs, stack) == 240, "tgg_regs layout");

/* The return registers, which a hook's own call must not disturb (hooks.c keeps
 * them around the after hooks). */
#define TGG_REGS_RET(r) ((void*) &(r)->ret_rax)
#define TGG_REGS_RET_SIZE 48

#endif
