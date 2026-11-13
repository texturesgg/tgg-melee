/* Calls a game function and passes a mod's own function to the game: no game
 * function's address is taken. */
#include "host.h"
#include "tgg/game/hooks.h"
#include "tgg/mod.h"

static int triple_cb(int x)
{
    return 3 * x;
}

static void init(void)
{
    g_counter += answer(1) + apply(triple_cb, 2);
}
TGG_INIT(init);
