/* Takes a game function's address in code: one site. */
#include "host.h"
#include "tgg/game/hooks.h"
#include "tgg/mod.h"

static void init(void)
{
    int (*volatile fn)(int) = answer;
    g_counter += fn(1);
}
TGG_INIT(init);
