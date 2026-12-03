/* Made by mods/api/gen.py from curated.json: don't edit. */
#ifdef __cplusplus
extern "C" {
#endif
#include "tgg/gen/handles.h"

int tgg_mode(void);
int tgg_mode_pause_screen(void);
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
float tgg_stage_blast_zone_left(void);
float tgg_stage_blast_zone_right(void);
float tgg_stage_blast_zone_top(void);
float tgg_stage_blast_zone_bottom(void);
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
float tgg_draw_text_width(float size, const char* text);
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
int tgg_match_finish(void);
void tgg_sound_menu(int sound);
int tgg_has_suffix(const char* name, const char* suffix);
int tgg_in_match(void);
int tgg_frame(void);
int tgg_frame_final(void);
const char* tgg_content_costume(int player);
const char* tgg_content_stage_name(const char* id);
#ifdef __cplusplus
}
#endif

static int bind_tgg_mode(lua_State* L)
{
    lua_pushnumber(L, (double) tgg_mode());
    return 1;
}

static int bind_tgg_mode_pause_screen(lua_State* L)
{
    lua_pushboolean(L, tgg_mode_pause_screen() != 0);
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

static int bind_tgg_session_menu_input(lua_State* L)
{
    const int a0 = tgg_script_check_int(L, 1, "player");
    lua_pushnumber(L, (double) tgg_session_menu_input(a0));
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

static int bind_tgg_stage_blast_zone_left(lua_State* L)
{
    lua_pushnumber(L, (double) tgg_stage_blast_zone_left());
    return 1;
}

static int bind_tgg_stage_blast_zone_right(lua_State* L)
{
    lua_pushnumber(L, (double) tgg_stage_blast_zone_right());
    return 1;
}

static int bind_tgg_stage_blast_zone_top(lua_State* L)
{
    lua_pushnumber(L, (double) tgg_stage_blast_zone_top());
    return 1;
}

static int bind_tgg_stage_blast_zone_bottom(lua_State* L)
{
    lua_pushnumber(L, (double) tgg_stage_blast_zone_bottom());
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

static int bind_tgg_draw_bounds(lua_State* L)
{
    push_rect(L, tgg_draw_bounds());
    return 1;
}

static int bind_tgg_draw_rect(lua_State* L)
{
    const float a0 = tgg_script_check_float(L, 1, "x");
    const float a1 = tgg_script_check_float(L, 2, "y");
    const float a2 = tgg_script_check_float(L, 3, "w");
    const float a3 = tgg_script_check_float(L, 4, "h");
    const tgg_color a4 = check_color(L, 5);
    shape_room(L);
    tgg_draw_rect(a0, a1, a2, a3, a4);
    return 0;
}

static int bind_tgg_draw_text(lua_State* L)
{
    const float a0 = tgg_script_check_float(L, 1, "x");
    const float a1 = tgg_script_check_float(L, 2, "y");
    const float a2 = tgg_script_check_float(L, 3, "size");
    const tgg_color a3 = check_color(L, 4);
    const int a4 = tgg_script_check_int(L, 5, "align");
    const char* a5 = tgg_script_check_string(L, 6, "text");
    lua_pushnumber(L, (double) tgg_draw_text(a0, a1, a2, a3, a4, a5));
    return 1;
}

static int bind_tgg_draw_text_width(lua_State* L)
{
    const float a0 = tgg_script_check_float(L, 1, "size");
    const char* a1 = tgg_script_check_string(L, 2, "text");
    lua_pushnumber(L, (double) tgg_draw_text_width(a0, a1));
    return 1;
}

static int bind_tgg_draw_text_fit_end(lua_State* L)
{
    char a0[1024];
    const float a2 = tgg_script_check_float(L, 1, "size");
    const float a3 = tgg_script_check_float(L, 2, "width");
    const char* a4 = tgg_script_check_string(L, 3, "text");
    tgg_draw_text_fit_end(a0, (int) sizeof a0, a2, a3, a4);
    lua_pushstring(L, a0);
    return 1;
}

static int bind_tgg_draw_text_fit(lua_State* L)
{
    char a0[1024];
    const float a2 = tgg_script_check_float(L, 1, "size");
    const float a3 = tgg_script_check_float(L, 2, "width");
    const char* a4 = tgg_script_check_string(L, 3, "text");
    tgg_draw_text_fit(a0, (int) sizeof a0, a2, a3, a4);
    lua_pushstring(L, a0);
    return 1;
}

static int bind_tgg_draw_clip(lua_State* L)
{
    const bool has_a0 = !lua_isnoneornil(L, 1);
    const tgg_rect val_a0 = has_a0 ? check_rect(L, 1) : tgg_rect{};
    tgg_draw_clip(has_a0 ? &val_a0 : nullptr);
    return 0;
}

static int bind_tgg_draw_world_to_screen(lua_State* L)
{
    const float a0 = tgg_script_check_float(L, 1, "x");
    const float a1 = tgg_script_check_float(L, 2, "y");
    float a2 = 0;
    float a3 = 0;
    const int res = tgg_draw_world_to_screen(a0, a1, &a2, &a3);
    lua_pushnumber(L, a2);
    lua_pushnumber(L, a3);
    lua_pushboolean(L, res != 0);
    return 3;
}

static int bind_tgg_draw_line(lua_State* L)
{
    const float a0 = tgg_script_check_float(L, 1, "x0");
    const float a1 = tgg_script_check_float(L, 2, "y0");
    const float a2 = tgg_script_check_float(L, 3, "x1");
    const float a3 = tgg_script_check_float(L, 4, "y1");
    const float a4 = tgg_script_check_float(L, 5, "width");
    const tgg_color a5 = check_color(L, 6);
    shape_room(L);
    tgg_draw_line(a0, a1, a2, a3, a4, a5);
    return 0;
}

static int bind_tgg_draw_triangle(lua_State* L)
{
    const float a0 = tgg_script_check_float(L, 1, "x0");
    const float a1 = tgg_script_check_float(L, 2, "y0");
    const float a2 = tgg_script_check_float(L, 3, "x1");
    const float a3 = tgg_script_check_float(L, 4, "y1");
    const float a4 = tgg_script_check_float(L, 5, "x2");
    const float a5 = tgg_script_check_float(L, 6, "y2");
    const tgg_color a6 = check_color(L, 7);
    shape_room(L);
    tgg_draw_triangle(a0, a1, a2, a3, a4, a5, a6);
    return 0;
}

static int bind_tgg_draw_polygon(lua_State* L)
{
    float a0[2 * TGG_DRAW_MAX_POINTS];
    const int a1 = check_points(L, 1, a0);
    const tgg_color a2 = check_color(L, 2);
    shape_room(L);
    tgg_draw_polygon(a0, a1, a2);
    return 0;
}

static int bind_tgg_draw_polygon_outline(lua_State* L)
{
    float a0[2 * TGG_DRAW_MAX_POINTS];
    const int a1 = check_points(L, 1, a0);
    const float a2 = tgg_script_check_float(L, 2, "width");
    const tgg_color a3 = check_color(L, 3);
    shape_room(L);
    tgg_draw_polygon_outline(a0, a1, a2, a3);
    return 0;
}

static int bind_tgg_draw_rect_outline(lua_State* L)
{
    const float a0 = tgg_script_check_float(L, 1, "x");
    const float a1 = tgg_script_check_float(L, 2, "y");
    const float a2 = tgg_script_check_float(L, 3, "w");
    const float a3 = tgg_script_check_float(L, 4, "h");
    const float a4 = tgg_script_check_float(L, 5, "width");
    const tgg_color a5 = check_color(L, 6);
    shape_room(L);
    tgg_draw_rect_outline(a0, a1, a2, a3, a4, a5);
    return 0;
}

static int bind_tgg_draw_circle(lua_State* L)
{
    const float a0 = tgg_script_check_float(L, 1, "x");
    const float a1 = tgg_script_check_float(L, 2, "y");
    const float a2 = tgg_script_check_float(L, 3, "radius");
    const tgg_color a3 = check_color(L, 4);
    shape_room(L);
    tgg_draw_circle(a0, a1, a2, a3);
    return 0;
}

static int bind_tgg_draw_circle_outline(lua_State* L)
{
    const float a0 = tgg_script_check_float(L, 1, "x");
    const float a1 = tgg_script_check_float(L, 2, "y");
    const float a2 = tgg_script_check_float(L, 3, "radius");
    const float a3 = tgg_script_check_float(L, 4, "width");
    const tgg_color a4 = check_color(L, 5);
    shape_room(L);
    tgg_draw_circle_outline(a0, a1, a2, a3, a4);
    return 0;
}

static int bind_tgg_draw_world_line(lua_State* L)
{
    const float a0 = tgg_script_check_float(L, 1, "x0");
    const float a1 = tgg_script_check_float(L, 2, "y0");
    const float a2 = tgg_script_check_float(L, 3, "x1");
    const float a3 = tgg_script_check_float(L, 4, "y1");
    const float a4 = tgg_script_check_float(L, 5, "width");
    const tgg_color a5 = check_color(L, 6);
    shape_room(L);
    tgg_draw_world_line(a0, a1, a2, a3, a4, a5);
    return 0;
}

static int bind_tgg_draw_world_box(lua_State* L)
{
    const float a0 = tgg_script_check_float(L, 1, "x0");
    const float a1 = tgg_script_check_float(L, 2, "y0");
    const float a2 = tgg_script_check_float(L, 3, "x1");
    const float a3 = tgg_script_check_float(L, 4, "y1");
    const float a4 = tgg_script_check_float(L, 5, "width");
    const tgg_color a5 = check_color(L, 6);
    shape_room(L);
    tgg_draw_world_box(a0, a1, a2, a3, a4, a5);
    return 0;
}

static int bind_tgg_draw_fighter_tint(lua_State* L)
{
    const tgg_fighter a0 = tgg_script_check_handle(L, 1, 1);
    const tgg_color a1 = check_color(L, 2);
    tgg_draw_fighter_tint(a0, a1);
    return 0;
}

static int bind_tgg_sound_play(lua_State* L)
{
    const int a0 = tgg_script_check_int(L, 1, "id");
    const float a1 = tgg_script_check_float(L, 2, "volume");
    const float a2 = tgg_script_check_float(L, 3, "pan");
    tgg_sound_play(a0, a1, a2);
    return 0;
}

static int bind_tgg_image_stock_icon(lua_State* L)
{
    const char* a0 = tgg_script_check_string(L, 1, "character");
    const int a1 = tgg_script_check_int(L, 2, "costume");
    const tgg_image* res;
    {
        BudgetPause pause(L);
        res = tgg_image_stock_icon(a0, a1);
    }
    push_image(L, res);
    return 1;
}

static int bind_tgg_image_stage(lua_State* L)
{
    const char* a0 = tgg_script_check_string(L, 1, "stage");
    const tgg_image* res;
    {
        BudgetPause pause(L);
        res = tgg_image_stage(a0);
    }
    push_image(L, res);
    return 1;
}

static int bind_tgg_image_stage_name(lua_State* L)
{
    const char* a0 = tgg_script_check_string(L, 1, "stage");
    const tgg_image* res;
    {
        BudgetPause pause(L);
        res = tgg_image_stage_name(a0);
    }
    push_image(L, res);
    return 1;
}

static int bind_tgg_image_asset(lua_State* L)
{
    const char* a0 = tgg_script_check_string(L, 1, "name");
    const tgg_image* res;
    {
        BudgetPause pause(L);
        res = host_image_asset(tgg_script_mod(L), a0);
    }
    push_image(L, res);
    return 1;
}

static int bind_tgg_image_size(lua_State* L)
{
    const tgg_image* a0 = check_image(L, 1);
    int a1 = 0;
    int a2 = 0;
    tgg_image_size(a0, &a1, &a2);
    lua_pushinteger(L, a1);
    lua_pushinteger(L, a2);
    return 2;
}

static int bind_tgg_draw_image(lua_State* L)
{
    const tgg_image* a0 = check_image(L, 1);
    const float a1 = tgg_script_check_float(L, 2, "x");
    const float a2 = tgg_script_check_float(L, 3, "y");
    const float a3 = tgg_script_check_float(L, 4, "w");
    const float a4 = tgg_script_check_float(L, 5, "h");
    const tgg_color a5 = lua_isnoneornil(L, 6) ? tgg_color{255, 255, 255, 255} : check_color(L, 6);
    tgg_draw_image(a0, a1, a2, a3, a4, a5);
    return 0;
}

static int bind_tgg_snapshot_bytes(lua_State* L)
{
    lua_pushnumber(L, (double) tgg_snapshot_bytes());
    return 1;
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

static int bind_tgg_menu_input(lua_State* L)
{
    lua_pushnumber(L, (double) tgg_menu_input());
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

static int bind_tgg_match_finish(lua_State* L)
{
    lua_pushnumber(L, (double) tgg_match_finish());
    return 1;
}

static int bind_tgg_sound_menu(lua_State* L)
{
    const int a0 = tgg_script_check_int(L, 1, "sound");
    tgg_sound_menu(a0);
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

static int bind_tgg_content_costume(lua_State* L)
{
    const int a0 = tgg_script_check_int(L, 1, "player");
    tgg_script_push_string(L, tgg_content_costume(a0));
    return 1;
}

static int bind_tgg_content_stage_name(lua_State* L)
{
    const char* a0 = tgg_script_check_string(L, 1, "id");
    tgg_script_push_string(L, tgg_content_stage_name(a0));
    return 1;
}

static void bind_match_push_fields(lua_State* L, const tgg_match* m)
{
    set_string(L, "stage", tgg_match_stage(m));
    set_number(L, "stocks", tgg_match_stocks(m));
    set_number(L, "time", tgg_match_time(m));
    set_bool(L, "teams", tgg_match_teams(m) != 0);
    set_number(L, "items", tgg_match_items(m));
    set_number(L, "damage_ratio", tgg_match_damage_ratio(m));
    set_bool(L, "friendly_fire", tgg_match_friendly_fire(m) != 0);
    set_number(L, "self_destruct", tgg_match_self_destruct(m));
    set_bool(L, "pause", tgg_match_pause(m) != 0);
}

static void bind_match_check_fields(lua_State* L, int idx, tgg_match* m)
{
    int v;
    if (match_int(L, idx, "match", "stocks", 0, 99, &v)) {
        tgg_match_set_stocks(m, v);
    }
    if (match_int(L, idx, "match", "time", 0, 5999, &v)) {
        tgg_match_set_time(m, v);
    }
    if (match_bool(L, idx, "match", "teams", &v)) {
        tgg_match_set_teams(m, v);
    }
    if (match_int(L, idx, "match", "items", -1, 4, &v)) {
        tgg_match_set_items(m, v);
    }
    lua_getfield(L, idx, "damage_ratio");
    if (!lua_isnil(L, -1)) {
        const double r = lua_isnumber(L, -1) ? lua_tonumber(L, -1) : NAN;
        if (!(r >= 0.5 && r <= 2)) {
            luaL_error(L, "match.damage_ratio is a number from 0.5 to 2");
        }
        tgg_match_set_damage_ratio(m, (float) r);
    }
    lua_pop(L, 1);
    if (match_bool(L, idx, "match", "friendly_fire", &v)) {
        tgg_match_set_friendly_fire(m, v);
    }
    if (match_int(L, idx, "match", "self_destruct", -2, 0, &v)) {
        tgg_match_set_self_destruct(m, v);
    }
    if (match_bool(L, idx, "match", "pause", &v)) {
        tgg_match_set_pause(m, v);
    }
}

static void bind_match_player_push_fields(lua_State* L, const tgg_match* m, int i)
{
    set_number(L, "kind", tgg_match_player(m, i));
    set_string(L, "character", tgg_match_character(m, i));
    set_number(L, "costume", tgg_match_costume(m, i));
    set_number(L, "team", tgg_match_team(m, i));
    set_number(L, "cpu_level", tgg_match_cpu_level(m, i));
    const int side_v = tgg_match_player_side(m, i);
    if (side_v >= 0) {
        set_number(L, "side", side_v);
    }
}

static void bind_match_player_check_fields(lua_State* L, int p, const char* what, tgg_match* m, int i)
{
    int v;
    if (match_int(L, p, what, "kind", TGG_PLAYER_HUMAN, TGG_PLAYER_NONE, &v)) {
        tgg_match_set_player(m, i, v);
    }
    if (match_int(L, p, what, "costume", 0, 255, &v)) {
        tgg_match_set_costume(m, i, v);
    }
    if (match_int(L, p, what, "team", 0, 2, &v)) {
        tgg_match_set_team(m, i, v);
    }
    if (match_int(L, p, what, "cpu_level", 0, 9, &v) && v > 0) {
        tgg_match_set_cpu_level(m, i, v);
    }
    if (match_int(L, p, what, "side", 0, TGG_SESSION_MAX - 1, &v)) {
        tgg_match_set_player_side(m, i, v);
    }
}

#define TGG_SCRIPT_BINDINGS(X) \
    X("mode.current", bind_tgg_mode) \
    X("mode.pause_screen", bind_tgg_mode_pause_screen) \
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
    X("session.menu_input", bind_tgg_session_menu_input) \
    X("session.name", bind_tgg_session_name) \
    X("mode.single_player", bind_tgg_mode_single_player) \
    X("stage.current", bind_tgg_stage) \
    X("stage.spawn_x", bind_tgg_stage_spawn_x) \
    X("stage.spawn_y", bind_tgg_stage_spawn_y) \
    X("stage.camera_left", bind_tgg_stage_camera_left) \
    X("stage.camera_right", bind_tgg_stage_camera_right) \
    X("stage.camera_top", bind_tgg_stage_camera_top) \
    X("stage.camera_bottom", bind_tgg_stage_camera_bottom) \
    X("stage.blast_zone_left", bind_tgg_stage_blast_zone_left) \
    X("stage.blast_zone_right", bind_tgg_stage_blast_zone_right) \
    X("stage.blast_zone_top", bind_tgg_stage_blast_zone_top) \
    X("stage.blast_zone_bottom", bind_tgg_stage_blast_zone_bottom) \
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
    X("draw.bounds", bind_tgg_draw_bounds) \
    X("draw.rect", bind_tgg_draw_rect) \
    X("draw.text", bind_tgg_draw_text) \
    X("draw.text_width", bind_tgg_draw_text_width) \
    X("draw.text_fit_end", bind_tgg_draw_text_fit_end) \
    X("draw.text_fit", bind_tgg_draw_text_fit) \
    X("draw.clip", bind_tgg_draw_clip) \
    X("draw.world_to_screen", bind_tgg_draw_world_to_screen) \
    X("draw.line", bind_tgg_draw_line) \
    X("draw.triangle", bind_tgg_draw_triangle) \
    X("draw.polygon", bind_tgg_draw_polygon) \
    X("draw.polygon_outline", bind_tgg_draw_polygon_outline) \
    X("draw.rect_outline", bind_tgg_draw_rect_outline) \
    X("draw.circle", bind_tgg_draw_circle) \
    X("draw.circle_outline", bind_tgg_draw_circle_outline) \
    X("draw.world_line", bind_tgg_draw_world_line) \
    X("draw.world_box", bind_tgg_draw_world_box) \
    X("draw.fighter_tint", bind_tgg_draw_fighter_tint) \
    X("sound.play", bind_tgg_sound_play) \
    X("image.stock_icon", bind_tgg_image_stock_icon) \
    X("image.stage", bind_tgg_image_stage) \
    X("image.stage_name", bind_tgg_image_stage_name) \
    X("image.asset", bind_tgg_image_asset) \
    X("image.size", bind_tgg_image_size) \
    X("draw.image", bind_tgg_draw_image) \
    X("snapshot.bytes", bind_tgg_snapshot_bytes) \
    X("control.boot_mode", bind_tgg_boot_mode) \
    X("control.pause", bind_tgg_pause) \
    X("control.paused", bind_tgg_paused) \
    X("control.step", bind_tgg_step) \
    X("control.set_speed", bind_tgg_set_speed) \
    X("control.speed", bind_tgg_speed) \
    X("control.fast_forward", bind_tgg_fast_forward) \
    X("control.fast_forwarding", bind_tgg_fast_forwarding) \
    X("input.menu", bind_tgg_menu_input) \
    X("input.key_down", bind_tgg_key_down) \
    X("input.key_pressed", bind_tgg_key_pressed) \
    X("menu.back", bind_tgg_menu_back) \
    X("menu.shared", bind_tgg_menu_shared) \
    X("menu.label", bind_tgg_menu_label) \
    X("menu.pick", bind_tgg_menu_pick) \
    X("screen.close", bind_tgg_screen_close) \
    X("match.finish", bind_tgg_match_finish) \
    X("sound.menu", bind_tgg_sound_menu) \
    X("files.has_suffix", bind_tgg_has_suffix) \
    X("in_match", bind_tgg_in_match) \
    X("frame", bind_tgg_frame) \
    X("frame_final", bind_tgg_frame_final) \
    X("content.costume", bind_tgg_content_costume) \
    X("content.stage_name", bind_tgg_content_stage_name) \

