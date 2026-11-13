/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * tgg-melee events: named points in the game where it calls into mods. A mod
 * subscribes with a record, type-checked against the event:
 *
 *     static void on_damage(tgg_fighter fighter, tgg_damage* dmg)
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

#include "tgg/fighter.h"
#include "tgg/match.h"
#include "tgg/mod.h"

#ifdef __cplusplus
extern "C" {
#endif


/**
 * Damage being added to a fighter's percent, as the fighter_damage event
 * passes it (to change) and the fighter_damaged event (to read).
 * See https://textures.gg/docs/mods/latest/events#fighter_damage
 */
typedef struct tgg_damage {
    /** The percent to add. In fighter_damage, set it to change the percent
     * added; 0 cancels it. Knockback is not affected. */
    float amount;
    /** The fighter whose hit dealt it, or TGG_NO_FIGHTER for damage from
     * anything else (an item, a stage hazard) or that isn't a hit. */
    tgg_fighter source;
    /** What dealt it: TGG_SOURCE_FIGHTER (then `source` says who),
     * TGG_SOURCE_ITEM, TGG_SOURCE_STAGE, or TGG_SOURCE_NONE for damage that
     * isn't a hit. */
    int source_kind;
} tgg_damage;

/** tgg_damage::source_kind */
enum {
    TGG_SOURCE_NONE = 0,
    TGG_SOURCE_FIGHTER = 1,
    TGG_SOURCE_ITEM = 2,
    TGG_SOURCE_STAGE = 3,
};

/**
 * A landing during an aerial, about to get its landing lag, as the
 * fighter_land event passes it (to read).
 * See https://textures.gg/docs/mods/latest/events#fighter_land
 */
typedef struct tgg_landing {
    /** The aerial it lands from: TGG_ACTION_ATTACK_AIR_N to _LW
     * (tgg/action.h), or a fighter's own (Peach's float attacks). */
    int action;
    /** Nonzero when the aerial's landing lag applies: 0 is an auto-cancel,
     * with nothing to L-cancel. */
    int lag_applies;
    /** Frames since L, R or Z was last pressed. */
    int press_age;
    /** The L-cancel window: the landing lag is halved when press_age is
     * below it (7 frames). */
    int window;
} tgg_landing;

/**
 * Where a player starts the match, as the player_spawn event passes it (to
 * change). See https://textures.gg/docs/mods/latest/events#player_spawn
 */
typedef struct tgg_spawn {
    /** The player slot (0 is port 1). */
    int port;
    /** Where the player appears, in stage units. */
    float x, y;
    /** 1 facing right, -1 facing left. */
    float facing;
    /** Nonzero in a team match. */
    int teams;
} tgg_spawn;

/**
 * The results screen, about to open, as the results_enter event passes it.
 * See https://textures.gg/docs/mods/latest/events#results_enter
 */
typedef struct tgg_results {
    /** Set it to nonzero to skip the screen: the game goes on to what follows
     * it, as when a player leaves it. */
    int skip;
} tgg_results;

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
    /** Offscreen damage: the fighter counts as off screen this frame, so it
     * takes offscreen damage when that's due. pass is the game's answer: the
     * fighter shows in a magnifying bubble. */
    TGG_CHECK_OFFSCREEN_DAMAGE,
    /** Pokémon Stadium's big screen keeps its close-up of the fighter. pass is
     * the game's answer: the close-up is still in the camera's view. Leaving
     * it draws from the random numbers. */
    TGG_CHECK_STADIUM_CLOSE_UP,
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
    /** The character, as a content id ("melee/fox"; both Ice Climbers are
     * "melee/ice-climbers"), and its costume index (0 is the default). */
    const char* character;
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
    /** The stage, as a content id ("melee/battlefield"). */
    const char* stage;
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
    X(SIM, match_setup, (const tgg_match* match), (match))                  \
    /* A match (any mode) is set up, before its first frame. */               \
    X(SIM, match_start, (const tgg_match* match), (match))                  \
    /* A match scene is leaving, after GAME! or a quit. */                    \
    X(SIM, match_end, (void), ())                                              \
    /* A fighter appears: at the start of a match, and after each KO. */      \
    X(SIM, fighter_spawn, (tgg_fighter fighter), (fighter))                        \
    /* A fighter's input was read this frame and is about to be acted on:    \
     * its sticks may be changed, and each subscriber sees the previous one's \
     * change. The fighter's state and input timers are already set. */      \
    X(SIM, fighter_input, (tgg_fighter fighter, tgg_input* input), (fighter, input)) \
    /* After a fighter's update each frame. */                                \
    X(SIM, fighter_update, (tgg_fighter fighter), (fighter))                       \
    /* A fighter in a tilt turn that hasn't turned yet checks its input: its  \
     * facing is already the direction it is turning to, and the turn state   \
     * and animation are as the game left them this frame. */                 \
    X(SIM, fighter_turn, (tgg_fighter fighter, tgg_turn* turn), (fighter, turn))   \
    /* The game is about to decide one of its input checks (tgg_check_kind), at \
     * the point it does so: its earlier conditions have held, its fighter's   \
     * input and timers are as the game sees them. */                          \
    X(SIM, fighter_check, (tgg_fighter fighter, tgg_check* check), (fighter, check)) \
    /* Before damage is added to a fighter's percent. Changing the amount     \
     * changes the percent added; knockback still comes from the hit. Damage  \
     * the game ignores (while the fighter can't take it) isn't reported. */  \
    X(SIM, fighter_damage, (tgg_fighter fighter, tgg_damage* dmg), (fighter, dmg))  \
    /* After that damage was added, with what was added. */                    \
    X(SIM, fighter_damaged, (tgg_fighter fighter, const tgg_damage* dmg), (fighter, dmg)) \
    /* A fighter lands during an aerial, before the game picks its landing lag. */ \
    X(SIM, fighter_land, (tgg_fighter fighter, const tgg_landing* land), (fighter, land)) \
    /* A player's starting point for the match is set, as the match is set up: \
     * it may be moved. */                                                     \
    X(SIM, player_spawn, (tgg_spawn* spawn), (spawn))                          \
    /* The results screen is about to open after a match: it may be skipped. */ \
    X(SIM, results_enter, (tgg_results* results), (results))                  \
    /* The save is ready: loaded from the memory card, or made new. */        \
    X(PRESENT, save_loaded, (void), ())                                        \
    /* The game set the rules to its defaults, at boot before the save loads. */ \
    X(PRESENT, rules_defaults, (void), ())                                     \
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
 * reports), before the stage and the players draw from the game's RNG: where
 * a replay or netplay sets the seed the match starts from (tgg/game/). `match`
 * is the setup the match is made from, to read: a mod chooses a match with
 * tgg_boot_match. tgg_in_match() is
 * still 0.
 * See https://textures.gg/docs/mods/latest/events#match_setup */
typedef void tgg_event_match_setup_fn(const tgg_match* match);

/** Event `match_start` (SIM): a match of any mode is set up, before its first
 * frame. `match` is the match's setup (rules, stage, players). Reset your
 * per-match state here. See https://textures.gg/docs/mods/latest/events#match_start */
typedef void tgg_event_match_start_fn(const tgg_match* match);

/** Event `match_end` (SIM): a match scene is leaving, after GAME! or a quit.
 * tgg_in_match() is still nonzero while it runs. See https://textures.gg/docs/mods/latest/events#match_end */
typedef void tgg_event_match_end_fn(void);

/** Event `fighter_spawn` (SIM): a fighter appears, at the start of a match and
 * after each KO. See https://textures.gg/docs/mods/latest/events#fighter_spawn */
typedef void tgg_event_fighter_spawn_fn(tgg_fighter fighter);

/** Event `fighter_input` (SIM): a fighter's input was read this frame and is
 * about to be acted on. Change `input` and the fighter acts on your values;
 * each subscriber sees the previous one's change. Its state and input timers
 * are already set. This changes how the game plays, so every code mod counts
 * for netplay. See https://textures.gg/docs/mods/latest/events#fighter_input */
typedef void tgg_event_fighter_input_fn(tgg_fighter fighter, tgg_input* input);

/** Event `fighter_update` (SIM): after a fighter's update each frame.
 * See https://textures.gg/docs/mods/latest/events#fighter_update */
typedef void tgg_event_fighter_update_fn(tgg_fighter fighter);

/** Event `fighter_turn` (SIM): a fighter in a tilt turn that hasn't turned yet
 * checks its input. Its facing is already the direction it is turning to. Set
 * `turn->smash` to nonzero to make it a smash turn. See https://textures.gg/docs/mods/latest/events#fighter_turn */
typedef void tgg_event_fighter_turn_fn(tgg_fighter fighter, tgg_turn* turn);

/** Event `fighter_check` (SIM): the game is about to decide one of its input
 * checks (`check->kind`), at the point it does so, after its other conditions
 * held. Change `check->pass` to overrule it. See https://textures.gg/docs/mods/latest/events#fighter_check */
typedef void tgg_event_fighter_check_fn(tgg_fighter fighter, tgg_check* check);

/** Event `fighter_damage` (SIM): before damage is added to a fighter's percent.
 * Change `dmg->amount` to change the percent added, or set it to 0 to cancel
 * it. Knockback still comes from the hit. Damage the fighter can't take isn't
 * reported. See https://textures.gg/docs/mods/latest/events#fighter_damage */
typedef void tgg_event_fighter_damage_fn(tgg_fighter fighter, tgg_damage* dmg);

/** Event `fighter_damaged` (SIM): after that damage was added, with what was
 * added (read only). See https://textures.gg/docs/mods/latest/events#fighter_damaged */
typedef void tgg_event_fighter_damaged_fn(tgg_fighter fighter, const tgg_damage* dmg);

/** Event `fighter_land` (SIM): a fighter lands during an aerial, before the game
 * picks the landing lag: whether it applies, the frames since the L-cancel
 * press and the window (read only). Only landings during an aerial come.
 * See https://textures.gg/docs/mods/latest/events#fighter_land */
typedef void tgg_event_fighter_land_fn(tgg_fighter fighter, const tgg_landing* land);

/** Event `player_spawn` (SIM): as a multiplayer match is set up, each player's
 * starting point is set; change `spawn` to move it, or turn the player.
 * See https://textures.gg/docs/mods/latest/events#player_spawn */
typedef void tgg_event_player_spawn_fn(tgg_spawn* spawn);

/** Event `results_enter` (SIM): the results screen after a match is about to
 * open; set `results->skip` to go on without it.
 * See https://textures.gg/docs/mods/latest/events#results_enter */
typedef void tgg_event_results_enter_fn(tgg_results* results);

/** Event `save_loaded` (PRESENT): the save's main block is ready, loaded from
 * the memory card or made new: change it with tgg/save.h. It can come more
 * than once at boot. See https://textures.gg/docs/mods/latest/events#save_loaded */
typedef void tgg_event_save_loaded_fn(void);

/** Event `rules_defaults` (PRESENT): the game set the rules to its defaults, at
 * boot before the save loads: set other defaults with tgg_save_set_rule.
 * See https://textures.gg/docs/mods/latest/events#rules_defaults */
typedef void tgg_event_rules_defaults_fn(void);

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
 * static void on_damage(tgg_fighter fighter, tgg_damage* dmg)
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

#ifdef __cplusplus
}
#endif

#endif
