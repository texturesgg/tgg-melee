/* Reaches the game only through its import object: a game function in a static
 * initializer, and a game variable read, written and addressed. */
#include "host.h"
#include "tgg/game/hooks.h"
#include "tgg/mod.h"

static int (*const table[])(int) = {answer};

static void init(void)
{
    g_counter += table[0](1);
    int* p = &g_counter;
    *p += 10;
}
TGG_INIT(init);
