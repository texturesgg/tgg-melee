/* Says what it means with TGG_GAME_FN and TGG_IS_GAME_FN: no game function's
 * address is taken, so nothing warns. */
#include "host.h"
#include "tgg/mod.h"

static void init(void)
{
    if (TGG_IS_GAME_FN(g_stored, plain)) {
        g_counter += 1;
    }
    int (*volatile fn)(int) = (int (*)(int)) TGG_GAME_FN(answer);
    g_counter += fn(1);
}
TGG_INIT(init);
