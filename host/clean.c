/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * Clean NTSC 1.02 disc check and overlay bridge (backed by host/support).
 */
#include <stddef.h>
#include <stdlib.h>

#include "host.h"
#include <gc_iso.h>
#include "support/tgg_support.h"
#include "tgg_mods.h"

_Static_assert(sizeof(TggCleanOverlayFile) == sizeof(GcOverlayFile) &&
                   offsetof(TggCleanOverlayFile, disc_path) == offsetof(GcOverlayFile, disc_path) &&
                   offsetof(TggCleanOverlayFile, host_path) == offsetof(GcOverlayFile, host_path) &&
                   offsetof(TggCleanOverlayFile, size) == offsetof(GcOverlayFile, size),
               "TggCleanOverlayFile must match GcOverlayFile layout");

static void set_dvd_overlay(const TggCleanOverlayFile* files, size_t count)
{
    gc_dvd_overlay_files((const GcOverlayFile*) files, count);
}

void host_disc_clean(const char* iso)
{
    const TggCleanHooks hooks = {
        .read_disc_file = gc_dvd_read_file,
        .free_buf = gc_dvd_free,
        .is_free_path = host_free_path,
        .set_overlay = set_dvd_overlay,
        .add_counted = tgg_mods_add_counted_file,
    };
    tgg_support_disc_clean(iso, &hooks);
}

void host_disc_overlay(const GcOverlayFile* files, size_t count)
{
    tgg_support_disc_overlay((const TggCleanOverlayFile*) files, count, set_dvd_overlay);
}

void host_disc_add_counted(void)
{
    tgg_support_disc_add_counted(tgg_mods_add_counted_file);
}
