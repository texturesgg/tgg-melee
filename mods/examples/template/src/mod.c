/* A starting point for a mod. Give it your own id in manifest.json, then
 * swap what's below for your own code. The docs are in your SDK: run
 * `tgg sdk path` and open docs/writing-mods.md there.
 *
 * It only logs. It uses the stable API alone (tgg/), so it's built once and
 * keeps loading as the game is updated. Hooks on the game's own code are in
 * tgg/game/ (docs/tiers.md).
 */
#include "tgg/events.h"

/* Runs once, before the game starts. */
static void init(void)
{
    tgg_log("hello");
}
TGG_INIT(init);

/* Runs when a fighter appears: at the start of a match, and after each KO. */
static void on_spawn(tgg_fighter fighter)
{
    tgg_log("P%d spawned", tgg_fighter_port(fighter) + 1);
}
TGG_ON(fighter_spawn, on_spawn);
