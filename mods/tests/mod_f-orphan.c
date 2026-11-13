/* Depends on test.e-core and imports something it doesn't export, so none
 * of it may load. */
#include "host.h"
#include "tgg/game/hooks.h"
#include "tgg/mod.h"

static long (*missing)(long);
TGG_IMPORT(missing, "test.e-core", missing@1);

static void before(long a, long b, long c, long d, long e, long f, long g, long h, long i, long j)
{
    trace("f.before");
}
TGG_BEFORE(add_many, before);
