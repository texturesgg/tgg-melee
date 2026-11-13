/* A game function's address in a mod is the mod's own jump, so == against a
 * pointer the game stored fails, and TGG_GAME_FN(f) makes it match. A callback
 * passed to the game and a game function in a static initializer work either
 * way. */
#include "host.h"
#include "tgg/game/hooks.h"
#include "tgg/mod.h"

static int (*const static_fn)(int) = plain;

static int triple_cb(int x)
{
    return 3 * x;
}

static void init(void)
{
    trace("x:eq=%d,game=%d,cb=%d,sf=%d", g_stored == plain,
        TGG_GAME_FN(plain) == (void*) g_stored, apply(triple_cb, 5), static_fn(1));
}
TGG_INIT(init);
