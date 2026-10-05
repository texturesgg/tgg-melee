/* L-cancel trainer: after every aerial landing's first frames, logs whether
 * the L-cancel input registered (L, R or Z freshly pressed, or a trigger
 * held; the port synthesizes HSD_PAD_LR from analog triggers). Watch the log
 * while you SHFFL.
 *
 * Cosmetic: it only reads fighter state.
 */
#include "tgg/mod.h"

#include <melee/ft/fighter.h>
#include <melee/ft/kinds/ftCommon/ftCo_LandingAir.h>
#include <melee/ft/types.h>
#include <sysdolphin/baselib/controller.h>

static void after_landing_air(Fighter_GObj* gobj)
{
    Fighter* fp = GET_FIGHTER(gobj);
    /* The state's animation update runs before this callback, so the first
     * call already sees frame ~1, and speed multipliers make it fractional. */
    if (fp->cur_anim_frame < 2.5f) {
        const unsigned pressed = fp->input.pressed_buttons;
        const unsigned held = fp->input.held_buttons[0];
        const int cancel = (pressed & (HSD_PAD_L | HSD_PAD_R | HSD_PAD_Z)) != 0 ||
                           (held & HSD_PAD_LR) != 0;
        tgg_log("p%d aerial landing, frame %.2f: %s",
            (int) fp->player_idx, fp->cur_anim_frame, cancel ? "L-CANCEL" : "missed");
    }
}
TGG_AFTER(ftCo_LandingAir_IASA, after_landing_air);

static void init(void)
{
    tgg_log("online");
}
TGG_INIT(init);
