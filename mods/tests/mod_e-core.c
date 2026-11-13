/* Provides core_api.h's API. */
#include "core_api.h"
#include "host.h"
#include "tgg/game/hooks.h"

long triple(long x)
{
    return 3 * x;
}

static void init(void)
{
    trace("e.init");
}
TGG_INIT(init);
