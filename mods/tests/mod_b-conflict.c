/* Replaces mix too, so none of its hooks or state may load. */
#include "host.h"
#include "tgg/game/hooks.h"
#include "tgg/mod.h"

static int state;
TGG_STATE(state);

static void before(long a, long b, long c, long d, long e, long f, long g, long h, long i, long j)
{
    trace("b.before");
}
TGG_BEFORE(add_many, before);

static double mix_zero(float a, double b, int c, float d)
{
    return 0;
}
TGG_REPLACE(mix, mix_zero);
