/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * ucf-compare's game: one fighter and one controller port's reads, set by the
 * driver each frame, which the C UCF calls directly and the script UCF through
 * its bindings.
 */
#ifndef UCF_COMPARE_WORLD_H
#define UCF_COMPARE_WORLD_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct world {
    int controller, cpu, follower, on_platform;
    const char* behaves_as;
    int action;
    float action_frame, facing;
    float stick_x, stick_y, cstick_y, stick_prev_x, stick_prev_y;
    int stick_x_age, stick_y_age, stick_x_age_kept, stick_y_age_kept;
    int pad_x, pad_y, pad_cx, pad_cy; /* raw, -128 to 127 */
    float dash_threshold, spot_dodge_threshold, sdi_threshold, tumble_threshold;
    int roll_frames;
} world;

extern world g_world;

/* The curated calls UCF makes, answered from g_world (ucf_c.c) */
int tgg_fighter_controller(int32_t f);
int tgg_fighter_cpu(int32_t f);
int tgg_fighter_follower(int32_t f);
int tgg_fighter_on_platform(int32_t f);
const char* tgg_fighter_behaves_as(int32_t f);
int tgg_fighter_action(int32_t f);
float tgg_fighter_action_frame(int32_t f);
float tgg_fighter_facing(int32_t f);
float tgg_fighter_stick_x(int32_t f);
float tgg_fighter_stick_y(int32_t f);
float tgg_fighter_cstick_y(int32_t f);
float tgg_fighter_stick_prev_x(int32_t f);
float tgg_fighter_stick_prev_y(int32_t f);
int tgg_fighter_stick_x_age(int32_t f);
int tgg_fighter_stick_y_age(int32_t f);
int tgg_fighter_stick_x_age_kept(int32_t f);
int tgg_fighter_stick_y_age_kept(int32_t f);
int tgg_pad_stick_x(int port);
int tgg_pad_stick_y(int port);
int tgg_pad_cstick_x(int port);
int tgg_pad_cstick_y(int port);
float tgg_pad_dash_threshold(void);
float tgg_pad_spot_dodge_threshold(void);
float tgg_pad_sdi_threshold(void);
float tgg_pad_tumble_threshold(void);
int tgg_pad_roll_frames(void);

/* The C UCF's handlers (ucf_c.c) */
void ucf_c_input(int32_t fighter, void* input);
void ucf_c_turn(int32_t fighter, void* turn);
void ucf_c_check(int32_t fighter, void* check);

/* The C UCF for Slippi 3.16 and earlier's handlers (ucf_legacy_c.c) */
void ucf_legacy_c_tick(void);
void ucf_legacy_c_turn(int32_t fighter, void* turn);
void ucf_legacy_c_check(int32_t fighter, void* check);

#ifdef __cplusplus
}
#endif

#endif
