/* Built for another game layout (CMakeLists.txt sets its id), so it may not
 * load. Its records are read from the file, so its constructor never runs
 * either. */
#include "host.h"
#include "tgg/game/hooks.h"
#include "tgg/mod.h"

__attribute__((constructor)) static void loaded(void)
{
    trace("c.loaded");
}

static void before(long a, long b, long c, long d, long e, long f, long g, long h, long i, long j)
{
    trace("c.before");
}
TGG_BEFORE(add_many, before);
