/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * AArch64: how a game function's entry becomes a jump to a stub.
 *
 * The game is compiled with -fpatchable-function-entry=1,0, so every game
 * function starts with one NOP. Hooking a function writes a B (a jump of
 * +-128 MB) into it, to a stub within that range of the game. x16 and x17
 * are the intra-procedure-call scratch registers, which no argument uses and
 * a linker's veneers may already clobber at a call, so a stub loads its hook
 * into x17 and jumps to the dispatcher through x16.
 */
#include "platform.h"

#include <string.h>

#define NOP 0xd503201fu
#define BTI_C 0xd503245fu

static uint32_t read32(const uint8_t* p)
{
    uint32_t v;
    memcpy(&v, p, sizeof v);
    return v;
}

static void write32(uint8_t* p, uint32_t v)
{
    memcpy(p, &v, sizeof v);
}

uint8_t* tgg_arch_entry(uint8_t* fn)
{
    return read32(fn) == BTI_C ? fn + 4 : fn;
}

bool tgg_arch_has_pad(const uint8_t* p)
{
    return read32(p) == NOP;
}

bool tgg_arch_in_reach(const uint8_t* pad, const uint8_t* stub)
{
    const intptr_t delta = (intptr_t) stub - (intptr_t) pad;
    return delta >= -TGG_NEAR && delta < TGG_NEAR;
}

void tgg_arch_write_stub(uint8_t* stub, tgg_hook* hook, const void* target)
{
    /* ldr x17, 16; ldr x16, 24; br x16; nop; .quad hook; .quad target */
    write32(stub + 0, 0x58000091u);
    write32(stub + 4, 0x580000b0u);
    write32(stub + 8, 0xd61f0200u);
    write32(stub + 12, NOP);
    memcpy(stub + 16, &hook, sizeof hook);
    memcpy(stub + 24, &target, sizeof target);
}

bool tgg_arch_patch_pad(uint8_t* pad, const uint8_t* stub)
{
    const intptr_t words = ((intptr_t) stub - (intptr_t) pad) / 4;
    const uint32_t b = 0x14000000u | ((uint32_t) words & 0x03ffffffu);
    uint8_t insn[4];
    memcpy(insn, &b, sizeof insn);
    return tgg_plat_write_code(pad, insn, sizeof insn);
}
