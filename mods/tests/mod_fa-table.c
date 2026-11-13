/* Takes game functions' addresses in a static table: two sites. */
#include "host.h"
#include "tgg/game/hooks.h"
#include "tgg/mod.h"

static int (*volatile table[])(int) = {answer, plain};

static void init(void)
{
    g_counter += table[0](1) + table[1](1);
}
TGG_INIT(init);
