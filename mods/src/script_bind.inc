/* Made by mods/api/gen.py from curated.json: don't edit. */
#include "tgg/gen/handles.h"

int tgg_mode(void);
int tgg_pause_screen(void);
tgg_fighter tgg_fighter_at(int port, int follower);
int tgg_fighter_port(tgg_fighter fighter);
int tgg_fighter_follower(tgg_fighter fighter);
const char* tgg_fighter_character(tgg_fighter fighter);
int tgg_fighter_action(tgg_fighter fighter);
float tgg_fighter_action_frame(tgg_fighter fighter);
float tgg_fighter_x(tgg_fighter fighter);
float tgg_fighter_y(tgg_fighter fighter);
float tgg_fighter_facing(tgg_fighter fighter);
int tgg_fighter_grounded(tgg_fighter fighter);
float tgg_fighter_speed_x(tgg_fighter fighter);
float tgg_fighter_speed_y(tgg_fighter fighter);
float tgg_fighter_knockback_x(tgg_fighter fighter);
float tgg_fighter_knockback_y(tgg_fighter fighter);
float tgg_fighter_ground_speed(tgg_fighter fighter);
float tgg_fighter_percent(tgg_fighter fighter);
int tgg_fighter_stocks(tgg_fighter fighter);
float tgg_fighter_shield(tgg_fighter fighter);
float tgg_fighter_hitlag(tgg_fighter fighter);
int tgg_fighter_jumps_used(tgg_fighter fighter);
int tgg_fighter_jumps_max(tgg_fighter fighter);
int tgg_fighter_cancel_press_age(tgg_fighter fighter);
int tgg_fighter_intangible(tgg_fighter fighter);
int tgg_fighter_cpu(tgg_fighter fighter);
int tgg_fighter_out_of_play(tgg_fighter fighter);
int tgg_player_kind(tgg_player player);
int tgg_player_team(tgg_player player);
int tgg_player_stocks(tgg_player player);
float tgg_player_hud_x(tgg_player player);
float tgg_player_hud_y(tgg_player player);
int tgg_session_players(void);
int tgg_session_me(void);
const char* tgg_session_name(int player);
int tgg_mode_single_player(void);
const char* tgg_stage(void);
float tgg_stage_spawn_x(int index);
float tgg_stage_spawn_y(int index);
float tgg_stage_camera_left(void);
float tgg_stage_camera_right(void);
float tgg_stage_camera_top(void);
float tgg_stage_camera_bottom(void);
int tgg_save_rule(int rule);
void tgg_save_set_rule(int rule, int value);
int tgg_save_rule_default(int rule);
int tgg_save_random_stage(const char* stage);
void tgg_save_set_random_stage(const char* stage, int on);
int tgg_save_random_stages_untouched(void);
int tgg_save_unlock_all(void);
void tgg_fighter_set_x(tgg_fighter fighter, float x);
void tgg_fighter_set_y(tgg_fighter fighter, float y);
void tgg_fighter_set_speed_x(tgg_fighter fighter, float speed);
void tgg_fighter_set_speed_y(tgg_fighter fighter, float speed);
void tgg_fighter_set_percent(tgg_fighter fighter, float percent);
void tgg_fighter_set_facing(tgg_fighter fighter, float facing);
void tgg_fighter_set_stocks(tgg_fighter fighter, int stocks);
int tgg_fighter_enter_action(tgg_fighter fighter, int action);
void tgg_fighter_set_intangible(tgg_fighter fighter, int frames);
float tgg_fighter_attribute(tgg_fighter fighter, int attribute);
void tgg_fighter_set_attribute(tgg_fighter fighter, int attribute, float value);
int tgg_random(int n);
float tgg_random_float(void);
int tgg_item_kind(tgg_item item);
float tgg_item_x(tgg_item item);
float tgg_item_y(tgg_item item);
tgg_fighter tgg_item_owner(tgg_item item);
const char* tgg_fighter_behaves_as(tgg_fighter fighter);
int tgg_fighter_controller(tgg_fighter fighter);
float tgg_fighter_stick_x(tgg_fighter fighter);
float tgg_fighter_stick_y(tgg_fighter fighter);
float tgg_fighter_stick_prev_x(tgg_fighter fighter);
float tgg_fighter_stick_prev_y(tgg_fighter fighter);
float tgg_fighter_cstick_x(tgg_fighter fighter);
float tgg_fighter_cstick_y(tgg_fighter fighter);
int tgg_fighter_buttons(tgg_fighter fighter);
int tgg_fighter_buttons_pressed(tgg_fighter fighter);
float tgg_fighter_trigger(tgg_fighter fighter);
int tgg_fighter_stick_x_age(tgg_fighter fighter);
int tgg_fighter_stick_y_age(tgg_fighter fighter);
int tgg_fighter_stick_x_age_kept(tgg_fighter fighter);
int tgg_fighter_stick_y_age_kept(tgg_fighter fighter);
int tgg_fighter_on_platform(tgg_fighter fighter);
int tgg_pad_stick_x(int port);
int tgg_pad_stick_y(int port);
int tgg_pad_cstick_x(int port);
int tgg_pad_cstick_y(int port);
float tgg_pad_dash_threshold(void);
float tgg_pad_sdi_threshold(void);
float tgg_pad_tumble_threshold(void);
float tgg_pad_spot_dodge_threshold(void);
int tgg_pad_roll_frames(void);
float tgg_text_width(float size, const char* text);
void tgg_sound_play(int id, float volume, float pan);
void tgg_boot_mode(int mode);
void tgg_pause(int paused);
int tgg_paused(void);
void tgg_step(int frames);
void tgg_set_speed(float speed);
float tgg_speed(void);
void tgg_fast_forward(int frames);
int tgg_fast_forwarding(void);
int tgg_key_down(int key);
int tgg_key_pressed(int key);
void tgg_menu_back(void);
const char* tgg_menu_shared(int i);
const char* tgg_menu_label(const char* id);
int tgg_menu_pick(const char* id);
void tgg_screen_close(void);
int tgg_end_match(void);
void tgg_menu_sound(int sound);
int tgg_has_suffix(const char* name, const char* suffix);
int tgg_in_match(void);
int tgg_frame(void);
int tgg_frame_final(void);
int tgg_character_count(void);
const char* tgg_character_id(int ckind);
int tgg_character_kind(const char* id);
const char* tgg_costume_id(int player);
int tgg_stage_count(void);
const char* tgg_stage_id(int stkind);
int tgg_stage_kind(const char* id);
const char* tgg_stage_name(int stkind);

static int bind_tgg_mode(lua_State* L)
{
    lua_pushnumber(L, (double) tgg_mode());
    return 1;
}

static int bind_tgg_pause_screen(lua_State* L)
{
    lua_pushboolean(L, tgg_pause_screen() != 0);
    return 1;
}

static int bind_tgg_fighter_at(lua_State* L)
{
    const int a0 = tgg_script_check_int(L, 1, "port");
    const int a1 = tgg_script_check_bool(L, 2, "follower");
    tgg_script_push_handle(L, 1, tgg_fighter_at(a0, a1));
    return 1;
}

static int bind_tgg_fighter_port(lua_State* L)
{
    const tgg_fighter a0 = tgg_script_check_handle(L, 1, 1);
    lua_pushnumber(L, (double) tgg_fighter_port(a0));
    return 1;
}

static int bind_tgg_fighter_follower(lua_State* L)
{
    const tgg_fighter a0 = tgg_script_check_handle(L, 1, 1);
    lua_pushboolean(L, tgg_fighter_follower(a0) != 0);
    return 1;
}

static int bind_tgg_fighter_character(lua_State* L)
{
    const tgg_fighter a0 = tgg_script_check_handle(L, 1, 1);
    tgg_script_push_string(L, tgg_fighter_character(a0));
    return 1;
}

static int bind_tgg_fighter_action(lua_State* L)
{
    const tgg_fighter a0 = tgg_script_check_handle(L, 1, 1);
    lua_pushnumber(L, (double) tgg_fighter_action(a0));
    return 1;
}

static int bind_tgg_fighter_action_frame(lua_State* L)
{
    const tgg_fighter a0 = tgg_script_check_handle(L, 1, 1);
    lua_pushnumber(L, (double) tgg_fighter_action_frame(a0));
    return 1;
}

static int bind_tgg_fighter_x(lua_State* L)
{
    const tgg_fighter a0 = tgg_script_check_handle(L, 1, 1);
    lua_pushnumber(L, (double) tgg_fighter_x(a0));
    return 1;
}

static int bind_tgg_fighter_y(lua_State* L)
{
    const tgg_fighter a0 = tgg_script_check_handle(L, 1, 1);
    lua_pushnumber(L, (double) tgg_fighter_y(a0));
    return 1;
}

static int bind_tgg_fighter_facing(lua_State* L)
{
    const tgg_fighter a0 = tgg_script_check_handle(L, 1, 1);
    lua_pushnumber(L, (double) tgg_fighter_facing(a0));
    return 1;
}

static int bind_tgg_fighter_grounded(lua_State* L)
{
    const tgg_fighter a0 = tgg_script_check_handle(L, 1, 1);
    lua_pushboolean(L, tgg_fighter_grounded(a0) != 0);
    return 1;
}

static int bind_tgg_fighter_speed_x(lua_State* L)
{
    const tgg_fighter a0 = tgg_script_check_handle(L, 1, 1);
    lua_pushnumber(L, (double) tgg_fighter_speed_x(a0));
    return 1;
}

static int bind_tgg_fighter_speed_y(lua_State* L)
{
    const tgg_fighter a0 = tgg_script_check_handle(L, 1, 1);
    lua_pushnumber(L, (double) tgg_fighter_speed_y(a0));
    return 1;
}

static int bind_tgg_fighter_knockback_x(lua_State* L)
{
    const tgg_fighter a0 = tgg_script_check_handle(L, 1, 1);
    lua_pushnumber(L, (double) tgg_fighter_knockback_x(a0));
    return 1;
}

static int bind_tgg_fighter_knockback_y(lua_State* L)
{
    const tgg_fighter a0 = tgg_script_check_handle(L, 1, 1);
    lua_pushnumber(L, (double) tgg_fighter_knockback_y(a0));
    return 1;
}

static int bind_tgg_fighter_ground_speed(lua_State* L)
{
    const tgg_fighter a0 = tgg_script_check_handle(L, 1, 1);
    lua_pushnumber(L, (double) tgg_fighter_ground_speed(a0));
    return 1;
}

static int bind_tgg_fighter_percent(lua_State* L)
{
    const tgg_fighter a0 = tgg_script_check_handle(L, 1, 1);
    lua_pushnumber(L, (double) tgg_fighter_percent(a0));
    return 1;
}

static int bind_tgg_fighter_stocks(lua_State* L)
{
    const tgg_fighter a0 = tgg_script_check_handle(L, 1, 1);
    lua_pushnumber(L, (double) tgg_fighter_stocks(a0));
    return 1;
}

static int bind_tgg_fighter_shield(lua_State* L)
{
    const tgg_fighter a0 = tgg_script_check_handle(L, 1, 1);
    lua_pushnumber(L, (double) tgg_fighter_shield(a0));
    return 1;
}

static int bind_tgg_fighter_hitlag(lua_State* L)
{
    const tgg_fighter a0 = tgg_script_check_handle(L, 1, 1);
    lua_pushnumber(L, (double) tgg_fighter_hitlag(a0));
    return 1;
}

static int bind_tgg_fighter_jumps_used(lua_State* L)
{
    const tgg_fighter a0 = tgg_script_check_handle(L, 1, 1);
    lua_pushnumber(L, (double) tgg_fighter_jumps_used(a0));
    return 1;
}

static int bind_tgg_fighter_jumps_max(lua_State* L)
{
    const tgg_fighter a0 = tgg_script_check_handle(L, 1, 1);
    lua_pushnumber(L, (double) tgg_fighter_jumps_max(a0));
    return 1;
}

static int bind_tgg_fighter_cancel_press_age(lua_State* L)
{
    const tgg_fighter a0 = tgg_script_check_handle(L, 1, 1);
    lua_pushnumber(L, (double) tgg_fighter_cancel_press_age(a0));
    return 1;
}

static int bind_tgg_fighter_intangible(lua_State* L)
{
    const tgg_fighter a0 = tgg_script_check_handle(L, 1, 1);
    lua_pushnumber(L, (double) tgg_fighter_intangible(a0));
    return 1;
}

static int bind_tgg_fighter_cpu(lua_State* L)
{
    const tgg_fighter a0 = tgg_script_check_handle(L, 1, 1);
    lua_pushboolean(L, tgg_fighter_cpu(a0) != 0);
    return 1;
}

static int bind_tgg_fighter_out_of_play(lua_State* L)
{
    const tgg_fighter a0 = tgg_script_check_handle(L, 1, 1);
    lua_pushboolean(L, tgg_fighter_out_of_play(a0) != 0);
    return 1;
}

static int bind_tgg_player_kind(lua_State* L)
{
    const tgg_player a0 = tgg_script_check_handle(L, 1, 2);
    lua_pushnumber(L, (double) tgg_player_kind(a0));
    return 1;
}

static int bind_tgg_player_team(lua_State* L)
{
    const tgg_player a0 = tgg_script_check_handle(L, 1, 2);
    lua_pushnumber(L, (double) tgg_player_team(a0));
    return 1;
}

static int bind_tgg_player_stocks(lua_State* L)
{
    const tgg_player a0 = tgg_script_check_handle(L, 1, 2);
    lua_pushnumber(L, (double) tgg_player_stocks(a0));
    return 1;
}

static int bind_tgg_player_hud_x(lua_State* L)
{
    const tgg_player a0 = tgg_script_check_handle(L, 1, 2);
    lua_pushnumber(L, (double) tgg_player_hud_x(a0));
    return 1;
}

static int bind_tgg_player_hud_y(lua_State* L)
{
    const tgg_player a0 = tgg_script_check_handle(L, 1, 2);
    lua_pushnumber(L, (double) tgg_player_hud_y(a0));
    return 1;
}

static int bind_tgg_session_players(lua_State* L)
{
    lua_pushnumber(L, (double) tgg_session_players());
    return 1;
}

static int bind_tgg_session_me(lua_State* L)
{
    lua_pushnumber(L, (double) tgg_session_me());
    return 1;
}

static int bind_tgg_session_name(lua_State* L)
{
    const int a0 = tgg_script_check_int(L, 1, "player");
    tgg_script_push_string(L, tgg_session_name(a0));
    return 1;
}

static int bind_tgg_mode_single_player(lua_State* L)
{
    lua_pushboolean(L, tgg_mode_single_player() != 0);
    return 1;
}

static int bind_tgg_stage(lua_State* L)
{
    tgg_script_push_string(L, tgg_stage());
    return 1;
}

static int bind_tgg_stage_spawn_x(lua_State* L)
{
    const int a0 = tgg_script_check_int(L, 1, "index");
    lua_pushnumber(L, (double) tgg_stage_spawn_x(a0));
    return 1;
}

static int bind_tgg_stage_spawn_y(lua_State* L)
{
    const int a0 = tgg_script_check_int(L, 1, "index");
    lua_pushnumber(L, (double) tgg_stage_spawn_y(a0));
    return 1;
}

static int bind_tgg_stage_camera_left(lua_State* L)
{
    lua_pushnumber(L, (double) tgg_stage_camera_left());
    return 1;
}

static int bind_tgg_stage_camera_right(lua_State* L)
{
    lua_pushnumber(L, (double) tgg_stage_camera_right());
    return 1;
}

static int bind_tgg_stage_camera_top(lua_State* L)
{
    lua_pushnumber(L, (double) tgg_stage_camera_top());
    return 1;
}

static int bind_tgg_stage_camera_bottom(lua_State* L)
{
    lua_pushnumber(L, (double) tgg_stage_camera_bottom());
    return 1;
}

static int bind_tgg_save_rule(lua_State* L)
{
    const int a0 = tgg_script_check_int(L, 1, "rule");
    lua_pushnumber(L, (double) tgg_save_rule(a0));
    return 1;
}

static int bind_tgg_save_set_rule(lua_State* L)
{
    const int a0 = tgg_script_check_int(L, 1, "rule");
    const int a1 = tgg_script_check_int(L, 2, "value");
    tgg_save_set_rule(a0, a1);
    return 0;
}

static int bind_tgg_save_rule_default(lua_State* L)
{
    const int a0 = tgg_script_check_int(L, 1, "rule");
    lua_pushnumber(L, (double) tgg_save_rule_default(a0));
    return 1;
}

static int bind_tgg_save_random_stage(lua_State* L)
{
    const char* a0 = tgg_script_check_string(L, 1, "stage");
    lua_pushboolean(L, tgg_save_random_stage(a0) != 0);
    return 1;
}

static int bind_tgg_save_set_random_stage(lua_State* L)
{
    const char* a0 = tgg_script_check_string(L, 1, "stage");
    const int a1 = tgg_script_check_bool(L, 2, "on");
    tgg_save_set_random_stage(a0, a1);
    return 0;
}

static int bind_tgg_save_random_stages_untouched(lua_State* L)
{
    lua_pushboolean(L, tgg_save_random_stages_untouched() != 0);
    return 1;
}

static int bind_tgg_save_unlock_all(lua_State* L)
{
    lua_pushboolean(L, tgg_save_unlock_all() != 0);
    return 1;
}

static int bind_tgg_fighter_set_x(lua_State* L)
{
    const tgg_fighter a0 = tgg_script_check_handle(L, 1, 1);
    const float a1 = tgg_script_check_float(L, 2, "x");
    tgg_fighter_set_x(a0, a1);
    return 0;
}

static int bind_tgg_fighter_set_y(lua_State* L)
{
    const tgg_fighter a0 = tgg_script_check_handle(L, 1, 1);
    const float a1 = tgg_script_check_float(L, 2, "y");
    tgg_fighter_set_y(a0, a1);
    return 0;
}

static int bind_tgg_fighter_set_speed_x(lua_State* L)
{
    const tgg_fighter a0 = tgg_script_check_handle(L, 1, 1);
    const float a1 = tgg_script_check_float(L, 2, "speed");
    tgg_fighter_set_speed_x(a0, a1);
    return 0;
}

static int bind_tgg_fighter_set_speed_y(lua_State* L)
{
    const tgg_fighter a0 = tgg_script_check_handle(L, 1, 1);
    const float a1 = tgg_script_check_float(L, 2, "speed");
    tgg_fighter_set_speed_y(a0, a1);
    return 0;
}

static int bind_tgg_fighter_set_percent(lua_State* L)
{
    const tgg_fighter a0 = tgg_script_check_handle(L, 1, 1);
    const float a1 = tgg_script_check_float(L, 2, "percent");
    tgg_fighter_set_percent(a0, a1);
    return 0;
}

static int bind_tgg_fighter_set_facing(lua_State* L)
{
    const tgg_fighter a0 = tgg_script_check_handle(L, 1, 1);
    const float a1 = tgg_script_check_float(L, 2, "facing");
    tgg_fighter_set_facing(a0, a1);
    return 0;
}

static int bind_tgg_fighter_set_stocks(lua_State* L)
{
    const tgg_fighter a0 = tgg_script_check_handle(L, 1, 1);
    const int a1 = tgg_script_check_int(L, 2, "stocks");
    tgg_fighter_set_stocks(a0, a1);
    return 0;
}

static int bind_tgg_fighter_enter_action(lua_State* L)
{
    const tgg_fighter a0 = tgg_script_check_handle(L, 1, 1);
    const int a1 = tgg_script_check_int(L, 2, "action");
    lua_pushboolean(L, tgg_fighter_enter_action(a0, a1) != 0);
    return 1;
}

static int bind_tgg_fighter_set_intangible(lua_State* L)
{
    const tgg_fighter a0 = tgg_script_check_handle(L, 1, 1);
    const int a1 = tgg_script_check_int(L, 2, "frames");
    tgg_fighter_set_intangible(a0, a1);
    return 0;
}

static int bind_tgg_fighter_attribute(lua_State* L)
{
    const tgg_fighter a0 = tgg_script_check_handle(L, 1, 1);
    const int a1 = tgg_script_check_int(L, 2, "attribute");
    lua_pushnumber(L, (double) tgg_fighter_attribute(a0, a1));
    return 1;
}

static int bind_tgg_fighter_set_attribute(lua_State* L)
{
    const tgg_fighter a0 = tgg_script_check_handle(L, 1, 1);
    const int a1 = tgg_script_check_int(L, 2, "attribute");
    const float a2 = tgg_script_check_float(L, 3, "value");
    tgg_fighter_set_attribute(a0, a1, a2);
    return 0;
}

static int bind_tgg_random(lua_State* L)
{
    const int a0 = tgg_script_check_int(L, 1, "n");
    lua_pushnumber(L, (double) tgg_random(a0));
    return 1;
}

static int bind_tgg_random_float(lua_State* L)
{
    lua_pushnumber(L, (double) tgg_random_float());
    return 1;
}

static int bind_tgg_item_kind(lua_State* L)
{
    const tgg_item a0 = tgg_script_check_handle(L, 1, 3);
    lua_pushnumber(L, (double) tgg_item_kind(a0));
    return 1;
}

static int bind_tgg_item_x(lua_State* L)
{
    const tgg_item a0 = tgg_script_check_handle(L, 1, 3);
    lua_pushnumber(L, (double) tgg_item_x(a0));
    return 1;
}

static int bind_tgg_item_y(lua_State* L)
{
    const tgg_item a0 = tgg_script_check_handle(L, 1, 3);
    lua_pushnumber(L, (double) tgg_item_y(a0));
    return 1;
}

static int bind_tgg_item_owner(lua_State* L)
{
    const tgg_item a0 = tgg_script_check_handle(L, 1, 3);
    tgg_script_push_handle(L, 1, tgg_item_owner(a0));
    return 1;
}

static int bind_tgg_fighter_behaves_as(lua_State* L)
{
    const tgg_fighter a0 = tgg_script_check_handle(L, 1, 1);
    tgg_script_push_string(L, tgg_fighter_behaves_as(a0));
    return 1;
}

static int bind_tgg_fighter_controller(lua_State* L)
{
    const tgg_fighter a0 = tgg_script_check_handle(L, 1, 1);
    lua_pushnumber(L, (double) tgg_fighter_controller(a0));
    return 1;
}

static int bind_tgg_fighter_stick_x(lua_State* L)
{
    const tgg_fighter a0 = tgg_script_check_handle(L, 1, 1);
    lua_pushnumber(L, (double) tgg_fighter_stick_x(a0));
    return 1;
}

static int bind_tgg_fighter_stick_y(lua_State* L)
{
    const tgg_fighter a0 = tgg_script_check_handle(L, 1, 1);
    lua_pushnumber(L, (double) tgg_fighter_stick_y(a0));
    return 1;
}

static int bind_tgg_fighter_stick_prev_x(lua_State* L)
{
    const tgg_fighter a0 = tgg_script_check_handle(L, 1, 1);
    lua_pushnumber(L, (double) tgg_fighter_stick_prev_x(a0));
    return 1;
}

static int bind_tgg_fighter_stick_prev_y(lua_State* L)
{
    const tgg_fighter a0 = tgg_script_check_handle(L, 1, 1);
    lua_pushnumber(L, (double) tgg_fighter_stick_prev_y(a0));
    return 1;
}

static int bind_tgg_fighter_cstick_x(lua_State* L)
{
    const tgg_fighter a0 = tgg_script_check_handle(L, 1, 1);
    lua_pushnumber(L, (double) tgg_fighter_cstick_x(a0));
    return 1;
}

static int bind_tgg_fighter_cstick_y(lua_State* L)
{
    const tgg_fighter a0 = tgg_script_check_handle(L, 1, 1);
    lua_pushnumber(L, (double) tgg_fighter_cstick_y(a0));
    return 1;
}

static int bind_tgg_fighter_buttons(lua_State* L)
{
    const tgg_fighter a0 = tgg_script_check_handle(L, 1, 1);
    lua_pushnumber(L, (double) tgg_fighter_buttons(a0));
    return 1;
}

static int bind_tgg_fighter_buttons_pressed(lua_State* L)
{
    const tgg_fighter a0 = tgg_script_check_handle(L, 1, 1);
    lua_pushnumber(L, (double) tgg_fighter_buttons_pressed(a0));
    return 1;
}

static int bind_tgg_fighter_trigger(lua_State* L)
{
    const tgg_fighter a0 = tgg_script_check_handle(L, 1, 1);
    lua_pushnumber(L, (double) tgg_fighter_trigger(a0));
    return 1;
}

static int bind_tgg_fighter_stick_x_age(lua_State* L)
{
    const tgg_fighter a0 = tgg_script_check_handle(L, 1, 1);
    lua_pushnumber(L, (double) tgg_fighter_stick_x_age(a0));
    return 1;
}

static int bind_tgg_fighter_stick_y_age(lua_State* L)
{
    const tgg_fighter a0 = tgg_script_check_handle(L, 1, 1);
    lua_pushnumber(L, (double) tgg_fighter_stick_y_age(a0));
    return 1;
}

static int bind_tgg_fighter_stick_x_age_kept(lua_State* L)
{
    const tgg_fighter a0 = tgg_script_check_handle(L, 1, 1);
    lua_pushnumber(L, (double) tgg_fighter_stick_x_age_kept(a0));
    return 1;
}

static int bind_tgg_fighter_stick_y_age_kept(lua_State* L)
{
    const tgg_fighter a0 = tgg_script_check_handle(L, 1, 1);
    lua_pushnumber(L, (double) tgg_fighter_stick_y_age_kept(a0));
    return 1;
}

static int bind_tgg_fighter_on_platform(lua_State* L)
{
    const tgg_fighter a0 = tgg_script_check_handle(L, 1, 1);
    lua_pushboolean(L, tgg_fighter_on_platform(a0) != 0);
    return 1;
}

static int bind_tgg_pad_stick_x(lua_State* L)
{
    const int a0 = tgg_script_check_int(L, 1, "port");
    lua_pushnumber(L, (double) tgg_pad_stick_x(a0));
    return 1;
}

static int bind_tgg_pad_stick_y(lua_State* L)
{
    const int a0 = tgg_script_check_int(L, 1, "port");
    lua_pushnumber(L, (double) tgg_pad_stick_y(a0));
    return 1;
}

static int bind_tgg_pad_cstick_x(lua_State* L)
{
    const int a0 = tgg_script_check_int(L, 1, "port");
    lua_pushnumber(L, (double) tgg_pad_cstick_x(a0));
    return 1;
}

static int bind_tgg_pad_cstick_y(lua_State* L)
{
    const int a0 = tgg_script_check_int(L, 1, "port");
    lua_pushnumber(L, (double) tgg_pad_cstick_y(a0));
    return 1;
}

static int bind_tgg_pad_dash_threshold(lua_State* L)
{
    lua_pushnumber(L, (double) tgg_pad_dash_threshold());
    return 1;
}

static int bind_tgg_pad_sdi_threshold(lua_State* L)
{
    lua_pushnumber(L, (double) tgg_pad_sdi_threshold());
    return 1;
}

static int bind_tgg_pad_tumble_threshold(lua_State* L)
{
    lua_pushnumber(L, (double) tgg_pad_tumble_threshold());
    return 1;
}

static int bind_tgg_pad_spot_dodge_threshold(lua_State* L)
{
    lua_pushnumber(L, (double) tgg_pad_spot_dodge_threshold());
    return 1;
}

static int bind_tgg_pad_roll_frames(lua_State* L)
{
    lua_pushnumber(L, (double) tgg_pad_roll_frames());
    return 1;
}

static int bind_tgg_text_width(lua_State* L)
{
    const float a0 = tgg_script_check_float(L, 1, "size");
    const char* a1 = tgg_script_check_string(L, 2, "text");
    lua_pushnumber(L, (double) tgg_text_width(a0, a1));
    return 1;
}

static int bind_tgg_sound_play(lua_State* L)
{
    const int a0 = tgg_script_check_int(L, 1, "id");
    const float a1 = tgg_script_check_float(L, 2, "volume");
    const float a2 = tgg_script_check_float(L, 3, "pan");
    tgg_sound_play(a0, a1, a2);
    return 0;
}

static int bind_tgg_boot_mode(lua_State* L)
{
    const int a0 = tgg_script_check_int(L, 1, "mode");
    tgg_boot_mode(a0);
    return 0;
}

static int bind_tgg_pause(lua_State* L)
{
    const int a0 = tgg_script_check_bool(L, 1, "paused");
    tgg_pause(a0);
    return 0;
}

static int bind_tgg_paused(lua_State* L)
{
    lua_pushboolean(L, tgg_paused() != 0);
    return 1;
}

static int bind_tgg_step(lua_State* L)
{
    const int a0 = tgg_script_check_int(L, 1, "frames");
    tgg_step(a0);
    return 0;
}

static int bind_tgg_set_speed(lua_State* L)
{
    const float a0 = tgg_script_check_float(L, 1, "speed");
    tgg_set_speed(a0);
    return 0;
}

static int bind_tgg_speed(lua_State* L)
{
    lua_pushnumber(L, (double) tgg_speed());
    return 1;
}

static int bind_tgg_fast_forward(lua_State* L)
{
    const int a0 = tgg_script_check_int(L, 1, "frames");
    tgg_fast_forward(a0);
    return 0;
}

static int bind_tgg_fast_forwarding(lua_State* L)
{
    lua_pushnumber(L, (double) tgg_fast_forwarding());
    return 1;
}

static int bind_tgg_key_down(lua_State* L)
{
    const int a0 = tgg_script_check_int(L, 1, "key");
    lua_pushboolean(L, tgg_key_down(a0) != 0);
    return 1;
}

static int bind_tgg_key_pressed(lua_State* L)
{
    const int a0 = tgg_script_check_int(L, 1, "key");
    lua_pushboolean(L, tgg_key_pressed(a0) != 0);
    return 1;
}

static int bind_tgg_menu_back(lua_State* L)
{
    tgg_menu_back();
    return 0;
}

static int bind_tgg_menu_shared(lua_State* L)
{
    const int a0 = tgg_script_check_int(L, 1, "i");
    tgg_script_push_string(L, tgg_menu_shared(a0));
    return 1;
}

static int bind_tgg_menu_label(lua_State* L)
{
    const char* a0 = tgg_script_check_string(L, 1, "id");
    tgg_script_push_string(L, tgg_menu_label(a0));
    return 1;
}

static int bind_tgg_menu_pick(lua_State* L)
{
    const char* a0 = tgg_script_check_string(L, 1, "id");
    lua_pushnumber(L, (double) tgg_menu_pick(a0));
    return 1;
}

static int bind_tgg_screen_close(lua_State* L)
{
    tgg_screen_close();
    return 0;
}

static int bind_tgg_end_match(lua_State* L)
{
    lua_pushnumber(L, (double) tgg_end_match());
    return 1;
}

static int bind_tgg_menu_sound(lua_State* L)
{
    const int a0 = tgg_script_check_int(L, 1, "sound");
    tgg_menu_sound(a0);
    return 0;
}

static int bind_tgg_has_suffix(lua_State* L)
{
    const char* a0 = tgg_script_check_string(L, 1, "name");
    const char* a1 = tgg_script_check_string(L, 2, "suffix");
    lua_pushboolean(L, tgg_has_suffix(a0, a1) != 0);
    return 1;
}

static int bind_tgg_in_match(lua_State* L)
{
    lua_pushboolean(L, tgg_in_match() != 0);
    return 1;
}

static int bind_tgg_frame(lua_State* L)
{
    lua_pushnumber(L, (double) tgg_frame());
    return 1;
}

static int bind_tgg_frame_final(lua_State* L)
{
    lua_pushnumber(L, (double) tgg_frame_final());
    return 1;
}

static int bind_tgg_character_count(lua_State* L)
{
    lua_pushnumber(L, (double) tgg_character_count());
    return 1;
}

static int bind_tgg_character_id(lua_State* L)
{
    const int a0 = tgg_script_check_int(L, 1, "ckind");
    tgg_script_push_string(L, tgg_character_id(a0));
    return 1;
}

static int bind_tgg_character_kind(lua_State* L)
{
    const char* a0 = tgg_script_check_string(L, 1, "id");
    lua_pushnumber(L, (double) tgg_character_kind(a0));
    return 1;
}

static int bind_tgg_costume_id(lua_State* L)
{
    const int a0 = tgg_script_check_int(L, 1, "player");
    tgg_script_push_string(L, tgg_costume_id(a0));
    return 1;
}

static int bind_tgg_stage_count(lua_State* L)
{
    lua_pushnumber(L, (double) tgg_stage_count());
    return 1;
}

static int bind_tgg_stage_id(lua_State* L)
{
    const int a0 = tgg_script_check_int(L, 1, "stkind");
    tgg_script_push_string(L, tgg_stage_id(a0));
    return 1;
}

static int bind_tgg_stage_kind(lua_State* L)
{
    const char* a0 = tgg_script_check_string(L, 1, "id");
    lua_pushnumber(L, (double) tgg_stage_kind(a0));
    return 1;
}

static int bind_tgg_stage_name(lua_State* L)
{
    const int a0 = tgg_script_check_int(L, 1, "stkind");
    tgg_script_push_string(L, tgg_stage_name(a0));
    return 1;
}

#define TGG_SCRIPT_BINDINGS(X) \
    X("mode.current", bind_tgg_mode) \
    X("mode.pause_screen", bind_tgg_pause_screen) \
    X("fighter.at", bind_tgg_fighter_at) \
    X("fighter.port", bind_tgg_fighter_port) \
    X("fighter.follower", bind_tgg_fighter_follower) \
    X("fighter.character", bind_tgg_fighter_character) \
    X("fighter.action", bind_tgg_fighter_action) \
    X("fighter.action_frame", bind_tgg_fighter_action_frame) \
    X("fighter.x", bind_tgg_fighter_x) \
    X("fighter.y", bind_tgg_fighter_y) \
    X("fighter.facing", bind_tgg_fighter_facing) \
    X("fighter.grounded", bind_tgg_fighter_grounded) \
    X("fighter.speed_x", bind_tgg_fighter_speed_x) \
    X("fighter.speed_y", bind_tgg_fighter_speed_y) \
    X("fighter.knockback_x", bind_tgg_fighter_knockback_x) \
    X("fighter.knockback_y", bind_tgg_fighter_knockback_y) \
    X("fighter.ground_speed", bind_tgg_fighter_ground_speed) \
    X("fighter.percent", bind_tgg_fighter_percent) \
    X("fighter.stocks", bind_tgg_fighter_stocks) \
    X("fighter.shield", bind_tgg_fighter_shield) \
    X("fighter.hitlag", bind_tgg_fighter_hitlag) \
    X("fighter.jumps_used", bind_tgg_fighter_jumps_used) \
    X("fighter.jumps_max", bind_tgg_fighter_jumps_max) \
    X("fighter.cancel_press_age", bind_tgg_fighter_cancel_press_age) \
    X("fighter.intangible", bind_tgg_fighter_intangible) \
    X("fighter.cpu", bind_tgg_fighter_cpu) \
    X("fighter.out_of_play", bind_tgg_fighter_out_of_play) \
    X("player.kind", bind_tgg_player_kind) \
    X("player.team", bind_tgg_player_team) \
    X("player.stocks", bind_tgg_player_stocks) \
    X("player.hud_x", bind_tgg_player_hud_x) \
    X("player.hud_y", bind_tgg_player_hud_y) \
    X("session.players", bind_tgg_session_players) \
    X("session.me", bind_tgg_session_me) \
    X("session.name", bind_tgg_session_name) \
    X("mode.single_player", bind_tgg_mode_single_player) \
    X("stage.current", bind_tgg_stage) \
    X("stage.spawn_x", bind_tgg_stage_spawn_x) \
    X("stage.spawn_y", bind_tgg_stage_spawn_y) \
    X("stage.camera_left", bind_tgg_stage_camera_left) \
    X("stage.camera_right", bind_tgg_stage_camera_right) \
    X("stage.camera_top", bind_tgg_stage_camera_top) \
    X("stage.camera_bottom", bind_tgg_stage_camera_bottom) \
    X("save.rule", bind_tgg_save_rule) \
    X("save.set_rule", bind_tgg_save_set_rule) \
    X("save.rule_default", bind_tgg_save_rule_default) \
    X("save.random_stage", bind_tgg_save_random_stage) \
    X("save.set_random_stage", bind_tgg_save_set_random_stage) \
    X("save.random_stages_untouched", bind_tgg_save_random_stages_untouched) \
    X("save.unlock_all", bind_tgg_save_unlock_all) \
    X("fighter:set_x", bind_tgg_fighter_set_x) \
    X("fighter:set_y", bind_tgg_fighter_set_y) \
    X("fighter:set_speed_x", bind_tgg_fighter_set_speed_x) \
    X("fighter:set_speed_y", bind_tgg_fighter_set_speed_y) \
    X("fighter:set_percent", bind_tgg_fighter_set_percent) \
    X("fighter:set_facing", bind_tgg_fighter_set_facing) \
    X("fighter:set_stocks", bind_tgg_fighter_set_stocks) \
    X("fighter:enter_action", bind_tgg_fighter_enter_action) \
    X("fighter:set_intangible", bind_tgg_fighter_set_intangible) \
    X("fighter:attribute", bind_tgg_fighter_attribute) \
    X("fighter:set_attribute", bind_tgg_fighter_set_attribute) \
    X("random", bind_tgg_random) \
    X("random_float", bind_tgg_random_float) \
    X("item.kind", bind_tgg_item_kind) \
    X("item.x", bind_tgg_item_x) \
    X("item.y", bind_tgg_item_y) \
    X("item.owner", bind_tgg_item_owner) \
    X("fighter.behaves_as", bind_tgg_fighter_behaves_as) \
    X("fighter.controller", bind_tgg_fighter_controller) \
    X("fighter.stick_x", bind_tgg_fighter_stick_x) \
    X("fighter.stick_y", bind_tgg_fighter_stick_y) \
    X("fighter.stick_prev_x", bind_tgg_fighter_stick_prev_x) \
    X("fighter.stick_prev_y", bind_tgg_fighter_stick_prev_y) \
    X("fighter.cstick_x", bind_tgg_fighter_cstick_x) \
    X("fighter.cstick_y", bind_tgg_fighter_cstick_y) \
    X("fighter.buttons", bind_tgg_fighter_buttons) \
    X("fighter.buttons_pressed", bind_tgg_fighter_buttons_pressed) \
    X("fighter.trigger", bind_tgg_fighter_trigger) \
    X("fighter.stick_x_age", bind_tgg_fighter_stick_x_age) \
    X("fighter.stick_y_age", bind_tgg_fighter_stick_y_age) \
    X("fighter.stick_x_age_kept", bind_tgg_fighter_stick_x_age_kept) \
    X("fighter.stick_y_age_kept", bind_tgg_fighter_stick_y_age_kept) \
    X("fighter.on_platform", bind_tgg_fighter_on_platform) \
    X("pad.stick_x", bind_tgg_pad_stick_x) \
    X("pad.stick_y", bind_tgg_pad_stick_y) \
    X("pad.cstick_x", bind_tgg_pad_cstick_x) \
    X("pad.cstick_y", bind_tgg_pad_cstick_y) \
    X("pad.dash_threshold", bind_tgg_pad_dash_threshold) \
    X("pad.sdi_threshold", bind_tgg_pad_sdi_threshold) \
    X("pad.tumble_threshold", bind_tgg_pad_tumble_threshold) \
    X("pad.spot_dodge_threshold", bind_tgg_pad_spot_dodge_threshold) \
    X("pad.roll_frames", bind_tgg_pad_roll_frames) \
    X("draw.text_width", bind_tgg_text_width) \
    X("sound.play", bind_tgg_sound_play) \
    X("control.boot_mode", bind_tgg_boot_mode) \
    X("control.pause", bind_tgg_pause) \
    X("control.paused", bind_tgg_paused) \
    X("control.step", bind_tgg_step) \
    X("control.set_speed", bind_tgg_set_speed) \
    X("control.speed", bind_tgg_speed) \
    X("control.fast_forward", bind_tgg_fast_forward) \
    X("control.fast_forwarding", bind_tgg_fast_forwarding) \
    X("input.key_down", bind_tgg_key_down) \
    X("input.key_pressed", bind_tgg_key_pressed) \
    X("menu.back", bind_tgg_menu_back) \
    X("menu.shared", bind_tgg_menu_shared) \
    X("menu.label", bind_tgg_menu_label) \
    X("menu.pick", bind_tgg_menu_pick) \
    X("screen.close", bind_tgg_screen_close) \
    X("screen.end_match", bind_tgg_end_match) \
    X("sound.menu", bind_tgg_menu_sound) \
    X("files.has_suffix", bind_tgg_has_suffix) \
    X("in_match", bind_tgg_in_match) \
    X("frame", bind_tgg_frame) \
    X("frame_final", bind_tgg_frame_final) \
    X("content.character_count", bind_tgg_character_count) \
    X("content.character_id", bind_tgg_character_id) \
    X("content.character_kind", bind_tgg_character_kind) \
    X("content.costume_id", bind_tgg_costume_id) \
    X("content.stage_count", bind_tgg_stage_count) \
    X("content.stage_id", bind_tgg_stage_id) \
    X("content.stage_kind", bind_tgg_stage_kind) \
    X("content.stage_name", bind_tgg_stage_name) \

