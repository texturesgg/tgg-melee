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

/* host/sdk/gx.cpp */
void GXInitFogAdjTable(GXFogAdjTable* table, u16 width, f32 projmtx[4][4]);
void GXWaitDrawDone(void);

/* host/sdk/vtxarray.c: aurora's GXSetArray needs an array's byte size, which
 * the archive's HSD_VertexArray blobs do not record */
struct HSD_PObjDesc;
void pc_vtx_array_scan(const struct HSD_PObjDesc* desc);
u32 pc_vtx_array_size(const void* data);

/* aurora's lib/dolphin/card.cpp defines this, card.h just doesn't declare it */
s32 CARDFormatAsync(s32 chan, CARDCallback callback);

/* host/sdk/vi.c on the host branch; undefined here until the branches meet */
u16 VIPadFrameBufferWidth(u16 width);

#ifdef __cplusplus
}
#endif

#endif
