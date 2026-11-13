/* Hooks a static function GCC inlined at one call site -> loads, with a
 * warning. The hook sees the call through the pointer, not the inlined one. */
#include "host.h"
#include "tgg/game/hooks.h"
#include "tgg/mod.h"

static void before(int x)
{
    trace("u.before:%d", x);
}
TGG_BEFORE_NAMED("game.c:bump", before);
