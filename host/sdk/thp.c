/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * THP movie decoding, used by lbMthp_8001F410/lbMthp8001FAA0.
 *
 * The decomp's implementation (game/libs/dolphin/src/dolphin/thp/THPDec.c)
 * is the console player: it includes the PPC SDK umbrella header and reads
 * the movie's own headers through the disc layout, so it cannot be built
 * here as is. These are stubs, so a movie decodes to nothing.
 *
 * TODO: bring up a real host decoder. melee-pc's src/thp/THPDec.c is a
 * complete port of the same file and is the model for one.
 */
#include <dolphin/thp/thp.h>

void THPInit(void) {}

s32 THPDec_8032FD40(THPDec_8032FD40_Data* arg0, u16 arg1)
{
    (void) arg0;
    (void) arg1;
    return 0;
}

s32 THPDec_8032F8D4(u8* data, THPDec_8032FD40_Data* out)
{
    (void) data;
    (void) out;
    return 0;
}

THPFileInfo* THPVideoDecode(void* header, void* status_out, THPFileInfo* work,
                            void* data, THPDec_8032FD40_Data* desc)
{
    (void) header;
    (void) status_out;
    (void) data;
    (void) desc;
    return work;
}

void THPDec_80331340(THPFileInfo* info, void* y, void* u, void* v)
{
    (void) info;
    (void) y;
    (void) u;
    (void) v;
}

void THPDec_803313D0(THPFileInfo* info, void* y, void* u, void* v, u32 width)
{
    (void) info;
    (void) y;
    (void) u;
    (void) v;
    (void) width;
}
