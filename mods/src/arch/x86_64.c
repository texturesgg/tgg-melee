/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * x86-64: how a game function's entry becomes a jump to a stub.
 *
 * The game is compiled with -fpatchable-function-entry=5,0, so every game
 * function starts with five one-byte NOPs (or one five-byte NOP). Hooking a
 * function writes a rel32 jump into that pad, to a stub within jump range of
 * the game. Both x86-64 calling conventions leave r11 free at a function's
 * entry, so a stub loads its hook there and jumps to the dispatcher.
 */
#include "platform.h"

#include <string.h>

uint8_t* tgg_arch_entry(uint8_t* fn)
{
    static const uint8_t endbr64[4] = {0xf3, 0x0f, 0x1e, 0xfa};
    return memcmp(fn, endbr64, sizeof endbr64) == 0 ? fn + sizeof endbr64 : fn;
}

bool tgg_arch_has_pad(const uint8_t* p)
{
    static const uint8_t nops[2][TGG_PAD_SIZE] = {
        {0x90, 0x90, 0x90, 0x90, 0x90},
        {0x0f, 0x1f, 0x44, 0x00, 0x00},
    };
    return memcmp(p, nops[0], TGG_PAD_SIZE) == 0 || memcmp(p, nops[1], TGG_PAD_SIZE) == 0;
}

bool tgg_arch_in_reach(const uint8_t* pad, const uint8_t* stub)
{
    const intptr_t delta = (intptr_t) stub - (intptr_t) (pad + TGG_PAD_SIZE);
    return delta >= INT32_MIN && delta <= INT32_MAX;
}

static void put_abs_jump(uint8_t* at, const void* target)
{
    /* jmp *0(%rip); .quad target */
    static const uint8_t jmp[6] = {0xff, 0x25, 0, 0, 0, 0};
    memcpy(at, jmp, sizeof jmp);
    memcpy(at + sizeof jmp, &target, sizeof target);
}

void tgg_arch_write_stub(uint8_t* stub, tgg_hook* hook, const void* target)
{
    if (hook == NULL) {
        put_abs_jump(stub, target);
        return;
    }
    /* movabs $hook, %r11; then into the dispatcher */
    stub[0] = 0x49;
    stub[1] = 0xbb;
    memcpy(stub + 2, &hook, sizeof hook);
    put_abs_jump(stub + 10, target);
}

bool tgg_arch_patch_pad(uint8_t* pad, const uint8_t* stub)
{
    const size_t page = tgg_plat_page_size();
    uint8_t* first = (uint8_t*) ((uintptr_t) pad & ~(page - 1));
    const size_t span = (size_t) (pad + TGG_PAD_SIZE - first);
    /* RWX, not RW: the runtime's own code may share the page. */
    if (!tgg_plat_protect(first, span, TGG_PROT_RWX)) {
        return false;
    }
    const int32_t rel = (int32_t) ((intptr_t) stub - (intptr_t) (pad + TGG_PAD_SIZE));
    pad[0] = 0xe9;
    memcpy(pad + 1, &rel, sizeof rel);
    if (!tgg_plat_protect(first, span, TGG_PROT_RX)) {
        tgg_mods_log("could not make %p read-only again", (void*) first);
    }
    return true;
}
