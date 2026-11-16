/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Written by mods/api/gen.py from mods/api/curated.json: edit the table. */
#ifndef TGG_GEN_READS_H
#define TGG_GEN_READS_H

/* Every read that takes a fighter alone, as X(name, type): the golden
 * dump calls each for every fighter on every frame. */
#define TGG_FIGHTER_READS(X) \
    X(tgg_fighter_character, string) \
    X(tgg_fighter_action, int) \
    X(tgg_fighter_action_frame, float) \
    X(tgg_fighter_x, float) \
    X(tgg_fighter_y, float) \
    X(tgg_fighter_facing, float) \
    X(tgg_fighter_grounded, bool) \
    X(tgg_fighter_speed_x, float) \
    X(tgg_fighter_speed_y, float) \
    X(tgg_fighter_knockback_x, float) \
    X(tgg_fighter_knockback_y, float) \
    X(tgg_fighter_ground_speed, float) \
    X(tgg_fighter_percent, float) \
    X(tgg_fighter_stocks, int) \
    X(tgg_fighter_shield, float) \
    X(tgg_fighter_hitlag, float) \
    X(tgg_fighter_jumps_used, int) \
    X(tgg_fighter_jumps_max, int) \
    X(tgg_fighter_cancel_press_age, int) \
    X(tgg_fighter_intangible, int) \
    X(tgg_fighter_cpu, bool) \
    X(tgg_fighter_out_of_play, bool) \
    X(tgg_fighter_behaves_as, string) \
    X(tgg_fighter_controller, int) \
    X(tgg_fighter_stick_x, float) \
    X(tgg_fighter_stick_y, float) \
    X(tgg_fighter_stick_prev_x, float) \
    X(tgg_fighter_stick_prev_y, float) \
    X(tgg_fighter_cstick_x, float) \
    X(tgg_fighter_cstick_y, float) \
    X(tgg_fighter_buttons, int) \
    X(tgg_fighter_buttons_pressed, int) \
    X(tgg_fighter_trigger, float) \
    X(tgg_fighter_stick_x_age, int) \
    X(tgg_fighter_stick_y_age, int) \
    X(tgg_fighter_stick_x_age_kept, int) \
    X(tgg_fighter_stick_y_age_kept, int) \
    X(tgg_fighter_on_platform, bool) \


#endif
