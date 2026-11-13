/* Hooks a static function the compiler inlined at every call site, so it
 * has no body -> refused whole. */
#include "host.h"
#include "tgg/game/hooks.h"
#include "tgg/mod.h"

static void before(int x)
{
    trace("v.before");
}
TGG_BEFORE_NAMED("game.c:twice", before);
