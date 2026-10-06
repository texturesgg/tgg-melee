/* A starting point for a mod. Give it your own id in manifest.json, then
 * swap what's below for your own code. The docs are in your SDK: run
 * `tgg sdk path` and open docs/writing-mods.md there.
 *
 * It only logs.
 */
#include "tgg/events.h"

#include <melee/ft/inlines.h>
#include <melee/ft/types.h>

/* Runs once, before the game starts. */
static void init(void)
{
    tgg_log("hello");
}
TGG_INIT(init);

/* Runs when a fighter appears: at the start of a match, and after each KO. */
static void on_spawn(Fighter_GObj* gobj)
{
    const Fighter* fp = GET_FIGHTER(gobj);
    tgg_log("P%d spawned", fp->player_idx + 1);
}
TGG_ON(fighter_spawn, on_spawn);
