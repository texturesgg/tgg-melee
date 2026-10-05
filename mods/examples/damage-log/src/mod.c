/* Damage log: logs each match, and every hit's damage.
 *
 * Shows events: three TGG_ON subscriptions, and a hit count kept in
 * TGG_STATE so it rolls back with the game. tgg_log drops lines while frames
 * are re-run, so the mod needs no rollback checks of its own.
 *
 * Cosmetic: it only reads what the events give it.
 */
#include "tgg/events.h"

#include <melee/ft/inlines.h>
#include <melee/ft/types.h>

/* Read across frames by fighter_damaged, which runs in the simulation, so
 * it's declared as state. */
static int g_hits;
TGG_STATE(g_hits);

static void on_match_start(const StartMeleeData* data)
{
    (void) data;
    g_hits = 0;
    tgg_log("match start");
}
TGG_ON(match_start, on_match_start);

/* After damage was added to a fighter's percent. */
static void on_damaged(Fighter_GObj* gobj, const tgg_damage* dmg)
{
    const Fighter* fp = GET_FIGHTER(gobj);
    g_hits++;
    tgg_log("P%d took %.1f%%, now at %.1f%% (hit %d)", fp->player_idx + 1, (double) dmg->amount,
        (double) fp->dmg.x1830_percent, g_hits);
}
TGG_ON(fighter_damaged, on_damaged);

static void on_match_end(void)
{
    tgg_log("match end after %d hits", g_hits);
}
TGG_ON(match_end, on_match_end);
