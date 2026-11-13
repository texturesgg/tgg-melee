/* Subscribes to an event the game doesn't have, so none of it may load. */
#include "host.h"
#include "tgg/game/hooks.h"
#include "tgg/mod.h"

static void on_nothing(void)
{
    trace("l.nothing");
}
TGG_RECORD_(TGG_KIND_EVENT, "no_such_event", on_nothing);
