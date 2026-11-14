/* Its assets/script-api.json names a function its library doesn't export:
 * refused whole. */
#include "tgg/mod.h"

static int here(void)
{
    return 1;
}
TGG_EXPORT(here, here);
