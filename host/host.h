/* SPDX-License-Identifier: GPL-3.0-or-later */
/* What the host's parts call in each other. */
#ifndef TGG_HOST_H
#define TGG_HOST_H

/* The game reads this file with its bool, an int (host/compat/stdbool.h), and
 * the host with a one-byte _Bool, which leaves the upper bits of a result
 * unset: what the game or C++ calls returns int, not bool. */
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define HOST_MEM1_SIZE (24u * 1024u * 1024u)

/* sdk/os.c */
void host_os_init(void);
void host_async_post(void);
uint32_t host_async_posts(void);
/* sdk/clock.c: with TGG_SYNC_DISC=1 the OS clock follows the retrace count. */
void host_clock_init(void);
void host_clock_set_timescale(float scale);
/* Whether it does (TGG_SYNC_DISC=1). */
int host_clock_virtual(void);
/* Under that clock, moves it on to the read that first reaches target (an
 * OSTime), as a loop reading it would. */
void host_clock_advance_to(int64_t target);
/* aram.c: called directly by sdk/ar.c on MRAM->ARAM writes */
void host_aram_record_write(uint32_t dest, uint32_t length);
/* Runs every due alarm; called at the frame boundary and whenever the game
 * thread re-enables interrupts. */
void host_run_alarms(void);
/* Synctest runs frames it may run again. While held, interrupt callbacks
 * from other threads (GX draw done) are queued until the hold ends, and
 * re-enabling interrupts mixes no audio (it follows the wall clock). Alarms,
 * and disc, ARAM and card completions, still run, each counted by
 * host_async_activity along with every alarm set or cancelled. */
void host_hold_interrupts(bool hold);
/* While held, re-enabling interrupts delivers nothing but ARAM transfers, which a
 * synchronous copy waits for (host_resim_arq_delivered): for synctest's re-run
 * of a frame in which host_async_activity didn't change, and for every frame
 * of a match. */
void host_hold_alarms(bool hold);
/* Finishes the disc, ARAM and memory card work posted so far and fires the
 * alarms that are due, until nothing more happens: the boundary between two
 * logic frames of a match. */
void host_io_drain(void);
/* Where the game waits on the disc, ARAM or memory card (lb_800195D0): while
 * alarms are held, and under TGG_SYNC_DISC, finishes and delivers what's
 * posted, in the same place on every run. */
void host_io_wait(void);
/* At each retrace under TGG_SYNC_DISC: delivers everything finished, the disc
 * reads included, which otherwise wait for this or a wait point. */
void host_io_retrace(void);
/* Where the game waits for its controller poll alarm (gmscene.c): under
 * TGG_SYNC_DISC's clock, moves the clock to the next alarm's time, which the
 * loop would otherwise reach one read at a time (thousands of reads a frame
 * once the reads made while loading have put the clock ahead). */
void host_alarm_wait(void);
/* The alarms, which a rollback leaves as they are. */
#define HOST_ALARMS_MAX 64
typedef struct HostAlarms {
    int count;
    void* alarm[HOST_ALARMS_MAX];
    uint8_t data[HOST_ALARMS_MAX][64];
} HostAlarms;
void host_alarms_save(HostAlarms* alarms);
void host_alarms_load(const HostAlarms* alarms);
/* What host_async_activity counts, by kind, so far */
enum {
    HOST_IO_ALARM_SET,
    HOST_IO_ALARM_CANCEL,
    HOST_IO_ALARM_FIRE,     /* a one-shot alarm */
    HOST_IO_ALARM_PERIODIC, /* the controller poll's */
    HOST_IO_ARAM,           /* ARAM transfers delivered */
    HOST_IO_CARD,
    HOST_IO_DISC,
    HOST_IO_KINDS
};
void host_io_counts(unsigned counts[HOST_IO_KINDS]);
/* Counts what happened outside the game's own state: alarms set, cancelled
 * or fired, and disc, ARAM and card completions delivered. */
unsigned host_async_activity(void);
/* The ARAM transfers delivered while alarms were held, since the last call. A
 * re-run that delivers one has done something the first run didn't, and isn't
 * compared. */
unsigned host_resim_arq_delivered(void);
/* For an interrupt callback another thread calls, with interrupts
 * disabled: true when interrupts are held, and the callback is queued to
 * run when the hold ends. */
int host_interrupt_deferred(void (*callback)(void));

/* rollback.c: TGG_JITTER, for checking that timing can't reach the simulation:
 * now and then, site 0 (a logic frame's start) moves the clock on by 40 ms of
 * reads, as a slow frame would, and site 1 (the GPU thread's draw-done)
 * sleeps, as a slow GPU would. Each site keeps its own sequence. */
void host_jitter(int site);

/* track.c */
/* The simulation's state saved by what changed: pages are read-only until
 * written, and the first write after a save logs the page. A save is a mark
 * in the log and a copy of the few bytes that share a page with other data. */
typedef struct HostTrackSave HostTrackSave;
/* Starts watching (at a match's start); false if the platform can't, and
 * rollback saves whole states instead. */
bool host_track_begin(void);
void host_track_end(void);
/* Page tracking is on: a match is being saved by the pages it writes */
bool host_track_active(void);
HostTrackSave* host_track_save_new(void);
/* A save that is only restored right after it, with no save between (a held
 * frame's drawing, undone): restoring it leaves the pages written since the
 * save before it writable, so they aren't logged again. */
HostTrackSave* host_track_undo_new(void);
void host_track_save(HostTrackSave* save);
/* Puts every page written since the save back; the saves after it are gone. */
void host_track_restore(const HostTrackSave* save);
/* Drops what only saves older than this one would need. */
void host_track_forget(const HostTrackSave* save);
/* The bytes a save copies whole. */
size_t host_track_bytes(const HostTrackSave* save);
/* Pages logged so far. */
uint64_t host_track_faults(void);
/* Logs a range and makes it writable now: for a system call about to write it. */
void host_track_touch(void* ptr, size_t len);
/* Archive copies come and go (archives.c); each is whole pages. */
void host_track_copy_added(void* ptr, size_t len);
void host_track_copy_removed(void* ptr);
/* Drops the page log and re-establishes the watch set (after loading a snapshot). */
void host_track_reset(void);
/* Temporarily unprotects watched pages and skips fault logging (nestable). */
void host_track_bypass(bool on);

/* aram.c */
/* Under rollback, each copy into ARAM keeps what it overwrites: a save marks
 * the log, a restore undoes the copies since the save's mark, and the copies
 * before the oldest state kept are forgotten. */
void host_aram_track(bool on);
uint64_t host_aram_mark(void);
void host_aram_undo(uint64_t mark);
void host_aram_forget(uint64_t mark);

/* sdk/audio.c */
/* In a match: the mixer runs from host_audio_sim_pump, at
 * each logic frame's boundary, as many mixer frames as the logic frames up to
 * `frame` call for; `output` is false in a re-run, whose sound already
 * played. */
void host_audio_sim(bool on);
void host_audio_sim_pump(int frame, bool output);
/* Mixes the audio frames due and runs the game's AX callback after each;
 * called with interrupts masked, where the AX interrupt would have run. */
void host_audio_pump(void);
/* Plays one of the game's sound effects for a view (tgg_sound_play), outside
 * the simulation: 0, or -1 for a sound that isn't there */
int host_audio_play(int sound, float volume, float pan);
/* Master output volume, 0.0 to 1.0 (applied at the SDL audio stream, after the
 * mix, so the simulation and WAV dumps never see it) */
void host_audio_set_volume(float volume);
float host_audio_volume(void);
/* Calls fn for each piece of the voices' state, which the game's sound
 * code keeps in step with its own, so rollback saves and restores them
 * with the game. */
void host_audio_each_state(void (*fn)(uint8_t* state, size_t size, void* user),
                           void* user);

/* paths.c */
/* Where the port keeps things. Each returns a string that stays valid. */
/* Next to the executable, or $TGG_TYPES / $TGG_SYMBOLS: what the converter
 * runs from */
const char* host_types_path(void);
const char* host_symbols_path(void);
typedef struct TggConvert TggConvert;
/* $TGG_NATIVE_PACK, else the pack this converter and its types make, in the
 * data directory: named after them (native-<version>-<fingerprint>.pack), so
 * a game whose converter or types differ makes its own pack beside it rather
 * than replacing one another game has mapped */
const char* host_pack_path(const TggConvert* ctx);
/* Whether host_pack_path is the data directory's own, not $TGG_NATIVE_PACK */
bool host_pack_default(void);
/* Deletes the data directory's other packs, which older converters or types
 * made. One another game still has open stays (Windows won't delete it). */
void host_packs_prune(const TggConvert* ctx);
/* $TGG_MODS_DIR, else mods in the data directory */
const char* host_mods_dir(void);
/* $TGG_CACHE_DIR, else tgg-melee in $XDG_CACHE_HOME or ~/.cache */
const char* host_cache_dir(void);
/* The data directory, with a trailing slash: where the pack, mods and saves
 * go unless the environment says otherwise */
const char* host_data_dir(void);
/* Mods' settings (tgg/settings.h): TGG_SETTINGS, else settings.json in the data
 * directory */
const char* host_settings_path(void);
/* Port preferences (fullscreen, volume): TGG_PREFS, else prefs.json in the data
 * directory */
const char* host_prefs_path(void);
void host_prefs_load(void);
int host_prefs_fullscreen(void);
void host_prefs_set_fullscreen(int on);
int host_prefs_volume(void);
void host_prefs_set_volume(int percent);
/* The game's arguments, which a restart (restart.c, tgg/restart.h) starts the
 * next game with */
void host_restart_args(int argc, char** argv);
/* mkdir -p */
bool host_mkdirs(const char* path);
/* mkdir -p of the directory a file goes in */
bool host_mkdirs_for(const char* file);

/* parallel.c */
/* Runs fn(0..count-1) on as many threads as there are CPUs (or
 * $TGG_THREADS) and returns when all are done. */
void host_parallel(size_t count, void (*fn)(size_t index, void* user),
                   void* user);

/* disc.c */
typedef struct HostDiscFile {
    char* path; /* "/dir/name", as the disc spells it */
} HostDiscFile;
/* Every file on the disc, before any overlay is registered. */
bool host_disc_list(HostDiscFile** files, size_t* count);
/* A disc file's contents (malloc'd); may be called from several threads. */
uint8_t* host_disc_read(const char* path, size_t* size);

/* clean.c */
/* Compare the disc with a clean NTSC 1.02 disc (cached per image), keep clean
 * copies of the files skins replace, and serve them in place of edited ones.
 * Call after the disc opens, before anything reads it. */
void host_disc_clean(const char* iso);
/* Register the disc overlay: the clean copies, with `files` on top. */
struct TggOverlayFile;
void host_disc_overlay(const struct TggOverlayFile* files, size_t count);
/* Add the edited disc files that count to the mod-set id. */
void host_disc_add_counted(void);
/* Whether a disc path is a menu or trophy file, which never reaches a match. */
bool host_free_path(const char* disc_path);

/* archives.c */
/* The archive at `src` (`size` bytes, as on the disc) converted to the native
 * layout: little-endian, with 8-byte pointers. NULL if no pack has a copy. */
uint8_t* HSD_ArchiveNative(const uint8_t* src, size_t size, size_t* native_size);
typedef struct TggConvert TggConvert;
typedef enum HostPackStatus {
    HOST_PACK_OK,
    HOST_PACK_MISSING,
    HOST_PACK_STALE, /* made by another converter or other types */
    HOST_PACK_BAD,
} HostPackStatus;
/* Maps a pack of converted archives for HSD_ArchiveParse to look in; packs
 * mapped later are looked in first. */
HostPackStatus host_archives_map(const TggConvert* ctx, const char* path);
/* Whether `path` is a pack made by this converter, without mapping it. */
HostPackStatus host_archives_check(const TggConvert* ctx, const char* path);
/* Number of converted archives in a valid pack at `path`, or -1 if invalid/missing. */
int64_t host_archives_pack_count(const TggConvert* ctx, const char* path);
/* Converts every archive on the disc into a pack at `path`, in parallel,
 * printing progress. */
bool host_archives_build(const TggConvert* ctx, const char* path);
/* Calls fn for each converted copy the game has loaded, which it writes
 * into, so rollback saves and restores them. */
void host_archives_each(void (*fn)(uint8_t* copy, size_t size, void* user),
                        void* user);
/* Calls fn for the table of which disc buffer each copy was made for, which
 * rollback saves and restores with the copies. */
void host_archives_each_state(void (*fn)(uint8_t* state, size_t size, void* user),
                              void* user);
/* Called once per logic frame: a copy the game lets go of is freed only after
 * `keep` more ticks, so a state saved before it was let go of can still be
 * restored. 0 frees them at once. */
void host_archives_tick(unsigned keep);
/* Around restoring the table: copies the restored state doesn't use are let
 * go of, and the ones it uses again are kept. */
/* A snapshot holds an archive copy (state.c): kept while held, even retired */
void host_archives_pin(uint8_t* copy);
void host_archives_unpin(uint8_t* copy);
void host_archives_restore_begin(void);
void host_archives_restore_end(void);
/* A disc file's archive, converted and parsed into memory the port keeps for
 * good: outside the game's heaps and the state rollback saves, for the
 * port's own drawing (draw.c). NULL if the disc has no such archive. */
struct HSD_Archive;
struct HSD_Archive* host_archive_private(const char* disc_path);

/* draw.c */
/* Draws the port's screens and runs the hud_draw event, over the scene just
 * drawn (gmscene.c) */
void host_hud_draw(void);
/* Presentation-only fighter model tint for ftmaterial.c: blends onto RGBA when
 * a mod tinted `slot` (port * 2 + follower), returning 1. */
int host_fighter_tint(int slot, uint8_t* r, uint8_t* g, uint8_t* b, uint8_t* a, int has_color);

/* input.c */
/* Reads the viewer's controllers and keyboard for the frame event */
void host_viewer_input_update(void);
/* Set while a logic frame runs (gmscene.c): the viewer's input reads as
 * nothing there, since it isn't part of the simulation */
extern int host_in_logic_frame;

/* screen.c */
/* Each displayed frame, before the frame event: the shown screen's frame
 * function, and the port's own requests */
void host_screens_frame(void);
/* session.c: runs a shown screen's frame: offline every displayed frame; a
 * shared one in a session once every player's input for the tick is in. */
struct tgg_screen;
void host_session_screen_frame(const struct tgg_screen* screen);
/* A screen is shown (opened, or back from a match): its frames run again */
void host_session_screen_entered(void);
/* The provider's post and offer_match, while a session is on; -1 without one */
struct StartMeleeData;
int host_session_post(const void* data, int len);
/* Script hot reload (tgg mod dev, mods/src/script.h): once per shown frame,
 * and the reload's error to show, or NULL */
void host_scripts_present(void);
const char* host_scripts_dev_error(void);
int host_session_offer_match(const struct StartMeleeData* data);
int host_session_match_seed(uint32_t* seed);
/* A shared screen's mode ends on every game ("First to 3 stopped (why)"): the
 * shown screen closes at its next frame, and the note shows for a while */
void host_session_stop_mode(const char* name, const char* why);
/* Whether a stop is waiting for the shown screen's next frame */
int host_session_stopping(void);
/* screen.c: the shown screen closes now, instead of any match or selects it asked for */
void host_screen_stop(void);
/* The note to draw this shown frame, or NULL */
const char* host_session_note(void);
/* Another game's state hashes ('h' posts, online.c) */
void host_session_hashes_posted(int from, const uint8_t* data, int len);

/* online.c: playing online through the game's own menus */
typedef struct host_online_pick {
    int known, ckind, color, team, ready;
    char costume[88]; /* an added costume's content id, "" for the character's own */
} host_online_pick;
int host_online(void);
int host_online_me(void);
int host_online_players(void);
int host_online_menu(void);
void host_online_go_vs(void);
/* The host opened shared screen `id` ("<mod id>/<id>"): every game opens it */
void host_online_open(const char* id);
/* Whether the shared screen opening now is the host's, followed */
int host_online_following(void);
struct tgg_screen;
/* screen.c: a declared screen by its "<mod id>/<id>", or NULL */
const struct tgg_screen* host_screen_by_id(const char* id);
int host_online_to_vs(void);
void host_online_css_enter(void);
void host_online_css_exit(void);
int host_online_css(void);
const host_online_pick* host_online_pick_of(int side);
void host_online_post_pick(const host_online_pick* pick);
void host_online_pads(void);
int host_online_offered(void);
int host_online_take_offer(struct StartMeleeData* out);
/* gmvsmelee.c: the match the host offered started */
void host_online_offer_used(void);
/* tgg_match_choose online: the host posts its choice (a stage kind, -1 for
 * backing out); the other games' selects leave when it comes */
/* The host backs out of the character select, and every game's select with it */
void host_online_post_back(void);
/* mncharsel.c: this game's Name Tag on the online character select (Shift JIS,
 * NULL for none), for tgg_session_name */
void host_online_set_tag(const char* sjis);
int host_online_backed(void);
void host_online_post_choice(const struct StartMeleeData* start);
int host_online_chosen(void);
/* The host's choice, once: -1 for backing out; copies chosen rules + stage into `out` */
int host_online_choice(struct StartMeleeData* out);
/* The host offers its match; `vs` (the VS data) then keeps it as offered */
void host_online_offer(const struct StartMeleeData* data, struct StartMeleeData* vs);
void host_online_frame(void);
/* screen.c: closes the shown screen to game mode `mode`; -1 without one */
int host_screens_leave_to(int mode);
/* In hud_draw: the shown screen's draw function, and the main menu's hint */
void host_screens_draw(void);
/* The port's Mods screen (used by the Y shortcut and native Options > Mods entry) */
const struct tgg_screen* host_mods_screen(void);
/* The screen mode's scene (gmscdata.c): the menus' background, under the
 * screen the mods draw */
void host_screen_scene_enter(void* data);
void host_screen_scene_exit(void* data);
/* The screen mode's match: the setup a screen asked for, and its exit */
struct GameModeState;
struct StartMeleeData;
struct MatchExitInfo;
extern struct StartMeleeData host_screen_start;
extern struct MatchExitInfo host_screen_exit;
void host_screen_match_enter(struct GameModeState* state);
/* tgg_match_choose: the mode's character and stage select states */
extern struct CSSData host_choose_css;
extern struct SSSData host_choose_sss;
int host_screen_choosing(void); /* the selects are open for tgg_match_choose */
int host_screen_choosing_shared(void); /* tgg_match_choose from a shared online screen */
void host_screen_leave_to_menu(void); /* leave current match or choose screen back to main menu */
/* mncharsel.c: a character select is shown and its panel `port` is open */
int host_css_panel_open(int port);
void host_choose_css_enter(struct GameModeState* state);
void host_choose_css_exit(struct GameModeState* state);
void host_choose_sss_enter(struct GameModeState* state);
void host_choose_sss_exit(struct GameModeState* state);
/* A mod's screen (tgg_screen_play_match) is entering its match: the mod
 * started it, so online VS mode doesn't offer it again */
int host_screen_match_entering(void);

/* lbCardGame_SaveChanges: a mod holds the saves (tgg_save_hold); the save
 * waits until it lets go */
int host_save_held(void);
/* Each logic frame: writes the save that waited for a hold, once it can */
void host_saves_frame(void);
/* Stage setup (grCastle_801CD37C, grKongo_801D69B0): whether this match starts
 * the stage state the game carries between matches as a fresh game has it.
 * Yes in a session, with rollback on, under TGG_REPLAY, and while a mod asks
 * (tgg_match_start_fresh); otherwise the game carries it, as on the console. */
int host_match_start_fresh(void);
void host_screen_match_exit(struct GameModeState* state);
/* As VS mode enters a match (gmvsmelee.c): a screen's match in place of the
 * saved rules, once */
void host_screen_match_rules(struct StartMeleeData* start);
/* The main menu's top level is showing (mnmain.c), for its hint */
void host_main_menu_top(void);
/* menu.c: the game's menus as mods change them (tgg/menu.h), for mnmain.c.
 * A mod's entries are selections from HOST_MENU_MOD on. */
#define HOST_MENU_MOD 0x40
struct HSD_JObj;
struct HSD_Text;
int host_menu_on(int kind);
int host_menu_rows(int kind);
int host_menu_sel(int kind, int row);
int host_menu_hidden(int kind, int sel);
int host_menu_position(int kind, int sel);
void host_menu_layout_rows(struct HSD_JObj** slots, int count);
int host_menu_picture_sel(int kind, int sel);
/* mods.c: how the stage select shows stage `stkind` (stage_offered): TGG_STAGE_* */
int host_stage_offered(int stkind);
/* menu.c: darkens a model (a stage icon turned off) */
void host_jobj_dim(struct HSD_JObj* jobj);
/* Shows art (an art id, host_art_image) on every animated texture of a joint and
 * its children in place of the frame the animation picks; 0 for the frame */
void host_jobj_art(struct HSD_JObj* jobj, int art);
void host_menu_picture_shown(struct HSD_JObj* picture, int kind, int sel);
void host_menu_panel(struct HSD_JObj* panel);
/* Each displayed frame, out of simulation code: a menu entry's action */
void host_menu_frame(void);
/* The game's Name Entry keyboard opened for a mod (tgg_menu_keyboard): whether
 * it's shown; it closed with `text` (NULL: backed out), back to `kind`/`sel` */
int host_menu_keyboard_open(void);
void host_menu_keyboard_closed(const char* text);
void host_menu_keyboard_return(int* kind, int* sel);
/* mnname.c: the keyboard opened for a mod closed: the name list leaves next */
void mn_tgg_keyboard_closed(void);
int host_menu_describe_changed(int kind, int sel);
int host_menu_input(int kind, uint32_t buttons);
/* Back from a mod screen opened from a menu entry: the entry, once */
int host_menu_return(int* kind, int* sel);
void host_menu_label(struct HSD_JObj* cursor, int kind, int sel);
int host_menu_description(int kind, int sel, struct HSD_Text* text);
/* draw.c: an ASCII character's SIS glyph and its place on a line */
int host_glyph(int c, float* left, float* advance);

/* mods.c */
/* Loads the mods: reads their manifests and records, converts their
 * archives (cached) and maps them ahead of the vanilla pack, loads their
 * libraries and patches their hooks, registers their files with the disc
 * and runs their init functions. Must run before the game reads the disc. */
void host_mods_load(const TggConvert* ctx);
/* The file the game loads for fighter `kind`'s costume `costume`, whose
 * disc file is `disc_file`: an added costume's for its slot, else the
 * costume_file event's answer; either is the disc's while rollback is on and
 * it changes more than looks. */
const char* host_costume_file(int kind, int costume, const char* disc_file);
/* The file the game loads for the disc file `name` (lbFileGetFullName, a
 * buffer of `cap` bytes), changed in place: a stage, effect or HUD skin from
 * tgg_files_replace, unless rollback is on and it changes more than looks. */
void host_file_name(char* name, size_t cap);
/* Offline-only runtime asset override (Luau tgg.files.hotload): converts
 * `host_path` as `disc_path`, maps its native archives, runs the looks check,
 * routes future loads of `disc_path` to it while offline, and swaps any live
 * matching fighters in-place when in a match (`*live_swapped` = count).
 * Returns 0 on success, or -1 on failure (writing a reason to `err`). */
int host_files_hotload(const char* disc_path, const char* host_path,
                       int* looks_only, int* live_swapped,
                       char* why, size_t why_cap,
                       char* err, size_t err_cap);
/* Clears one offline hotload override (`disc_path`), or all when NULL, and
 * refreshes any matching live fighters in-place. Returns swapped count. */
int host_files_hotload_clear(const char* disc_path);
/* The disc costume filename last requested for `(kind, costume)` via
 * host_costume_file, or NULL if not seen yet. */
const char* host_costume_disc_file(int kind, int costume);
/* Swaps live match fighters whose costume matches `disc_path` (or all live
 * fighters when NULL) in-place without resetting the match or camera. */
int host_hotload_apply_live_fighters(const char* disc_path);
/* Resolves a disc filename ("PlFxOr.dat", "GrPs.dat") against Melee's own
 * costume and stage tables: returns "costume" (writing content id + costume
 * slot), "stage" (writing content id), or NULL for other files. */
const char* host_content_resolve_file(const char* disc_path,
                                      char* id_out, size_t id_cap,
                                      int* costume_out);

/* state.c */
/* A saved copy of the simulation's state (state.c lists what it holds). */
typedef struct HostState HostState;
HostState* host_state_new(void);
void host_state_save(HostState* state);
void host_state_restore(const HostState* state);
/* The bytes the last save copied. */
size_t host_state_bytes(const HostState* state);

/* Snapshots (snapshot.c, tgg_snapshot_*): what host_state_save saves, ARAM too,
 * in 4 KB pages shared with `like` (the newest live snapshot) where they
 * match. Taken and put between logic frames, with nothing in flight. */
typedef struct HostSnapshot HostSnapshot;
HostSnapshot* host_snapshot_take(const HostSnapshot* like);
void host_snapshot_put(const HostSnapshot* s);
void host_snapshot_drop(HostSnapshot* s);
size_t host_snapshot_new_bytes(const HostSnapshot* s);
size_t host_snapshot_alive_bytes(void);
/* snapshot.c: at a boundary between logic frames (rollback.c, and each
 * displayed frame while paused), the saves and the load asked for */
void host_snapshots_boundary(void);
/* A match's setup starts (boot.c): snapshots of the last one no longer load */
void host_snapshots_match_setup(void);
/* rollback.c: a snapshot was loaded; no frame before it can be run again */
void host_rollback_loaded(void);
/* rollback.c: keep (true) and put back (false) what a restore mustn't touch */
void host_live_keep(bool begin);
/* rollback.c, from the scene loop before each displayed frame's logic
 * frames: tgg_fast_forward's frames, drawn and not shown */
void host_fast_forward(void (*frame_fn)(void), void (*draw_fn)(void), int (*leaving)(void));
/* A host variable saved and restored with the state. */
void host_state_add_extra(void* ptr, size_t len);
/* The game's .data and .bss, between game_begin.c's and game_end.c's
 * markers: up to 3 ranges in `ptr` and `len`, the first the data. Returns
 * how many. */
int host_state_game_ranges(uint8_t* ptr[3], size_t len[3]);
/* Calls fn for each region of the state but the archive copies. */
void host_state_each_fixed(void (*fn)(uint8_t* ptr, size_t len, void* user), void* user);
/* The checksum's parts, hashed apart so a mismatch can name one. */
enum { HOST_SUM_FRAME, HOST_SUM_RNG, HOST_SUM_FIGHTERS, HOST_SUM_ITEMS, HOST_SUM_MODS,
       HOST_SUM_PARTS };
extern const char* const host_sum_names[HOST_SUM_PARTS];
/* A checksum of the live simulation; skip_id leaves out one mod's TGG_STATE. */
void host_state_checksum(uint64_t out[HOST_SUM_PARTS], const char* skip_id);
/* The checksum's mod state part apart by mod: each mod's id (the first
 * `id_len` characters of a region name) and the hash of its TGG_STATE
 * variables, in the order they're registered. Returns how many, at most
 * `max`. */
int host_state_checksum_by_mod(const char* id[], size_t id_len[], uint64_t sum[], int max);

/* synctest.c */
/* Runs one logic frame of the simulation. Under TGG_SYNCTEST=1, in a
 * match, it saves the game's state, runs the frame, restores the state,
 * runs it again as a re-run frame, and compares the two. */
void host_sim_step(void (*step)(void));
/* Whether TGG_SYNCTEST=1 is set. */
bool host_synctest_enabled(void);
/* Prints the synctest summary, if it ran. */
void host_synctest_report(void);

/* boot.c */
struct StartMeleeData;
/* Reads TGG_BOOT_MATCH, if set, into the boot match; after the mods' init,
 * so it wins over theirs. */
void host_boot_match_env(void);
/* Sets the boot match (tgg_boot_match is this from a mod); `by` names who
 * asked, for the log. Only before the game starts. */
void host_boot_match_set(const struct StartMeleeData* data, const char* by);
/* The match to boot into, or NULL: the boot and memory card scenes and VS
 * mode ask. */
const struct StartMeleeData* host_boot_match(void);
/* The game mode tgg_boot_mode asked for (a GameModeKind), or -1: the boot
 * and memory card scenes ask. */
int host_boot_mode(void);
/* As VS mode enters a match: the boot match in place of the menus' setup
 * and the saved rules, once. */
void host_boot_rules(struct StartMeleeData* start);
/* The TGG_VS_* rules, for matches started from the menus and TGG_BOOT_MATCH. */
void host_vs_rules(struct StartMeleeData* start);
/* As a match's setup (fn_8016E730) starts, before the stage and the players
 * draw from the RNG: the replay check's seed, then the match_setup event. */
void host_match_setup(struct StartMeleeData* data);
/* A match's setup from the bytes the console holds it as (0x138, big-endian,
 * bitfields most significant bit first: a Slippi replay's Game Info block),
 * every field they hold; the rest as gm_SetupRulesDefaults sets them. */
void host_match_from_console(struct StartMeleeData* data, const void* console);
/* The reverse: the setup as the console's bytes, callbacks and pointers zero. */
void host_match_to_console(const struct StartMeleeData* data, void* console);

/* control.c */
/* The scene loop asks before it waits for the pad queue: -1 to run as
 * usual, else the number of logic frames to run now (tgg_pause, tgg_step). */
int host_frame_control(void);

/* pads.c */
/* Reads the controllers for a logic frame (lb_800198E0), then the replay
 * check's inputs and the pad_read event. */
void host_pads_read(void);
/* The controller queue the poll alarm fills, which a rollback leaves as it
 * is: saved before a restore and put back after. */
#define HOST_PAD_QUEUE_MAX 8
typedef struct HostPadQueue {
    uint8_t qread, qwrite, qcount, reset;
    uint8_t data[HOST_PAD_QUEUE_MAX * 4 * 16];
} HostPadQueue;
void host_pads_queue_save(HostPadQueue* queue);
void host_pads_queue_load(const HostPadQueue* queue);

/* rollback.c */
/* Runs one logic frame of the scene loop (gmscene.c): the frame boundary,
 * the advance event, a rollback a mod asked for, then the frame, saving the
 * state first in a match that started with rollback on. `draw` draws the scene without
 * showing it, after each re-run frame. Returns 0 when the frame is held
 * (it didn't run). `leaving` says whether the scene ends after the frame
 * that just ran. */
int host_logic_frame(void (*frame)(void), void (*draw)(void), int (*leaving)(void));
bool host_rollback_enabled(void);
/* How many matches have started (mods/src/events.c) */
unsigned host_match_number(void);
/* The newest frame whose result is final (INT_MAX when rollback is off). */
int host_rollback_final_frame(void);
/* A re-run's controller reports, or NULL in a first run; a first run records
 * the reports it read. */
struct PADStatus;
const struct PADStatus* host_rollback_rerun_report(void);
void host_rollback_record_report(const struct PADStatus* report);
/* TGG_ROLLBACK_TEST=<n>,guess, in a frame's first run: each port plays the
 * frame before's input, and the re-runs the real one. */
bool host_rollback_guessing(void);
/* Around drawing the scene (gmscene.c). The game draws again on a displayed
 * frame that ran no logic frame (one a mod held), and its drawing writes
 * state the simulation reads (a fighter's on-screen flag): under rollback
 * those writes are undone, so a held frame changes nothing two machines
 * could disagree on. */
void host_draw_begin(void);
void host_draw_end(void);
/* Prints the rollback summary, if rollback is on. */
void host_rollback_report(void);

/* replay.c */
/* TGG_REPLAY=<file.slp>: plays a Slippi replay's match and compares each
 * frame with the console's (replay.c has the details). Reads the replay and
 * sets the boot match, unless TGG_REPLAY_CHECK_ONLY=1 leaves the playback to
 * a mod; must run before the game boots. */
bool host_replay_open(void);
bool host_replay_enabled(void);
/* Under rollback: the match's frames up to `final` (tgg_frame) won't be run
 * again, so their comparisons count, and the check ends once the replay's
 * last frame does. */
void host_replay_commit(int final);
/* As a VS match is set up: sets the RNG seed the replay's match started
 * with, before the stage and players draw from it. */
void host_replay_match_setup(void);
/* After the game reads its controllers: compares the RNG seed and sets it
 * and the replay's inputs (only compares it, checking only). */
void host_replay_pad(void);
/* After a logic frame: compares the fighters with the replay. */
void host_replay_frame_end(void);

/* dol.c */
/* Copies what the game keeps in its executable (the fonts) from the disc's
 * main.dol. */
bool host_dol_load(void);

/* input_script.c */
/* Reads $TGG_INPUT_SCRIPT, if set, and drives port 1 from it each frame. */
void host_input_script_open(void);
void host_input_script_frame(unsigned frame);
void host_run_controls_frame(unsigned frame);

/* main.c */
/* Whether TGG_HEADLESS=1: no window and no GPU device. */
bool host_headless(void);
/* The game is exiting: the quit event, as presentation even when the game
 * leaves from inside a logic frame (a replay's end, TGG_EXIT_FRAME), then the
 * sockets mods left open are closed. */
void host_quit(void);
/* companion.c: two-way loopback TCP bridge to tgg-studio (TGG_COMPANION) */
void host_companion_init(void);
void host_companion_frame(void);
bool host_companion_quit_requested(void);
void host_companion_restarting(void);
void host_companion_close(void);
/* The port's functions for script mods (script_api.cpp) */
void host_script_api_init(void);
/* registry.c: `--registry-check`, 0 when the registries read the game's own
 * tables and counts */
int host_registry_check(void);
/* registry.c: mods' added fighters numbered and their bases checked, after the
 * load order and before mod code loads (a mod whose fighters don't make sense
 * is refused); then the longer tables, before the first scene */
void host_registry_resolve(void);
void host_registry_build(void);
/* registry.c: a PNG as a game texture (RGBA8), outside the game's heaps, at most
 * 1024 on a side, or NULL with a line saying why */
struct HSD_ImageDesc* host_png_image(const char* path);
/* draw.c: a PNG from mod `mod`'s assets/ folder, kept, or NULL (tgg_image_asset) */
const struct tgg_image* host_image_asset(int mod, const char* name);
/* screen.c: the mod whose screen is drawing, or -1 */
int host_screen_drawing_mod(void);
/* How many more shapes the mod drawing now may draw this frame (tgg/draw.h, TGG_DRAW_MAX_SHAPES) */
int host_draw_shapes_left(void);
/* An added fighter's attributes over its copy of its base's (ftCo_DatAttrs) */
void host_registry_attrs(int kind, void* attrs);
/* TGG_CLONE_SWAP: the fighter kind a player gets instead of `kind` */
int host_registry_swap(int slot, int kind);
/* TGG_CLONE_SWAP: the character a player gets instead of `ckind` */
int host_registry_swap_character(int slot, int ckind);
/* The character a content id names, or -1 */
int host_registry_character(const char* id);
/* An added character's menu art (CH_ART, melee/kind_table.h): its id, 0 for none, and the
 * texture for an id, NULL for none */
int host_art_id(int what, int ckind);
struct HSD_ImageDesc* host_art_image(int id);
/* registry.c: added costumes (mods' "costumes", tgg_costume_add). Manifests'
 * are added while mods start, before TGG_INIT; the build after it gives each
 * fighter with added costumes a longer costume list. */
void host_costumes_add_manifests(void);
/* tgg_costume_add: 0, or -1 with a line saying why */
int host_costume_add(int mod, const char* id, const char* fighter, const char* file, int like,
                     const char* portrait, const char* stock_icon);
void host_costumes_build(void);
/* saves.c: added fighters' records (content-saves.json), read once mods have
 * started and written when the game writes the card */
void host_saves_build(void);
void host_saves_write(void);
/* The character select: how many added costumes a character has; a player's
 * pick of its `index`th (or none, for -1), which gives the like costume (or -1);
 * the index a player picked, if it's on this character and like costume, or -1;
 * forgetting every pick */
int host_costume_count(int ckind);
int host_costume_pick(int player, int ckind, int index);
int host_costume_picked(int player, int ckind, int like);
/* The index among a character's added costumes of the one with content id
 * `id`, or -1 (another game's pick, online) */
int host_costume_index(int ckind, const char* id);
void host_costume_clear(void);
/* The game: the costume list slot a player's fighter loads (its pick's, else
 * `costume`); the slots past a fighter's own; the like costume of a slot; an
 * added slot's file on the disc (else NULL) */
int host_costume_slot(int player, int kind, int costume);
int host_costume_extra(int kind);
int host_costume_like(int kind, int slot);
const char* host_costume_added_file(int kind, int slot);
/* The character (CharacterKind) a fighter (FighterKind) is on the select */
int host_registry_character_of(int kind);
/* Nonzero while the player_spawn event runs: the stage is loaded, the match
 * not started (host/bridge.c) */
extern int host_spawning_players;
/* items.c: item handles, numbered as the game makes items, from 1 each match.
 * The int32_t is a tgg_item. */
struct HSD_GObj;
void host_items_match_setup(void);
void host_item_made(struct HSD_GObj* gobj);
int32_t host_item_of(struct HSD_GObj* gobj);
struct HSD_GObj* host_item_gobj(int32_t item);
/* Art (CH_ART): an added costume's, else its character's; and a player's,
 * from their pick */
int host_costume_art(int what, int ckind, int index);
int host_art_player(int what, int player, int ckind);
/* registry.c: added stages (mods' "stages", TGG_STAGE). Numbered with the
 * fighters, before mod code loads; their files and songs are added while mods
 * start, and their tables built once every TGG_INIT has run (a TGG_STAGE's data
 * may be filled in there). */
void host_stages_add_files(void);
/* mods.c: tgg_files_add for a file the simulation reads (an added stage's):
 * its contents enter the mod-set id */
int host_files_add_gameplay(const char* host_path, const char* like, char* out, int cap);
void host_stages_build(void);
/* The stage select: how many stages mods add; the `i`th one's StKind, the
 * vanilla StKind it behaves as, and whether it's in the random pool */
int host_stages_added(void);
int host_stage_added_kind(int i);
int host_stage_added_code(int i);
int host_stage_added_random(int i);
/* An added stage's art as an art id for a texture object's tgg_art (0 for none) */
enum { HOST_STAGE_ART_ICON, HOST_STAGE_ART_NAME };
int host_stage_art(int what, int stkind);
/* Its song, for the alternate track or not, or -1 for the one its file names;
 * and an added song's file on the disc (lbaudio_ax.c), or NULL */
int host_stage_song(int stkind, int alt);
const char* host_song_file(int song);
/* The stage select's page line, drawn over it while there's more than one
 * page (draw.c); 0 pages when the select closes */
void host_sss_pages(int page, int pages);

/* net.c */
/* Closes every socket mods opened (tgg/net.h). */
void host_net_close_all(void);

/* host/gfx (in-tree Rust GX frontend + SDL3 GPU renderer) */
void tgg_gfx_init(void* sdl_window, bool headless, bool allow_cpu);
void tgg_gfx_begin_frame(void);
void tgg_gfx_set_unshown(bool unshown);
void tgg_gfx_end_frame(bool shown);
void tgg_gfx_shutdown(void);

/* Native-resolution 2D UI batcher backing tgg/draw.h (host/gfx/src/ui2d.rs) */
void tgg_gfx_ui2d_bounds(float* out_left, float* out_right);
void tgg_gfx_ui2d_begin(float* out_left, float* out_right);
void tgg_gfx_ui2d_end(void);
void tgg_gfx_ui2d_clip(bool enabled, float x, float y, float w, float h);
void tgg_gfx_ui2d_tri(float x0, float y0, float x1, float y1, float x2, float y2,
                      uint8_t r, uint8_t g, uint8_t b, uint8_t a);
void tgg_gfx_ui2d_circle(float cx, float cy, float radius,
                         uint8_t r, uint8_t g, uint8_t b, uint8_t a);
void tgg_gfx_ui2d_circle_outline(float cx, float cy, float radius, float width,
                                 uint8_t r, uint8_t g, uint8_t b, uint8_t a);
void tgg_gfx_ui2d_glyph(int glyph_idx, const void* atlas_base, int glyph_count,
                        float x, float y, float w, float h,
                        uint8_t r, uint8_t g, uint8_t b, uint8_t a);
void tgg_gfx_ui2d_image(const void* data, uint16_t tex_w, uint16_t tex_h, uint32_t gx_fmt,
                        const void* tlut_data, uint32_t tlut_fmt, uint16_t tlut_entries,
                        float x, float y, float w, float h,
                        uint8_t r, uint8_t g, uint8_t b, uint8_t a);

/* sdk/vi.c */
struct SDL_Window;
void host_sdl_init(bool headless, bool start_fullscreen);
void host_sdl_shutdown(void);
struct SDL_Window* host_window(void);
/* sdk/pad.c */
void host_pad_init(bool headless);
void host_pad_event(const void* sdl_event);
void host_pad_shutdown(void);
/* Starts the first frame; VIWaitForRetrace ends each frame and starts the
 * next. */
void host_vi_begin(void);
/* Marks the upcoming draw_fn() as an unshown rollback / catch-up / fast-forward
 * pass so the GX renderer skips recording draws and EFB copies. */
void host_vi_begin_unshown(void);
/* Ends an unshown draw_fn() pass and re-enables recording while preserving any
 * ops already queued for the upcoming displayed frame (such as the previous
 * displayed frame's GXCopyDisp clear). */
void host_vi_flush_unshown(void);
/* Whether TGG_UNPACED=1: frames run as fast as they go. */
int host_unpaced(void);
/* Prints the TGG_FRAME_STATS summary so far, if any. */
void host_frame_stats_report(void);
/* Under TGG_POISON_ALLOC=1, stops the game when a fighter holds a damage
 * source the game never set (host/bridge.c). */
void host_check_fighters(void);

/* The limits on what a mod writes into the game, past which the game's own checks stop it
 * (a position past 50000 asserts in the camera): v within -limit to limit, NaN as 0 */
#define HOST_POSITION_LIMIT 10000.0f /* stage units, far past every blast zone */
#define HOST_SPEED_LIMIT 1000.0f     /* stage units a frame */
static inline float host_clamp(float v, float limit)
{
    return v != v ? 0.0f : v < -limit ? -limit : v > limit ? limit : v;
}

#endif
