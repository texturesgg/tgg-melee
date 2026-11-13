/* Hooks add_many before and after, and replaces mix. Counts add_many calls
 * in declared state. */
#include "host.h"
#include "tgg/game/hooks.h"
#include "tgg/mod.h"

static long calls;
TGG_STATE(calls);

static void before(long a, long b, long c, long d, long e, long f, long g, long h, long i, long j)
{
    calls++;
    trace("a.before:%ld", WEIGHTED(a, b, c, d, e, f, g, h, i, j));
}
TGG_BEFORE(add_many, before);

static void after(long a, long b, long c, long d, long e, long f, long g, long h, long i, long j)
{
    trace("a.after:%ld", WEIGHTED(a, b, c, d, e, f, g, h, i, j));
}
TGG_AFTER(add_many, after);

static double mix_plus_quarter(float a, double b, int c, float d)
{
    return TGG_ORIGINAL(mix)(a, b, c, d) + 0.25;
}
TGG_REPLACE(mix, mix_plus_quarter);
