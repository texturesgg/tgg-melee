/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * SDK entry points the decomp calls that aurora's headers do not declare.
 *
 * Definitions live either in host/sdk/*.c (GX fog adjustment and draw-done
 * wait, PAD sampling rate, THP) or on the host branch (VI, OS, cache,
 * audio). The 64-bit build of game/src includes this under TARGET_PC.
 */
#ifndef TGG_SDK_H
#define TGG_SDK_H

#include <dolphin/card.h>
#include <dolphin/gx.h>
#include <dolphin/types.h>

#ifdef __cplusplus
extern "C" {
#endif

/* host/sdk/pad.c */
void PADSetSamplingRate(u32 msec);

/* host/gfx (Rust GX frontend) */
void GXInitFogAdjTable(GXFogAdjTable* table, u16 width, f32 projmtx[4][4]);
void GXWaitDrawDone(void);

/* aurora's lib/dolphin/card.cpp defines this, card.h just doesn't declare it */
s32 CARDFormatAsync(s32 chan, CARDCallback callback);

/* host/sdk/ar.c */
int tgg_arq_deliver(void);

/* host/sdk/card.c */
int tgg_card_deliver(void);
void tgg_card_set_base_dir(const char* dir);

/* host/sdk/vi.c on the host branch; undefined here until the branches meet */
u16 VIPadFrameBufferWidth(u16 width);

#ifdef __cplusplus
}
#endif

#endif
