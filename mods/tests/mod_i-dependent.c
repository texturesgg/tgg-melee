/* Depends on test.b-conflict, which is refused, so it is refused too. */
#include "host.h"
#include "tgg/game/hooks.h"
#include "tgg/mod.h"

static void init(void)
{
    trace("i.init");
}
TGG_INIT(init);
