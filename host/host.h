/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * Umbrella header for host-side translation units.
 *
 * game/ translation units must include <host_game.h> instead (strict int-only
 * ABI, never <stdbool.h>).
 */
#ifndef TGG_HOST_H
#define TGG_HOST_H

#include "host_game.h"
#include "host_io.h"
#include "host_av.h"
#include "host_state.h"
#include "host_rollback.h"
#include "host_online.h"
#include "host_ui.h"
#include "host_mods.h"

#endif
