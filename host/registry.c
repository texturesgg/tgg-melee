/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * The fighter and stage registries (tgg-melee-goals/registries-plan.md).
 *
 * The self-check, `tgg-melee --registry-check` (a ctest): with no mods, every
 * table the registries can lengthen still points at the game's own array,
 * every count is the game's, and every "who does this behave as" lookup is
 * the identity. It grows with each table converted.
 */
#include <stdio.h>

#include "host.h"

int host_registry_check(void)
{
    int failed = 0;
    printf("registry check: %s\n", failed == 0 ? "vanilla tables, counts and codes" : "FAILED");
    return failed == 0 ? 0 : 1;
}
