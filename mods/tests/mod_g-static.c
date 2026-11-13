/* Hooks a static function and writes static data, both by "file.c:name". */
#include "host.h"
#include "tgg/game/hooks.h"
#include "tgg/mod.h"

static void after_scaled(int x)
{
    trace("g.after:%d", x);
}
TGG_AFTER_NAMED("game.c:scaled", after_scaled);

static int* level;
TGG_GAME_SYMBOL(level, "game.c:level");

static void init(void)
{
    *level = 3;
}
TGG_INIT(init);
