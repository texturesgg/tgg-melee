/* L-cancel trainer: after every aerial landing, logs whether the L-cancel
 * input registered in time. Watch the log while you SHFFL.
 *
 * Shows an after hook: it runs after the game's own ftCo_LandingAir_IASA,
 * with the same arguments, and reads what the game left behind.
 *
 * Cosmetic: it only reads fighter state.
 */
#include "tgg/mod.h"

#include <melee/ft/fighter.h>
#include <melee/ft/kinds/ftCommon/ftCo_LandingAir.h>
#include <melee/ft/types.h>
#include <sysdolphin/baselib/controller.h>

/* The aerial landing state's interrupt check, which the game runs every
 * frame of the landing. */
static void after_landing_air(Fighter_GObj* gobj)
{
    const Fighter* fp = GET_FIGHTER(gobj);
    /* The state's animation runs before this check, so the first call
     * already sees frame ~1, and speed multipliers make it fractional:
     * log on the landing's first frames only. */
    if (fp->cur_anim_frame >= 2.5f) {
        return;
    }
    /* L, R or Z freshly pressed, or a trigger held past the analog
     * threshold (the port turns analog triggers into HSD_PAD_LR). */
    const unsigned pressed = fp->input.pressed_buttons;
    const unsigned held = fp->input.held_buttons[0];
    const int cancel = (pressed & (HSD_PAD_L | HSD_PAD_R | HSD_PAD_Z)) != 0 ||
                       (held & HSD_PAD_LR) != 0;
    tgg_log("P%d aerial landing, frame %.2f: %s", fp->player_idx + 1,
        (double) fp->cur_anim_frame, cancel ? "L-cancel" : "missed");
}
TGG_AFTER(ftCo_LandingAir_IASA, after_landing_air);

/* Runs once, before the game starts. */
static void init(void)
{
    tgg_log("online");
}
TGG_INIT(init);
