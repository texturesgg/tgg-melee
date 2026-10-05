/* A built-in module its environment variable turns off: it must not load. */
#define TGG_BUILTIN_MODULE off
#include "host.h"
#include "tgg/builtin.h"

static void init(void)
{
    trace("off.init");
}
TGG_INIT(init);

TGG_BUILTIN("test.off", "1.0.0", TGG_GAMEPLAY, "TGG_TEST_OFF");
