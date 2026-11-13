/* Built against the stable tier alone: no game header and nothing of
 * tgg/game/, so its library carries no game layout and loads on any. It
 * reaches the runtime through imports.h and takes a fighter by handle. */
#include "tgg/events.h"
#include "tgg/mod.h"

static int frames;
TGG_STATE(frames);

static void on_frame(void)
{
    frames++;
}
TGG_ON(frame, on_frame);

static void on_spawn(tgg_fighter fighter)
{
    tgg_log("fighter %d spawned", (int) fighter);
}
TGG_ON(fighter_spawn, on_spawn);
