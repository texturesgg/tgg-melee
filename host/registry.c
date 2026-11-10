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

/* ftdata.c: the fighter tables (KIND_TABLE) */
int ftData_KindTablesCheck(void (*bad)(const char* table));
/* ftkirby.c: Kirby's */
int ftKb_KindTablesCheck(void (*bad)(const char* table));

static void bad_table(const char* table)
{
    printf("registry check: %s isn't the game's own table at its own length\n", table);
}

int host_registry_check(void)
{
    int failed = 0;
    failed += ftData_KindTablesCheck(bad_table);
    failed += ftKb_KindTablesCheck(bad_table);
    if (failed == 0) {
        printf("registry check: the game's own tables, counts and codes\n");
    }
    return failed == 0 ? 0 : 1;
}
