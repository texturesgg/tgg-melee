/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * Clean NTSC 1.02 disc check and overlay bridge (backed by host/support).
 */
#include <stddef.h>
#include <stdlib.h>

#include "host.h"
#include "dvd/tgg_dvd.h"
#include "support/tgg_support.h"
#include "tgg_mods.h"

_Static_assert(sizeof(TggCleanOverlayFile) == sizeof(TggOverlayFile) &&
                   offsetof(TggCleanOverlayFile, disc_path) == offsetof(TggOverlayFile, disc_path) &&
                   offsetof(TggCleanOverlayFile, host_path) == offsetof(TggOverlayFile, host_path) &&
                   offsetof(TggCleanOverlayFile, size) == offsetof(TggOverlayFile, size),
               "TggCleanOverlayFile must match TggOverlayFile layout");

static void set_dvd_overlay(const TggCleanOverlayFile* files, size_t count)
{
    tgg_dvd_overlay_files((const TggOverlayFile*) files, count);
}

void host_disc_clean(const char* iso)
{
    const TggCleanHooks hooks = {
        .read_disc_file = tgg_dvd_read_file,
        .free_buf = free,
        .is_free_path = host_free_path,
        .set_overlay = set_dvd_overlay,
        .add_counted = tgg_mods_add_counted_file,
    };
    tgg_support_disc_clean(iso, &hooks);
}

void host_disc_overlay(const TggOverlayFile* files, size_t count)
{
    tgg_support_disc_overlay((const TggCleanOverlayFile*) files, count, set_dvd_overlay);
}

void host_disc_add_counted(void)
{
    tgg_support_disc_add_counted(tgg_mods_add_counted_file);
}
