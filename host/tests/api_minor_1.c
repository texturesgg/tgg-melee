/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Verifies Mod API 1.2 headers exclude 1.2 declarations when TGG_API_TARGET_MINOR=1. */
#define TGG_RUNTIME 1
#define TGG_API_TARGET_MINOR 1
#include "tgg/handoff.h"
#include "tgg/status.h"

#if defined(tgg_status_set)
#error "tgg_status_set must not be defined for TGG_API_TARGET_MINOR=1"
#endif
#if defined(tgg_status_emit)
#error "tgg_status_emit must not be defined for TGG_API_TARGET_MINOR=1"
#endif
#if defined(tgg_handoff_register)
#error "tgg_handoff_register must not be defined for TGG_API_TARGET_MINOR=1"
#endif

int api_minor_1_ok(void)
{
    return 1;
}
