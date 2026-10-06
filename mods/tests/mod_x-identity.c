/* A game function's address in a mod is the mod's own jump, so == against a
 * pointer the game stored fails and TGG_SAME_FN says yes. A callback passed to
 * the game and a game function in a static initializer work either way. */
#include "host.h"
#include "tgg/mod.h"

static int (*const static_fn)(int) = plain;

static int triple_cb(int x)
{
    return 3 * x;
}

static void init(void)
{
    trace("x:eq=%d,same=%d,is=%d,real=%d,cb=%d,sf=%d", g_stored == plain,
        TGG_SAME_FN(g_stored, plain), TGG_IS_GAME_FN(g_stored, plain),
        TGG_GAME_FN(plain) == (void*) g_stored,
        apply(triple_cb, 5), static_fn(1));
}
TGG_INIT(init);
