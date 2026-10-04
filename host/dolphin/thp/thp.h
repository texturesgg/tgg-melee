/* The decomp's THP header.
 *
 * aurora has a dolphin/thp.h of its own with different structures, and no
 * dolphin/thp/ directory, so this forwards to the decomp's own header
 * (game/libs/dolphin/include) instead of putting that whole SDK header
 * directory on the include path, where dolphin/types.h and friends would
 * shadow aurora's.
 */
#include "../../../game/libs/dolphin/include/dolphin/thp/thp.h"
