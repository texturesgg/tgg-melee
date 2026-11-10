/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * tgg-melee events: named points in the game where it calls into mods. A mod
 * subscribes with a record, type-checked against the event:
 *
 *     static void on_damage(Fighter_GObj* gobj, tgg_damage* dmg)
 *     {
 *         dmg->amount *= 1.5f;
 *     }
 *     TGG_ON(fighter_damage, on_damage);
 *
 * Subscribers run in mod load order, which puts a mod after the mods it
 * depends on. Subscriptions are fixed when the mods load.
 *
 * SIM events run inside the logic tick, and again when the port re-runs
 * frames after a rollback: they're part of the simulation, so a subscriber
 * keeps its state in game memory or TGG_STATE and draws randomness from the
 * game's RNG. PRESENT events run once per displayed frame and never while
 * frames are re-run, so a mod that only logs or draws uses them and never
 * thinks about rollback.
 *
 * Docs: https://textures.gg/docs/mods/latest/events
 *
 * A const pointer parameter is for reading. A pointer to a tgg_* struct may
 * be changed, and each subscriber sees the previous one's change.
 */
#ifndef TGG_EVENTS_H
#define TGG_EVENTS_H

#include "tgg/mod.h"

#ifdef __cplusplus
extern "C" {
#endif

/* As the game declares them (sysdolphin/baselib/forward.h, melee/ft/forward.h,
 * melee/mn/forward.h). */
typedef struct HSD_GObj HSD_GObj;
typedef struct HSD_GObj Fighter_GObj;
typedef struct StartMeleeData StartMeleeData;
/* As the game declares them (sysdolphin/baselib/forward.h, dolphin/pad.h). */
typedef struct HSD_PadStatus HSD_PadStatus;
typedef struct PADStatus PADStatus;

/**
 * Damage being added to a fighter's percent, as the fighter_damage event
 * passes it (to change) and the fighter_damaged event (to read).
 * See https://textures.gg/docs/mods/latest/events#fighter_damage
 */
typedef struct tgg_damage {
    /** The percent to add. In fighter_damage, set it to change the percent
     * added; 0 cancels it. Knockback is not affected. */
    float amount;
    /** The object whose hit dealt it (a fighter, an item, a stage hazard), or
     * NULL for damage that isn't a hit, such as a timed effect's. */
    HSD_GObj* source;
} tgg_damage;

/**
 * A fighter's control stick and C-stick this frame, as the game read them from
 * the controller (or a computer player), each axis -1 to 1. In fighter_input,
 * change the fields and the fighter acts on your values. UCF's cardinal
 * snapping is done here.
 * See https://textures.gg/docs/mods/latest/events#fighter_input
 */
typedef struct tgg_input {
    /** The control stick, -1 to 1 on each axis. */
    float stick_x, stick_y;
    /** The C-stick, -1 to 1 on each axis. */
    float cstick_x, cstick_y;
} tgg_input;

/**
 * A tilt turn that hasn't turned yet, checked for a dashback, as the
 * fighter_turn event passes it.
 * See https://textures.gg/docs/mods/latest/events#fighter_turn
 */
typedef struct tgg_turn {
    /** Nonzero makes it a smash turn: the fighter turns now and dashes back if
     * its stick still points the new way. */
    int smash;
} tgg_turn;

/**
 * Which of the game's own input checks a fighter_check event is about. Each is
 * a yes or no the game decides from the stick and a timing window; a mod may
 * overrule it by changing tgg_check::pass. What `pass` means depends on the
 * kind.
 * See https://textures.gg/docs/mods/latest/events#fighter_check
 */
typedef enum tgg_check_kind {
    /** In hitlag, a stick past the SDI magnitude moves the fighter if it moved
     * within the SDI window. pass is the window test. */
    TGG_CHECK_SDI,
    /** The same on a shield in hitlag, along the floor, from the x axis alone. */
    TGG_CHECK_SHIELD_SDI,
    /** In tumble, a sideways stick past the threshold ends it if it crossed
     * within the window. pass is the window test. */
    TGG_CHECK_TUMBLE_FALL,
    /** In the crouch's release, the stick no longer held down enough: pass is
     * the stick above the threshold. */
    TGG_CHECK_SQUAT_RELEASE,
    /** Shield held, a stick down drops through a platform: pass is the stick
     * at or below the threshold. */
    TGG_CHECK_PLATFORM_DROP,
} tgg_check_kind;

/**
 * One of the game's input checks, about to be decided, as the fighter_check
 * event passes it.
 * See https://textures.gg/docs/mods/latest/events#fighter_check
 */
typedef struct tgg_check {
    /** Which check this is. */
    tgg_check_kind kind;
    /** What the game decided; a subscriber may change it to overrule the game.
     * Each subscriber sees the previous one's value. */
    int pass;
} tgg_check;

/**
 * Every controller port's input for this logic frame, as the pad_read event
 * passes it: two arrays of four, indexed by port, in the game's own memory.
 * Change what they hold and the frame runs on your values.
 * See https://textures.gg/docs/mods/latest/events#pad_read
 */
typedef struct tgg_pads {
    /** What the frame uses, HSD_PadMasterStatus (sysdolphin/baselib/
     * controller.h): buttons, and sticks and triggers both as raw units and
     * from -1 to 1 (0 to 1 for triggers), already clamped and scaled. After
     * every subscriber the game works `trigger`, `release` and `repeat` out
     * again from `button`, so set `button` and leave those. */
    HSD_PadStatus* status;
    /** The controller reports `status` was made from (PADStatus, dolphin/
     * pad.h): the pad queue entry the game just read, where UCF reads raw
     * sticks. The game doesn't process it again, so set `status` as well,
     * or make it from the report with tgg_pad_process. */
    PADStatus* raw;
} tgg_pads;

/**
 * The next logic frame, about to run, as the advance event passes it.
 * See https://textures.gg/docs/mods/latest/events#advance
 */
typedef struct tgg_advance {
    /** The frame about to run (tgg_frame(): -1 outside a match, or when
     * rollback is off). */
    int frame;
    /** Set it to nonzero to hold the frame: it doesn't run now, the game draws
     * the scene again, and advance comes again for the same frame on the next
     * displayed frame. */
    int hold;
} tgg_advance;

/**
 * A fighter costume the game is about to load, as the costume_file event
 * passes it. See https://textures.gg/docs/mods/latest/events#costume_file
 */
typedef struct tgg_costume_file {
    /** The fighter (FighterKind) and its costume index (0 is the default). */
    int kind;
    int costume;
    /** The disc's file for it: "PlFxOr.dat". */
    const char* disc_file;
    /** The file the game loads: disc_file, or another disc path a subscriber
     * names (one tgg_files_add gave), which has to hold the same roots. Each
     * subscriber sees the previous one's choice. The string must outlive the
     * load. */
    const char* file;
} tgg_costume_file;

/**
 * A stage the stage select would show, as the stage_offered event passes it.
 * See https://textures.gg/docs/mods/latest/events#stage_offered
 */
enum {
    /** Shown, and the player can pick it: what the game does. */
    TGG_STAGE_ON = 0,
    /** Shown dimmed, where the game puts it, and it can't be picked. */
    TGG_STAGE_OFF = 1,
    /** Not shown. */
    TGG_STAGE_HIDDEN = 2,
};

typedef struct tgg_stage_offered {
    /** The stage (StageKind, melee/gr/forward.h): 31 is Battlefield. */
    int stkind;
    /** TGG_STAGE_ON, TGG_STAGE_OFF or TGG_STAGE_HIDDEN. A subscriber may change
     * it; each sees the previous one's. */
    int state;
} tgg_stage_offered;

/** Every event: its phase, name, parameters and arguments, for the port's
 * emitters and checks. The events are documented on their tgg_event_<name>_fn
 * types and in the docs.
 * See https://textures.gg/docs/mods/latest/events#every-event */
#define TGG_EVENT_LIST(X)                                                      \
    /* Each logic frame, before the game's objects run, in every scene. */    \
    X(SIM, tick, (void), ())                                                   \
    /* Each logic frame, after the game's objects ran, in every scene. */     \
    X(SIM, tick_end, (void), ())                                               \
    /* Once per displayed frame, before the next one starts. */               \
    X(PRESENT, frame, (void), ())                                              \
    /* Before each logic frame runs, in every scene, outside the simulation:  \
     * the frame may be held, and earlier frames rolled back. */              \
    X(PRESENT, advance, (tgg_advance* adv), (adv))                             \
    /* The game is about to exit. */                                          \
    X(PRESENT, quit, (void), ())                                               \
    /* Each displayed frame, after the scene is drawn: draw over it with      \
     * tgg/draw.h, in every scene. */                                          \
    X(PRESENT, hud_draw, (void), ())                                           \
    /* Each displayed frame on a character select, after hud_draw: for each   \
     * open player panel, its name strip to draw on. */                        \
    X(PRESENT, css_panel_draw, (int port, float x, float y, float w, float h), \
      (port, x, y, w, h))                                                      \
    /* A snapshot was loaded (tgg/snapshot.h): the simulation jumped. */      \
    X(PRESENT, state_loaded, (void), ())                                       \
    /* A match's setup starts, before the stage and the players draw from    \
     * the RNG. */                                                             \
    X(SIM, match_setup, (const StartMeleeData* data), (data))                  \
    /* A match (any mode) is set up, before its first frame. */               \
    X(SIM, match_start, (const StartMeleeData* data), (data))                  \
    /* A match scene is leaving, after GAME! or a quit. */                    \
    X(SIM, match_end, (void), ())                                              \
    /* The game read its controllers for this logic frame, in any scene:     \
     * each port's input may be replaced before anything acts on it. */       \
    X(SIM, pad_read, (tgg_pads* pads), (pads))                                 \
    /* A fighter appears: at the start of a match, and after each KO. */      \
    X(SIM, fighter_spawn, (Fighter_GObj* gobj), (gobj))                        \
    /* A fighter's input was read this frame and is about to be acted on:    \
     * its sticks may be changed, and each subscriber sees the previous one's \
     * change. The fighter's state and input timers are already set. */      \
    X(SIM, fighter_input, (Fighter_GObj* gobj, tgg_input* input), (gobj, input)) \
    /* After a fighter's update each frame. */                                \
    X(SIM, fighter_update, (Fighter_GObj* gobj), (gobj))                       \
    /* A fighter in a tilt turn that hasn't turned yet checks its input: its  \
     * facing is already the direction it is turning to, and the turn state   \
     * and animation are as the game left them this frame. */                 \
    X(SIM, fighter_turn, (Fighter_GObj* gobj, tgg_turn* turn), (gobj, turn))   \
    /* The game is about to decide one of its input checks (tgg_check_kind), at \
     * the point it does so: its earlier conditions have held, its fighter's   \
     * input and timers are as the game sees them. */                          \
    X(SIM, fighter_check, (Fighter_GObj* gobj, tgg_check* check), (gobj, check)) \
    /* Before damage is added to a fighter's percent. Changing the amount     \
     * changes the percent added; knockback still comes from the hit. Damage  \
     * the game ignores (while the fighter can't take it) isn't reported. */  \
    X(SIM, fighter_damage, (Fighter_GObj* gobj, tgg_damage* dmg), (gobj, dmg))  \
    /* After that damage was added, with what was added. */                    \
    X(SIM, fighter_damaged, (Fighter_GObj* gobj, const tgg_damage* dmg), (gobj, dmg)) \
    /* A fighter costume is about to load from the disc: another file may be \
     * named in its place. */                                                 \
    X(PRESENT, costume_file, (tgg_costume_file* costume), (costume)) \
    /* The stage select opens: each stage is offered, and may be refused. */   \
    X(PRESENT, stage_offered, (tgg_stage_offered* stage), (stage))

/*
 * One documented type per event: what TGG_ON checks a subscriber against, in
 * the order of TGG_EVENT_LIST (which checks that they match). A subscriber is
 * a function of the type. SIM events run again when frames are re-run; PRESENT
 * events don't.
 */

/** Event `tick` (SIM): each logic frame, before the game's objects run, in
 * every scene, menus included. Check tgg_in_match() if you only care about
 * matches. See https://textures.gg/docs/mods/latest/events#tick */
typedef void tgg_event_tick_fn(void);

/** Event `tick_end` (SIM): each logic frame, after the game's objects ran, in
 * every scene: the pair of `tick`. A frame runs pad_read, tick, the game's
 * objects, then tick_end. It runs while the match is on the game's own pause
 * screen (the objects ran paused; gm_GetDbPauseFlag(1) is nonzero), and not
 * while tgg_pause holds the simulation, when no logic frame runs at all.
 * Synctest runs each frame from tick to tick_end twice, from the input
 * pad_read left. See https://textures.gg/docs/mods/latest/events#tick_end */
typedef void tgg_event_tick_end_fn(void);

/** Event `frame` (PRESENT): once per displayed frame, before the next one
 * starts. It never runs during a re-run, so it's the place for logging, timing
 * and anything that must happen once. See https://textures.gg/docs/mods/latest/events#frame */
typedef void tgg_event_frame_fn(void);

/** Event `advance` (PRESENT): before each logic frame runs, in every scene,
 * once per frame and never during a re-run. Nothing a subscriber does here is
 * part of the simulation. Set `adv->hold` to keep the frame from running
 * until the next displayed frame; call tgg_rollback (tgg/rollback.h) to run
 * earlier frames again first. Netplay reads the network here. With the game
 * running behind, several logic frames run per displayed frame, each with its
 * own advance. See https://textures.gg/docs/mods/latest/events#advance */
typedef void tgg_event_advance_fn(tgg_advance* adv);

/** Event `quit` (PRESENT): the game is about to exit (the window closed, the
 * replay check or TGG_EXIT_FRAME ended the run). The last chance to save or
 * say goodbye; keep it short. Not called on a crash.
 * See https://textures.gg/docs/mods/latest/events#quit */
typedef void tgg_event_quit_fn(void);

/** Event `hud_draw` (PRESENT): each displayed frame, after the scene is drawn
 * and before it is shown, in every scene. The tgg/draw.h calls work here:
 * rectangles, text in the game's font and the game's images, in the 640x480
 * screen. Subscribers draw in load order, so a later mod draws over an
 * earlier one. Nothing drawn is part of the game's state.
 * See https://textures.gg/docs/mods/latest/drawing */
typedef void tgg_event_hud_draw_fn(void);

/** Event `css_panel_draw` (PRESENT): each displayed frame on a character
 * select, after hud_draw, once for each open player panel (`port` 0 to 3):
 * the strip at the bottom of the panel where a name tag shows, at (x, y),
 * `w` by `h`, in the 640x480 screen. Draw there with tgg/draw.h: a
 * player's name, their ping. Nothing drawn is part of the game's state.
 * See https://textures.gg/docs/mods/latest/events#css_panel_draw */
typedef void tgg_event_css_panel_draw_fn(int port, float x, float y, float w, float h);

/** Event `state_loaded` (PRESENT): a snapshot was loaded (tgg/snapshot.h), at
 * the boundary before the next logic frame, which runs from it. For
 * presentation code that counts or records things: a trainer's rate, a
 * replay recorder, which should stop recording the match (its replay can't
 * play back past a jump).
 * See https://textures.gg/docs/mods/latest/events#state_loaded */
typedef void tgg_event_state_loaded_fn(void);

/** Event `match_setup` (SIM): a match's setup starts (the matches match_start
 * reports), before the stage and the players draw from the game's RNG. Set
 * the seed the match starts from here (`*HSD_RandSeedPtr`, sysdolphin/
 * baselib/random.h), as a replay or netplay must. `data` is the setup the match is made from,
 * to read: a mod chooses a match with tgg_boot_match. tgg_in_match() is
 * still 0.
 * See https://textures.gg/docs/mods/latest/events#match_setup */
typedef void tgg_event_match_setup_fn(const StartMeleeData* data);

/** Event `match_start` (SIM): a match of any mode is set up, before its first
 * frame. `data` is the match's setup (rules, stage, players). Reset your
 * per-match state here. See https://textures.gg/docs/mods/latest/events#match_start */
typedef void tgg_event_match_start_fn(const StartMeleeData* data);

/** Event `match_end` (SIM): a match scene is leaving, after GAME! or a quit.
 * tgg_in_match() is still nonzero while it runs. See https://textures.gg/docs/mods/latest/events#match_end */
typedef void tgg_event_match_end_fn(void);

/** Event `pad_read` (SIM): each logic frame, in every scene, right after the
 * game reads its controllers and before anything acts on them. `pads` points
 * at every port's state: change it and the frame runs on your input (a
 * recording, a remote player's). After every subscriber the game works out
 * `trigger`, `release` and `repeat` again from `button`. It is part of the
 * simulation and runs again for each frame a rollback re-runs, so keep what a
 * subscriber counts in TGG_STATE. See https://textures.gg/docs/mods/latest/events#pad_read */
typedef void tgg_event_pad_read_fn(tgg_pads* pads);

/** Event `fighter_spawn` (SIM): a fighter appears, at the start of a match and
 * after each KO. See https://textures.gg/docs/mods/latest/events#fighter_spawn */
typedef void tgg_event_fighter_spawn_fn(Fighter_GObj* gobj);

/** Event `fighter_input` (SIM): a fighter's input was read this frame and is
 * about to be acted on. Change `input` and the fighter acts on your values;
 * each subscriber sees the previous one's change. Its state and input timers
 * are already set. This changes how the game plays, so every code mod counts
 * for netplay. See https://textures.gg/docs/mods/latest/events#fighter_input */
typedef void tgg_event_fighter_input_fn(Fighter_GObj* gobj, tgg_input* input);

/** Event `fighter_update` (SIM): after a fighter's update each frame.
 * See https://textures.gg/docs/mods/latest/events#fighter_update */
typedef void tgg_event_fighter_update_fn(Fighter_GObj* gobj);

/** Event `fighter_turn` (SIM): a fighter in a tilt turn that hasn't turned yet
 * checks its input. Its facing is already the direction it is turning to. Set
 * `turn->smash` to nonzero to make it a smash turn. See https://textures.gg/docs/mods/latest/events#fighter_turn */
typedef void tgg_event_fighter_turn_fn(Fighter_GObj* gobj, tgg_turn* turn);

/** Event `fighter_check` (SIM): the game is about to decide one of its input
 * checks (`check->kind`), at the point it does so, after its other conditions
 * held. Change `check->pass` to overrule it. See https://textures.gg/docs/mods/latest/events#fighter_check */
typedef void tgg_event_fighter_check_fn(Fighter_GObj* gobj, tgg_check* check);

/** Event `fighter_damage` (SIM): before damage is added to a fighter's percent.
 * Change `dmg->amount` to change the percent added, or set it to 0 to cancel
 * it. Knockback still comes from the hit. Damage the fighter can't take isn't
 * reported. See https://textures.gg/docs/mods/latest/events#fighter_damage */
typedef void tgg_event_fighter_damage_fn(Fighter_GObj* gobj, tgg_damage* dmg);

/** Event `fighter_damaged` (SIM): after that damage was added, with what was
 * added (read only). See https://textures.gg/docs/mods/latest/events#fighter_damaged */
typedef void tgg_event_fighter_damaged_fn(Fighter_GObj* gobj, const tgg_damage* dmg);

/** Event `costume_file` (PRESENT): a fighter costume is about to load, before
 * a match or when a fighter is picked. Name another file in `costume->file`
 * to load it instead, such as a skin added with tgg_files_add. While
 * rollback is on (netplay) the game only takes a file that changes nothing
 * but looks (tgg_file_looks_only); for any other it loads the disc's and
 * logs why, so a skin never changes who a player can play. The game keeps a
 * loaded costume until the scene changes.
 * See https://textures.gg/docs/mods/latest/events#costume_file */
typedef void tgg_event_costume_file_fn(tgg_costume_file* costume);

/** Event `stage_offered` (PRESENT): the stage select opens (VS and the
 * other multiplayer modes), and asks about each stage it would show. A
 * subscriber may turn a stage off (shown dimmed in its place, and it can't be
 * picked) or hide it. Stages the player hasn't unlocked aren't asked
 * about. Random picks follow the game's Random Stage Switch, not this.
 * See https://textures.gg/docs/mods/latest/events#stage_offered */
typedef void tgg_event_stage_offered_fn(tgg_stage_offered* stage);

#define TGG_EVENT_TYPE_(phase, name, params, args)                              \
    _Static_assert(__builtin_types_compatible_p(tgg_event_##name##_fn, void params), \
        "tgg_event_" #name "_fn doesn't match TGG_EVENT_LIST");
TGG_EVENT_LIST(TGG_EVENT_TYPE_)
#undef TGG_EVENT_TYPE_

/**
 * Subscribes `fn` to the event named `event` (`tick`, `fighter_damage`, ...).
 * The compiler checks `fn` against the event's type, tgg_event_<event>_fn.
 *
 * Subscribers run in mod load order, and each sees the previous one's changes
 * to a tgg_* struct. A const pointer is for reading. SIM events run inside the
 * logic tick and again after a rollback, so keep state in game memory or
 * TGG_STATE; PRESENT events run once per displayed frame and never during a
 * re-run. Subscriptions are fixed when the mod loads. A subscriber that
 * changes the game counts like any code mod toward the mod-set id players
 * compare for netplay.
 *
 * @code
 * static void on_damage(Fighter_GObj* gobj, tgg_damage* dmg)
 * {
 *     dmg->amount *= 1.5f;
 * }
 * TGG_ON(fighter_damage, on_damage);
 * @endcode
 *
 * See https://textures.gg/docs/mods/latest/events
 */
#define TGG_ON(event, fn)                                                      \
    _Static_assert(__builtin_types_compatible_p(__typeof__(&(fn)),             \
        tgg_event_##event##_fn*), "TGG_ON: " #fn " must have the type of the " \
        #event " event");                                                      \
    TGG_RECORD_(TGG_KIND_EVENT, #event, fn)

/**
 * Nonzero from the match_start event until the match_end event, so while a
 * match scene is running. Use it in `tick` to skip the menus.
 * See https://textures.gg/docs/mods/latest/events#match_end
 */
int tgg_in_match(void);

/**
 * Makes a port's state from a controller report as the game does when it
 * reads one: the sticks and triggers clamped, the stick directions added to
 * the buttons, the -1 to 1 values worked out. For a mod that has only reports
 * (a remote player's, a recorded controller's): in pad_read, set
 * `pads->raw[port]` and call tgg_pad_process(&pads->status[port],
 * &pads->raw[port]). It leaves `last_button`, `trigger`, `release` and
 * `repeat`, which the game works out after pad_read. A report's `err` counts
 * as in the game's read: PAD_ERR_TRANSFER keeps the port's last state, and
 * any other error (no controller) releases it.
 * See https://textures.gg/docs/mods/latest/events#pad_read
 */
void tgg_pad_process(HSD_PadStatus* status, const PADStatus* raw);

#ifdef __cplusplus
}
#endif

#endif
