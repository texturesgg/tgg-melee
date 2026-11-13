/* Replaces the same function: a replacement has the real signature, so it
 * loads. */
#include "host.h"
#include "tgg/game/hooks.h"
#include "tgg/mod.h"

static big make_big_zero(long x)
{
    big b = {{0}};
    return b;
}
TGG_REPLACE(make_big, make_big_zero);

/* Calling it is fine: its symbols.txt line carries a flag, and the build's
 * check still finds it. */
static volatile long g_first;

static void init(void)
{
    g_first = make_big(1).v[0];
}
TGG_INIT(init);
