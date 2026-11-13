/* Subscribes to fighter_damage, which it doubles, and to frame. */
#include "host.h"
#include "tgg/game/hooks.h"
#include "tgg/events.h"

static void on_damage(tgg_fighter fighter, tgg_damage* dmg)
{
    (void) fighter;
    trace("k.damage:%g", (double) dmg->amount);
    dmg->amount *= 2.0f;
}
TGG_ON(fighter_damage, on_damage);

static void on_frame(void)
{
    trace("k.frame");
}
TGG_ON(frame, on_frame);
