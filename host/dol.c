/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * Data the decomp has only as extracts of the game's executable (the SIS
 * and debug fonts), copied at startup from the player's own disc. The
 * matching build generates them from main.dol; the port reads main.dol
 * through aurora instead, so no game data is in the build.
 */
#include <dolphin/dvd.h>

#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include <sysdolphin/baselib/hsd_3915.h>
#include <sysdolphin/baselib/sislib_font.h>

#include "host.h"

extern TextGlyphTexture HSD_SisLib_FontAtlas[287];
extern DebugFontGlyph HSD_DebugFontAtlas[128];

static uint32_t be32(const uint8_t* p)
{
    return (uint32_t) p[0] << 24 | (uint32_t) p[1] << 16 | (uint32_t) p[2] << 8 |
           p[3];
}

/* Copies `size` bytes at GameCube address `address` from the DOL's text and
 * data sections. The DOL header lists 7 text and 11 data sections: file
 * offsets at 0x00, load addresses at 0x48, sizes at 0x90. */
static bool copy(const uint8_t* dol, int32_t dol_size, uint32_t address,
                 void* out, size_t size)
{
    if (dol_size < 0) {
        return false;
    }
    for (int i = 0; i < 18; i++) {
        uint32_t offset = be32(dol + i * 4);
        uint32_t start = be32(dol + 0x48 + i * 4);
        uint32_t length = be32(dol + 0x90 + i * 4);
        if (size <= length && address >= start && address - start <= length - size) {
            uint64_t at = (uint64_t) offset + (address - start);
            if (at > (uint64_t) dol_size || size > (uint64_t) dol_size - at) {
                return false;
            }
            memcpy(out, dol + at, size);
            return true;
        }
    }
    return false;
}

bool host_dol_load(void)
{
    s32 size = 0;
    const u8* dol = DVDGetDOLLocation(&size);
    if (dol == NULL || size < 0x100) {
        return false;
    }
    /* Addresses and sizes from the decomp's config/GALE01/symbols.txt */
    return copy(dol, size, 0x8040CD40, HSD_SisLib_FontAtlas,
                sizeof(HSD_SisLib_FontAtlas)) &&
           copy(dol, size, 0x804088B8, HSD_DebugFontAtlas,
                sizeof(HSD_DebugFontAtlas));
}
