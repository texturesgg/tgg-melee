/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * GX entry points the decomp calls that aurora does not implement.
 *
 * GXInitFogAdjTable is the decomp's own implementation (game/libs/dolphin/
 * src/dolphin/gx/GXPixel.c) moved onto the host. It only reads the
 * projection matrix, so it is ABI independent.
 *
 * GXWaitDrawDone follows melee-pc's src/pc/gx.c (GPL-3.0-or-later): flush
 * the shadow state, then block until aurora's command processor has run it.
 * aurora keeps the command processor behind a private header (it needs
 * aurora's build-only dependencies), so drain() is forward declared here.
 *
 * The port builds the decomp with -Dbool=int (MeleeConfig); that macro
 * replaces C++'s bool keyword too, so it is dropped for this translation
 * unit before any C++ header is read.
 */
#undef bool

#include <math.h>

#include <dolphin/gx.h>
#include <dolphin/gx/GXAurora.h>

#include <sdk/sdk.h>

extern "C" int host_headless(void);

namespace aurora::gx::fifo {
void drain();
}

void GXInitFogAdjTable(GXFogAdjTable* table, u16 width, f32 projmtx[4][4])
{
    f32 xi;
    f32 iw;
    f32 rangeVal;
    f32 nearZ;
    f32 sideX;
    u32 i;

    if (0.0 == projmtx[3][3]) {
        nearZ = projmtx[2][3] / (projmtx[2][2] - 1.0f);
        sideX = (nearZ * (1.0f + projmtx[0][2])) / projmtx[0][0];
    } else {
        nearZ = (1.0f + projmtx[2][3]) / projmtx[2][2];
        sideX = -(projmtx[0][3] - 1.0f) / projmtx[0][0];
    }

    iw = 2.0f / width;
    for (i = 0; i < 10; i++) {
        xi = (i + 1) << 5;
        xi *= iw;
        xi *= sideX;
        rangeVal = sqrtf(1.0f + ((xi * xi) / (nearZ * nearZ)));
        table->r[i] = (u32) (256.0f * rangeVal) & 0xFFF;
    }
}

void GXWaitDrawDone(void)
{
    GXFlush();
    aurora::gx::fifo::drain();
}

extern "C" void host_gx_set_draws_blocking(int blocking)
{
    static int current = 0;
    if (host_headless()) {
        return;
    }
    const int want = blocking != 0;
    if (want == current) {
        return;
    }
    current = want;
    AuroraSetDrawsBlocking(want != 0);
}
