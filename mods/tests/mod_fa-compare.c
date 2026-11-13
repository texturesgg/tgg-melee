/* Compares a game function with a pointer the game stored: one site, the
 * mistake the warning is for. */
#include "host.h"
#include "tgg/game/hooks.h"
#include "tgg/mod.h"

static void init(void)
{
    if (g_stored == plain) {
        g_counter += 1;
    }
}
TGG_INIT(init);
