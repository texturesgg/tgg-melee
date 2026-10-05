/* Landing lag x2: a plain landing can't be acted out of until twice the
 * fighter's normal landing lag has passed.
 *
 * Shows a replacement that keeps the game's own logic: it returns early
 * while the landing should still lock the fighter, and otherwise calls the
 * game's function through TGG_ORIGINAL.
 *
 * Gameplay: it changes how matches play, so it's part of the mod-set id.
 */
#include "tgg/mod.h"

#include <melee/ft/fighter.h>
#include <melee/ft/kinds/ftCommon/ftCo_Landing.h>
#include <melee/ft/types.h>

/* The plain landing state's interrupt check, run every frame of the
 * landing. Returning without calling the original means "nothing can
 * interrupt the landing this frame". */
static void landing_iasa(Fighter_GObj* gobj)
{
    const Fighter* fp = GET_FIGHTER(gobj);
    if (fp->cur_anim_frame < 2.0f * fp->co_attrs.normal_landing_lag) {
        return;
    }
    TGG_ORIGINAL(ftCo_Landing_IASA)(gobj);
}
TGG_REPLACE(ftCo_Landing_IASA, landing_iasa);
