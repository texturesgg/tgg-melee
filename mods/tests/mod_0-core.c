/* A mod whose id sorts first: it replaces answer(), keeps state and has an
 * init, and loads before every other mod. */
#include "host.h"
#include "tgg/game/hooks.h"
#include "tgg/mod.h"

static long calls;
TGG_STATE(calls);

static int answer_plus_ten(int x)
{
    calls++;
    return TGG_ORIGINAL(answer)(x) + 10;
}
TGG_REPLACE(answer, answer_plus_ten);

static void init(void)
{
    trace("core.init");
    tgg_log("online");
}
TGG_INIT(init);

