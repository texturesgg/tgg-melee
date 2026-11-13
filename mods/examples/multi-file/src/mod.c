/* Multi-file: sums each player's damage taken over a match and logs it at the end.
 *
 * Shows a mod split across files: every .c file under src/ is built in. This file holds the
 * events, tally.c the state and the report.
 *
 * It only reads what the events give it.
 */
#include "tally.h"

#include "tgg/events.h"

#include <melee/pl/player.h>

static void on_match_start(const tgg_match* match)
{
    (void) match;
    tally_reset();
}
TGG_ON(match_start, on_match_start);

/* After damage was added to a fighter's percent. */
static void on_damaged(tgg_fighter fighter, const tgg_damage* dmg)
{
    const int port = tgg_fighter_port(fighter);
    tally_add(port, dmg->amount);
    tgg_log("P%d now at %.1f%%", port + 1, (double) Player_GetDamage(port));
}
TGG_ON(fighter_damaged, on_damaged);

static void on_match_end(void)
{
    tally_log();
}
TGG_ON(match_end, on_match_end);
