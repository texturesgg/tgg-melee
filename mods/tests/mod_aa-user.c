/* Uses test.e-core's API and depends on it. Its name sorts first, so it
 * has to wait. */
#include "core_api.h"
#include "host.h"
#include "tgg/game/hooks.h"

static void init(void)
{
    trace("aa.init:%ld", triple(14));
}
TGG_INIT(init);
