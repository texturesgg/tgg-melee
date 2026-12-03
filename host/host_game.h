/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * Host entry points called by the game (game/src/ and host/hsd_archive.c).
 *
 * ABI RULE: game/ compiles with host/compat/stdbool.h where `bool` is a
 * 4-byte `int`, whereas host/ compiles with C17 1-byte `_Bool`. Never include
 * <stdbool.h> or use `bool` in this header — use `int` for all boolean values
 * crossing the game/host boundary.
 */
#ifndef TGG_HOST_GAME_H
#define TGG_HOST_GAME_H

#include <stddef.h>
#include <stdint.h>

struct CSSData;
struct GameModeState;
struct HSD_GObj;
struct HSD_ImageDesc;
struct HSD_JObj;
struct HSD_Text;
struct MatchExitInfo;
struct SSSData;
struct StartMeleeData;

/* ---- Async I/O, interrupts, timing and diagnostics -------------------------- */

/* Where the game waits on the disc, ARAM or memory card (lb_800195D0): while
 * alarms are held, and under TGG_SYNC_DISC, finishes and delivers what's
 * posted, in the same place on every run. */
void host_io_wait(void);
/* Where the game waits for its controller poll alarm (gmscene.c): under
 * TGG_SYNC_DISC's clock, moves the clock to the next alarm's time. */
void host_alarm_wait(void);
/* For an interrupt callback another thread calls, with interrupts disabled:
 * nonzero when interrupts are held, and the callback is queued to run when
 * the hold ends. */
int host_interrupt_deferred(void (*callback)(void));
/* TGG_JITTER timing fault injection (rollback.c). */
void host_jitter(int site);
/* Whether TGG_UNPACED=1: frames run as fast as they go (sdk/vi.c). */
int host_unpaced(void);
/* Under TGG_POISON_ALLOC=1, stops when a fighter holds an unset damage source. */
void host_check_fighters(void);

/* ---- Archives (archives.c, called by host/hsd_archive.c) -------------------- */

/* The archive at `src` (`size` bytes, as on the disc) converted to the native
 * layout: little-endian, with 8-byte pointers. NULL if no pack has a copy. */
uint8_t* HSD_ArchiveNative(const uint8_t* src, size_t size, size_t* native_size);

/* ---- Scene loop, controllers, rollback, synctest, replay, HUD --------------- */

/* Set while a logic frame runs (gmscene.c): viewer input reads as nothing. */
extern int host_in_logic_frame;
/* Reads controllers for a logic frame (lb_800198E0), then replay & pad_read. */
void host_pads_read(void);
/* Runs one logic frame of the simulation (with TGG_SYNCTEST=1 re-run check). */
void host_sim_step(void (*step)(void));
/* After a logic frame: compares the fighters with the replay. */
void host_replay_frame_end(void);
/* Scene loop frame control: -1 to run as usual, else logic frames to run now. */
int host_frame_control(void);
/* Runs one logic frame of the scene loop (gmscene.c). Returns 0 if held. */
int host_logic_frame(void (*frame)(void), void (*draw)(void), int (*leaving)(void));
/* Fast-forward frames before each displayed frame's logic frames. */
void host_fast_forward(void (*frame_fn)(void), void (*draw_fn)(void), int (*leaving)(void));
/* Around drawing the scene (gmscene.c): undoes draw writes on held frames. */
void host_draw_begin(void);
void host_draw_end(void);
/* Draws the port's screens and runs the hud_draw event over the scene. */
void host_hud_draw(void);
/* Presentation-only fighter model tint for ftmaterial.c; returns 1 if tinted. */
int host_fighter_tint(int slot, uint8_t* r, uint8_t* g, uint8_t* b, uint8_t* a, int has_color);

/* ---- Boot, VS rules, match setup and save hold ------------------------------ */

const struct StartMeleeData* host_boot_match(void);
int host_boot_mode(void);
void host_boot_rules(struct StartMeleeData* start);
void host_vs_rules(struct StartMeleeData* start);
void host_match_setup(struct StartMeleeData* data);
int host_save_held(void);
int host_match_start_fresh(void);

/* ---- Online menus and session (online.c, session.c) ------------------------- */

typedef struct host_online_pick {
    int known, ckind, color, team, ready;
    char costume[88]; /* an added costume's content id, "" for the character's own */
} host_online_pick;

int host_online(void);
int host_online_me(void);
int host_online_players(void);
void host_online_css_enter(void);
void host_online_css_exit(void);
int host_online_css(void);
const host_online_pick* host_online_pick_of(int side);
void host_online_post_pick(const host_online_pick* pick);
int host_online_offered(void);
int host_online_take_offer(struct StartMeleeData* out);
void host_online_offer_used(void);
void host_online_post_back(void);
void host_online_set_tag(const char* sjis);
int host_online_backed(void);
int host_online_chosen(void);
void host_online_offer(const struct StartMeleeData* data, struct StartMeleeData* vs);
int host_session_match_seed(uint32_t* seed);

/* ---- Screen mode states (screen.c, gmscdata.c, mncharsel.c) ----------------- */

void host_screen_scene_enter(void* data);
void host_screen_scene_exit(void* data);
extern struct StartMeleeData host_screen_start;
extern struct MatchExitInfo host_screen_exit;
void host_screen_match_enter(struct GameModeState* state);
void host_screen_match_exit(struct GameModeState* state);
void host_screen_match_rules(struct StartMeleeData* start);
int host_screen_match_entering(void);
extern struct CSSData host_choose_css;
extern struct SSSData host_choose_sss;
int host_screen_choosing(void);
int host_screen_choosing_shared(void);
int host_css_panel_open(int port);
void host_choose_css_enter(struct GameModeState* state);
void host_choose_css_exit(struct GameModeState* state);
void host_choose_sss_enter(struct GameModeState* state);
void host_choose_sss_exit(struct GameModeState* state);
void host_main_menu_top(void);

/* ---- Menus (menu.c, mnmain.c, mnname.c, mnnamenew.c, mnstagesel.c) ---------- */

#define HOST_MENU_MOD 0x40
int host_menu_on(int kind);
int host_menu_rows(int kind);
int host_menu_sel(int kind, int row);
int host_menu_hidden(int kind, int sel);
int host_menu_position(int kind, int sel);
void host_menu_layout_rows(struct HSD_JObj** slots, int count);
int host_menu_picture_sel(int kind, int sel);
void host_menu_picture_shown(struct HSD_JObj* picture, int kind, int sel);
void host_menu_panel(struct HSD_JObj* panel);
int host_menu_keyboard_open(void);
void host_menu_keyboard_closed(const char* text);
void host_menu_keyboard_return(int* kind, int* sel);
void mn_tgg_keyboard_closed(void);
int host_menu_describe_changed(int kind, int sel);
int host_menu_input(int kind, uint32_t buttons);
int host_menu_return(int* kind, int* sel);
void host_menu_label(struct HSD_JObj* cursor, int kind, int sel);
int host_menu_description(int kind, int sel, struct HSD_Text* text);
void host_jobj_dim(struct HSD_JObj* jobj);
void host_jobj_art(struct HSD_JObj* jobj, int art);

/* ---- Mods, content registries, costumes, stages, items, audio --------------- */

const char* host_costume_file(int kind, int costume, const char* disc_file);
void host_file_name(char* name, size_t cap);
void host_registry_attrs(int kind, void* attrs);
int host_registry_swap(int slot, int kind);
int host_art_id(int what, int ckind);
int host_art_player(int what, int player, int ckind);
struct HSD_ImageDesc* host_art_image(int id);
int host_costume_count(int ckind);
int host_costume_pick(int player, int ckind, int index);
int host_costume_picked(int player, int ckind, int like);
int host_costume_index(int ckind, const char* id);
void host_costume_clear(void);
int host_costume_slot(int player, int kind, int costume);
int host_costume_extra(int kind);
int host_costume_like(int kind, int slot);
int host_costume_art(int what, int ckind, int index);
void host_item_made(struct HSD_GObj* gobj);
int host_stage_offered(int stkind);
int host_stages_added(void);
int host_stage_added_kind(int i);
int host_stage_added_code(int i);
int host_stage_added_random(int i);
enum { HOST_STAGE_ART_ICON, HOST_STAGE_ART_NAME };
int host_stage_art(int what, int stkind);
int host_stage_song(int stkind, int alt);
const char* host_song_file(int song);
void host_sss_pages(int page, int pages);
void host_audio_plays_stop(void);

#endif
