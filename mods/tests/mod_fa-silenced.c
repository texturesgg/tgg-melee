/* Says what it means with TGG_GAME_FN: no game function is used as a local
 * value, so nothing warns. */
#include "host.h"
#include "tgg/game/hooks.h"
#include "tgg/mod.h"

static void init(void)
{
    if (g_stored == TGG_GAME_FN(plain)) {
        g_counter += 1;
    }
    int (*volatile fn)(int) = (int (*)(int)) TGG_GAME_FN(answer);
    g_counter += fn(1);
}
TGG_INIT(init);
