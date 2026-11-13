/* Hooks a function that returns a struct through a hidden pointer, with an
 * after hook -> refused whole. */
#include "host.h"
#include "tgg/game/hooks.h"
#include "tgg/mod.h"

static void after(void)
{
    trace("s.after");
}
TGG_AFTER_NAMED("make_big", after);
