/* A second before hook on add_many, from a mod that loads later. */
#include "host.h"
#include "tgg/game/hooks.h"
#include "tgg/mod.h"

static void before(long a, long b, long c, long d, long e, long f, long g, long h, long i, long j)
{
    trace("d.before:%ld", WEIGHTED(a, b, c, d, e, f, g, h, i, j));
}
TGG_BEFORE(add_many, before);
