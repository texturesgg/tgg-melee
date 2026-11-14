/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * The C UCF (texturesgg/mods ucf/src/mod.c, UCF_C_FILE) built into the test:
 * its records left out, its handlers called directly, and the curated calls
 * it makes answered from g_world.
 */
#include "tgg/action.h"
#include "tgg/events.h"
#include "tgg/fighter.h"
#include "tgg/mod.h"
#include "tgg/pad.h"
#include "world.h"

#undef TGG_ON
#undef TGG_STATE
#define TGG_ON(event, fn) typedef int ucf_unused_##fn
#define TGG_STATE(var) typedef int ucf_unused_state

world g_world;

int tgg_fighter_controller(tgg_fighter f) { (void) f; return g_world.controller; }
int tgg_fighter_cpu(tgg_fighter f) { (void) f; return g_world.cpu; }
int tgg_fighter_follower(tgg_fighter f) { (void) f; return g_world.follower; }
int tgg_fighter_on_platform(tgg_fighter f) { (void) f; return g_world.on_platform; }
const char* tgg_fighter_behaves_as(tgg_fighter f) { (void) f; return g_world.behaves_as; }
int tgg_fighter_action(tgg_fighter f) { (void) f; return g_world.action; }
float tgg_fighter_action_frame(tgg_fighter f) { (void) f; return g_world.action_frame; }
float tgg_fighter_facing(tgg_fighter f) { (void) f; return g_world.facing; }
float tgg_fighter_stick_x(tgg_fighter f) { (void) f; return g_world.stick_x; }
float tgg_fighter_stick_y(tgg_fighter f) { (void) f; return g_world.stick_y; }
float tgg_fighter_cstick_y(tgg_fighter f) { (void) f; return g_world.cstick_y; }
float tgg_fighter_stick_prev_x(tgg_fighter f) { (void) f; return g_world.stick_prev_x; }
float tgg_fighter_stick_prev_y(tgg_fighter f) { (void) f; return g_world.stick_prev_y; }
int tgg_fighter_stick_x_age(tgg_fighter f) { (void) f; return g_world.stick_x_age; }
int tgg_fighter_stick_y_age(tgg_fighter f) { (void) f; return g_world.stick_y_age; }
int tgg_fighter_stick_x_age_kept(tgg_fighter f) { (void) f; return g_world.stick_x_age_kept; }
int tgg_fighter_stick_y_age_kept(tgg_fighter f) { (void) f; return g_world.stick_y_age_kept; }
int tgg_pad_stick_x(int port) { (void) port; return g_world.pad_x; }
int tgg_pad_stick_y(int port) { (void) port; return g_world.pad_y; }
int tgg_pad_cstick_x(int port) { (void) port; return g_world.pad_cx; }
int tgg_pad_cstick_y(int port) { (void) port; return g_world.pad_cy; }
float tgg_pad_dash_threshold(void) { return g_world.dash_threshold; }
float tgg_pad_spot_dodge_threshold(void) { return g_world.spot_dodge_threshold; }
float tgg_pad_sdi_threshold(void) { return g_world.sdi_threshold; }
float tgg_pad_tumble_threshold(void) { return g_world.tumble_threshold; }
int tgg_pad_roll_frames(void) { return g_world.roll_frames; }

#include UCF_C_FILE

void ucf_c_input(int32_t fighter, void* input) { on_input(fighter, (tgg_input*) input); }
void ucf_c_turn(int32_t fighter, void* turn) { on_turn(fighter, (tgg_turn*) turn); }
void ucf_c_check(int32_t fighter, void* check) { on_check(fighter, (tgg_check*) check); }
