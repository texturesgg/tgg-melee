/* The tally's state and report. It calls game functions that mod.c doesn't, so each
 * file reaches the game on its own. */
#include "tally.h"

#include "tgg/mod.h"

#include <melee/pl/player.h>

#define SLOTS 6

/* Written by fighter_damaged, which runs in the simulation, so it's declared as state. */
static float g_taken[SLOTS];
TGG_STATE(g_taken);

void tally_reset(void)
{
    for (int i = 0; i < SLOTS; i++) {
        g_taken[i] = 0.0f;
    }
}

void tally_add(int slot, float amount)
{
    if (slot >= 0 && slot < SLOTS) {
        g_taken[slot] += amount;
    }
}

void tally_log(void)
{
    for (int i = 0; i < SLOTS; i++) {
        if (g_taken[i] > 0.0f) {
            tgg_log("P%d (character %d, %d stocks left) took %.1f%% in total", i + 1,
                (int) Player_GetPlayerCharacter(i), (int) Player_GetStocks(i),
                (double) g_taken[i]);
        }
    }
}
