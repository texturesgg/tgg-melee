/* A built-in module of the test game (tgg/builtin.h): it replaces answer(),
 * keeps state and has an init, like a mod, and loads before any mod. */
#define TGG_BUILTIN_MODULE core
#include "host.h"
#include "tgg/builtin.h"

static long calls;
TGG_STATE(calls);

static int answer_plus_ten(int x)
{
    calls++;
    return TGG_ORIGINAL(answer)(x) + 10;
}
TGG_REPLACE(answer, answer_plus_ten);

static void init(void)
{
    trace("core.init");
    tgg_log("online");
}
TGG_INIT(init);

TGG_BUILTIN("test.builtin", "2.0.0", TGG_GAMEPLAY, NULL);
