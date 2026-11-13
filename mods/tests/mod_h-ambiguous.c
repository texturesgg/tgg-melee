/* Names a static that two files have without saying which, so none of it
 * may load. */
#include "host.h"
#include "tgg/game/hooks.h"
#include "tgg/mod.h"

static int* level;
TGG_GAME_SYMBOL(level, "level");

static void before(long a, long b, long c, long d, long e, long f, long g, long h, long i, long j)
{
    trace("h.before");
}
TGG_BEFORE(add_many, before);
