/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Written by mods/api/gen.py from mods/api/curated.json: edit the table. */
#ifndef TGG_TGG_GEN_EVENTS_H
#define TGG_TGG_GEN_EVENTS_H

#include "tgg/version.h"
#include "tgg/gen/handles.h"
#include "tgg/fighter.h"
#include "tgg/match.h"

/* What dealt damage: `tgg_damage`'s `source_kind`. */
/** Damage that isn't a hit. */
#define TGG_SOURCE_NONE    0
/** A fighter's hit: `source` says who. */
#define TGG_SOURCE_FIGHTER 1
/** An item. */
#define TGG_SOURCE_ITEM    2
/** The stage: a hazard. */
#define TGG_SOURCE_STAGE   3

/*
 * Which of the game's checks a fighter_check or stage_check event is about:
 * `tgg_check`'s `kind`. Each is a yes or no the game decides; a mod may
 * overrule it by changing `pass`, whose meaning depends on the kind.
 */
/**
 * In hitlag, a stick past the SDI magnitude moves the fighter if it moved
 * within the SDI window. pass is the window test.
 */
#define TGG_CHECK_SDI               0
/**
 * The same on a shield in hitlag, along the floor, from the x axis alone.
 */
#define TGG_CHECK_SHIELD_SDI        1
/**
 * In tumble, a sideways stick past the threshold ends it if it crossed within
 * the window. pass is the window test.
 */
#define TGG_CHECK_TUMBLE_FALL       2
/**
 * In the crouch's release, the stick no longer held down enough: pass is the
 * stick above the threshold.
 */
#define TGG_CHECK_SQUAT_RELEASE     3
/**
 * Shield held, a stick down drops through a platform: pass is the stick at or
 * below the threshold.
 */
#define TGG_CHECK_PLATFORM_DROP     4
/**
 * Offscreen damage: the fighter counts as off screen this frame, so it takes
 * offscreen damage when that's due. pass is the game's answer: the fighter
 * shows in a magnifying bubble.
 */
#define TGG_CHECK_OFFSCREEN_DAMAGE  5
/**
 * Pokémon Stadium's big screen keeps its close-up of the fighter. pass is the
 * game's answer: the close-up is still in the camera's view. Leaving it draws
 * from the random numbers.
 */
#define TGG_CHECK_STADIUM_CLOSE_UP  6
/**
 * A spot dodge from a standing state, with the shield button held and the
 * stick down.
 */
#define TGG_CHECK_SPOT_DODGE        7
/** A spot dodge from the shield, with the stick or C-stick down. */
#define TGG_CHECK_SPOT_DODGE_SHIELD 8
/**
 * Pokémon Stadium goes on with its transformations this frame (a stage_check).
 * pass is the game's answer: yes, except in Training Mode.
 */
#define TGG_CHECK_STADIUM_TRANSFORM 9
/**
 * The fighter counts toward the side the other fighters are on, which decides
 * which way Whispy Woods blows and where some attacks aim. Asked for each
 * awake opponent. pass is the game's answer: yes.
 */
#define TGG_CHECK_COUNTS_FOR_SIDE   10

/*
 * What the stage select does with a stage: `tgg_stage_offered`'s `state`.
 */
/** Shown, and the player can pick it: what the game does. */
#define TGG_OFFER_ON     0
/** Shown dimmed, where the game puts it, and it can't be picked. */
#define TGG_OFFER_OFF    1
/** Not shown. */
#define TGG_OFFER_HIDDEN 2

/**
 * Damage being added to a fighter's percent, as the fighter_damage event
 * passes it (to change) and the fighter_damaged event (to read).
 * See https://textures.gg/docs/mods/latest/reference/events#fighter_damage
 */
typedef struct tgg_damage {
    /**
     * The percent to add. In fighter_damage, set it to change the percent
     * added; 0 cancels it. Knockback is not affected.
     */
    float amount;
    /**
     * The fighter whose hit dealt it, or TGG_NO_FIGHTER for damage from
     * anything else (an item, a stage hazard) or that isn't a hit. The game
     * adds up a frame's hits on a fighter and applies them at once: when
     * several dealt it, this is the one that dealt the most.
     */
    tgg_fighter source;
    /**
     * What dealt it: `TGG_SOURCE_FIGHTER` (then `source` says who),
     * `TGG_SOURCE_ITEM`, `TGG_SOURCE_STAGE`, or `TGG_SOURCE_NONE` for damage
     * that isn't a hit.
     */
    int source_kind;
    /**
     * With `TGG_SOURCE_ITEM`: the item that dealt it. TGG_NO_ITEM otherwise.
     */
    tgg_item item;
    /**
     * How hard the hit launches, before the game adjusts it for crouching, a
     * charging smash and armor. 0 when the damage doesn't launch. In
     * fighter_damage, set it to change the launch. It stays between the game's
     * weakest and strongest launch, and damage that doesn't launch can't be
     * made to.
     */
    float knockback;
} tgg_damage;

/**
 * A landing during an aerial, about to get its landing lag, as the
 * fighter_land event passes it (to read).
 * See https://textures.gg/docs/mods/latest/reference/events#fighter_land
 */
typedef struct tgg_landing {
    /**
     * The aerial it lands from: `TGG_ACTION_ATTACK_AIR_N` to `_LW`
     * (tgg/action.h), or a fighter's own (Peach's float attacks).
     */
    int action;
    /**
     * Nonzero when the aerial's landing lag applies: 0 is an auto-cancel, with
     * nothing to L-cancel.
     */
    int lag_applies;
    /** Frames since L, R or Z was last pressed. */
    int press_age;
    /**
     * The L-cancel window: the landing lag is halved when press_age is below
     * it (7 frames).
     */
    int window;
} tgg_landing;

/**
 * Where a player starts the match, as the player_spawn event passes it (to
 * change).
 * See https://textures.gg/docs/mods/latest/reference/events#player_spawn
 */
typedef struct tgg_spawn {
    /** The player slot (0 is port 1). */
    int port;
    /**
     * Where the player appears, in stage units; a change is held to -10000 to
     * 10000.
     */
    float x, y;
    /** 1 facing right, -1 facing left. */
    float facing;
    /** Nonzero in a team match. */
    int teams;
} tgg_spawn;

/**
 * The results screen, about to open, as the results_enter event passes it.
 * See https://textures.gg/docs/mods/latest/reference/events#results_enter
 */
typedef struct tgg_results {
    /**
     * Set it to nonzero to skip the screen: the game goes on to what follows
     * it, as when a player leaves it.
     */
    int skip;
} tgg_results;

/**
 * A fighter's sticks, buttons and trigger this frame, as the game read them
 * from the controller (or a computer player). In fighter_input, change the
 * fields and the fighter acts on your values. UCF's cardinal snapping is done
 * here.
 * See https://textures.gg/docs/mods/latest/reference/events#fighter_input
 */
typedef struct tgg_input {
    /**
     * The control stick, -1 to 1 on each axis; a change past that is held to
     * it.
     */
    float stick_x, stick_y;
    /** The C-stick, -1 to 1 on each axis; a change past that is held to it. */
    float cstick_x, cstick_y;
    /**
     * The buttons held, as TGG_BUTTON_* bits, as the controller (or the
     * computer player) has them. Change them and the game works out the rest
     * from yours, as it does from a controller: L, R or the trigger hold the
     * shield, Z holds A and the shield, and a button counts as pressed on the
     * frame it goes down. START can't be changed.
     */
    int buttons;
    /**
     * How far the further analog trigger is pressed, 0 to 1, past the game's
     * dead zone. A change past that is held to it.
     */
    float trigger;
} tgg_input;

/**
 * A tilt turn that hasn't turned yet, checked for a dashback, as the
 * fighter_turn event passes it.
 * See https://textures.gg/docs/mods/latest/reference/events#fighter_turn
 */
typedef struct tgg_turn {
    /**
     * Nonzero makes it a smash turn: the fighter turns now and dashes back if
     * its stick still points the new way.
     */
    int smash;
    /**
     * With `smash`: nonzero makes the follower of the pair (Nana) dash back
     * with it, as it would have had it read the same stick.
     */
    int follower_too;
} tgg_turn;

/**
 * One of the game's checks, about to be decided, as the fighter_check and
 * stage_check events pass it.
 * See https://textures.gg/docs/mods/latest/reference/events#fighter_check
 */
typedef struct tgg_check {
    /** Which check this is, a `TGG_CHECK_*`. */
    int kind;
    /**
     * What the game decided; a subscriber may change it to overrule the game.
     * Each subscriber sees the previous one's value.
     */
    int pass;
} tgg_check;

/**
 * The next logic frame, about to run, as the advance event passes it.
 * See https://textures.gg/docs/mods/latest/reference/events#advance
 */
typedef struct tgg_advance {
    /**
     * The frame about to run (tgg_frame(): -1 outside a match, or when
     * rollback is off).
     */
    int frame;
    /**
     * Set it to nonzero to hold the frame: it doesn't run now, the game draws
     * the scene again, and advance comes again for the same frame on the next
     * displayed frame. Changing it never reaches a match.
     */
    int hold;
} tgg_advance;

/**
 * A fighter costume the game is about to load, as the costume_file event
 * passes it.
 * See https://textures.gg/docs/mods/latest/reference/events#costume_file
 */
typedef struct tgg_costume_file {
    /**
     * The character, as a content id ("melee/fox"; both Ice Climbers are
     * "melee/ice-climbers"), and its costume index (0 is the default).
     */
    const char* character;
    /**
     * The character, as a content id ("melee/fox"; both Ice Climbers are
     * "melee/ice-climbers"), and its costume index (0 is the default).
     */
    int costume;
    /** The disc's file for it: "PlFxOr.dat". */
    const char* disc_file;
    /**
     * The file the game loads: disc_file, or another disc path a subscriber
     * names (one tgg_files_add gave), which has to hold the same roots. Each
     * subscriber sees the previous one's choice. The string must outlive the
     * load. Changing it never reaches a match.
     */
    const char* file;
} tgg_costume_file;

/**
 * A stage the stage select would show, as the stage_offered event passes it.
 * See https://textures.gg/docs/mods/latest/reference/events#stage_offered
 */
typedef struct tgg_stage_offered {
    /** The stage, as a content id ("melee/battlefield"). */
    const char* stage;
    /**
     * `TGG_OFFER_ON`, `TGG_OFFER_OFF` or `TGG_OFFER_HIDDEN`. A subscriber may
     * change it; each sees the previous one's. Changing it never reaches a
     * match.
     */
    int state;
} tgg_stage_offered;

/** A KO, as the fighter_ko event passes it. */
typedef struct tgg_ko {
    /** The player who gets the KO, or TGG_NO_PLAYER for a self-destruct. */
    tgg_player by;
} tgg_ko;

/**
 * The name strip at the bottom of a player's panel on the character select, as
 * the character_select_panel_draw event passes it, in the 640 by 480 screen.
 */
typedef struct tgg_panel {
    /** The panel's player slot, 0 to 3. */
    int port;
    /** The strip's left edge. */
    float x;
    /** The strip's top edge. */
    float y;
    /** The strip's width. */
    float w;
    /** The strip's height. */
    float h;
} tgg_panel;

/**
 * Every event: its phase, name, parameters and arguments, for the port's
 * emitters and checks. The events are documented on their tgg_event_<name>_fn
 * types and in the docs.
 * See https://textures.gg/docs/mods/latest/reference/events#every-event
 */
#define TGG_EVENT_LIST_1_0(X)                                                             \
    /* Each logic frame, before the game's objects run, in every scene. */                \
    X(SIM, tick, (void), ())                                                              \
    /* Each logic frame, after the game's objects ran, in every scene. */                 \
    X(SIM, tick_end, (void), ())                                                          \
    /* Once per displayed frame, before the next one starts. */                           \
    X(PRESENT, frame, (void), ())                                                         \
    /* Before each logic frame runs, in every scene, outside the simulation:              \
     * the frame may be held, and earlier frames rolled back. */                          \
    X(PRESENT, advance, (tgg_advance* adv), (adv))                                        \
    /* The game is about to exit. */                                                      \
    X(PRESENT, quit, (void), ())                                                          \
    /* Each displayed frame, after the scene is drawn: draw over it with                  \
     * tgg/draw.h, in every scene. */                                                     \
    X(PRESENT, hud_draw, (void), ())                                                      \
    /* Each displayed frame on a character select, after hud_draw: for each               \
     * open player panel, its name strip to draw on. */                                   \
    X(PRESENT, character_select_panel_draw, (const tgg_panel* panel), (panel))            \
    /* A snapshot was loaded (tgg/snapshot.h): the simulation jumped. */                  \
    X(PRESENT, snapshot_loaded, (void), ())                                               \
    /* A match's setup starts, before the stage and the players draw from the             \
     * RNG. */                                                                            \
    X(SIM, match_setup, (const tgg_match* match), (match))                                \
    /* A match (any mode) is set up, before its first frame. */                           \
    X(SIM, match_start, (const tgg_match* match), (match))                                \
    /* A match scene is leaving, after GAME! or a quit. */                                \
    X(SIM, match_end, (void), ())                                                         \
    /* A fighter appears: at the start of a match, and after each KO. */                  \
    X(SIM, fighter_spawn, (tgg_fighter fighter), (fighter))                               \
    /* A fighter's input was read this frame and is about to be acted on: its             \
     * sticks, buttons and trigger may be changed, and each subscriber sees               \
     * the previous one's change. The fighter's state and stick timers are                \
     * already set. */                                                                    \
    X(SIM, fighter_input, (tgg_fighter fighter, tgg_input* input), (fighter, input))      \
    /* After a fighter's update each frame. */                                            \
    X(SIM, fighter_update, (tgg_fighter fighter), (fighter))                              \
    /* A fighter in a tilt turn that hasn't turned yet checks its input: its              \
     * facing is already the direction it is turning to, and the turn state               \
     * and animation are as the game left them this frame. */                             \
    X(SIM, fighter_turn, (tgg_fighter fighter, tgg_turn* turn), (fighter, turn))          \
    /* The game is about to decide one of its checks (`TGG_CHECK_*`), at the              \
     * point it does so: its earlier conditions have held, its fighter's                  \
     * input and timers are as the game sees them. */                                     \
    X(SIM, fighter_check, (tgg_fighter fighter, tgg_check* check), (fighter, check))      \
    /* The stage is about to decide one of its checks (`TGG_CHECK_*`), at the             \
     * point it does so. */                                                               \
    X(SIM, stage_check, (tgg_check* check), (check))                                      \
    /* Before damage is added to a fighter's percent. Changing the amount                 \
     * changes the percent added, and changing the knockback changes the                  \
     * launch. Damage the game ignores (while the fighter can't take it)                  \
     * isn't reported. */                                                                 \
    X(SIM, fighter_damage, (tgg_fighter fighter, tgg_damage* dmg), (fighter, dmg))        \
    /* After that damage was added, with what was added. */                               \
    X(SIM, fighter_damaged, (tgg_fighter fighter, const tgg_damage* dmg), (fighter, dmg)) \
    /* A fighter lands during an aerial, before the game picks its landing                \
     * lag. */                                                                            \
    X(SIM, fighter_land, (tgg_fighter fighter, const tgg_landing* land), (fighter, land)) \
    /* A fighter is KO'd, with the player who gets the KO. */                             \
    X(SIM, fighter_ko, (tgg_fighter fighter, const tgg_ko* ko), (fighter, ko))            \
    /* A player's starting point for the match is set, as the match is set                \
     * up: it may be moved. */                                                            \
    X(SIM, player_spawn, (tgg_spawn* spawn), (spawn))                                     \
    /* The results screen is about to open after a match: it may be skipped. */           \
    X(SIM, results_enter, (tgg_results* results), (results))                              \
    /* The save is ready: loaded from the memory card, or made new. */                    \
    X(PRESENT, save_loaded, (void), ())                                                   \
    /* The game set the rules to its defaults, at boot before the save loads. */          \
    X(PRESENT, rules_reset, (void), ())                                                   \
    /* The stage select opens: each stage is offered, and may be refused. */              \
    X(PRESENT, stage_offered, (tgg_stage_offered* stage), (stage))

#if (defined(TGG_EXPERIMENTAL) || defined(TGG_RUNTIME))
#define TGG_EVENT_LIST_EXPERIMENTAL(X)                                       \
    /* A fighter costume is about to load from the disc: another file may be \
     * named in its place. */                                                \
    X(PRESENT, costume_file, (tgg_costume_file* costume), (costume))

#else
#define TGG_EVENT_LIST_EXPERIMENTAL(X)
#endif
#define TGG_EVENT_LIST(X) TGG_EVENT_LIST_1_0(X) TGG_EVENT_LIST_EXPERIMENTAL(X)

/*
 * One documented type per event: what TGG_ON checks a subscriber against, in
 * the order of TGG_EVENT_LIST. A subscriber is a function of the type. SIM
 * events run again when frames are re-run; PRESENT events don't.
 */

/**
 * Event `tick` (SIM): each logic frame, before the game's objects run, in
 * every scene, menus included. Check tgg_in_match() if you only care about
 * matches.
 * See https://textures.gg/docs/mods/latest/reference/events#tick
 */
typedef void tgg_event_tick_fn(void);

/**
 * Event `tick_end` (SIM): each logic frame, after the game's objects ran, in
 * every scene: the pair of `tick`. A frame runs pad_read, tick, the game's
 * objects, then tick_end. It runs while the match is on the game's own pause
 * screen (the objects ran paused; gm_GetDbPauseFlag(1) is nonzero), and not
 * while tgg_pause holds the simulation, when no logic frame runs at all.
 * Synctest runs each frame from tick to tick_end twice, from the input
 * pad_read left.
 * See https://textures.gg/docs/mods/latest/reference/events#tick_end
 */
typedef void tgg_event_tick_end_fn(void);

/**
 * Event `frame` (PRESENT): once per displayed frame, before the next one
 * starts. It never runs during a re-run, so it's the place for logging, timing
 * and anything that must happen once.
 * See https://textures.gg/docs/mods/latest/reference/events#frame
 */
typedef void tgg_event_frame_fn(void);

/**
 * Event `advance` (PRESENT): before each logic frame runs, in every scene,
 * once per frame and never during a re-run. Nothing a subscriber does here is
 * part of the simulation. Set `adv->hold` to keep the frame from running until
 * the next displayed frame; call tgg_rollback (tgg/rollback.h) to run earlier
 * frames again first. Netplay reads the network here. With the game running
 * behind, several logic frames run per displayed frame, each with its own
 * advance.
 * See https://textures.gg/docs/mods/latest/reference/events#advance
 */
typedef void tgg_event_advance_fn(tgg_advance* adv);

/**
 * Event `quit` (PRESENT): the game is about to exit (the window closed, the
 * replay check or TGG_EXIT_FRAME ended the run). The last chance to save or
 * say goodbye; keep it short. Not called on a crash.
 * See https://textures.gg/docs/mods/latest/reference/events#quit
 */
typedef void tgg_event_quit_fn(void);

/**
 * Event `hud_draw` (PRESENT): each displayed frame, after the scene is drawn
 * and before it is shown, in every scene. The tgg/draw.h calls work here:
 * rectangles, text in the game's font and the game's images, in the 640x480
 * screen. Subscribers draw in load order, so a later mod draws over an earlier
 * one. Nothing drawn is part of the game's state.
 * See https://textures.gg/docs/mods/latest/guides/hud
 */
typedef void tgg_event_hud_draw_fn(void);

/**
 * Event `character_select_panel_draw` (PRESENT): each displayed frame on a
 * character select, after hud_draw, once for each open player panel: the strip
 * at the bottom of the panel where a name tag shows (`panel`). Draw there with
 * tgg/draw.h: a player's name, their ping. Nothing drawn is part of the game's
 * state.
 * See
 * https://textures.gg/docs/mods/latest/reference/events#character_select_panel_draw
 */
typedef void tgg_event_character_select_panel_draw_fn(const tgg_panel* panel);

/**
 * Event `snapshot_loaded` (PRESENT): a snapshot was loaded (tgg/snapshot.h),
 * at the boundary before the next logic frame, which runs from it. For
 * presentation code that counts or records things: a trainer's rate, a replay
 * recorder, which should stop recording the match (its replay can't play back
 * past a jump).
 * See https://textures.gg/docs/mods/latest/reference/events#snapshot_loaded
 */
typedef void tgg_event_snapshot_loaded_fn(void);

/**
 * Event `match_setup` (SIM): a match's setup starts (the matches match_start
 * reports), before the stage and the players draw from the game's RNG: where a
 * replay or netplay sets the seed the match starts from (tgg/game/). `match`
 * is the setup the match is made from, to read: a mod chooses a match with
 * tgg_boot_match. tgg_in_match() is still 0.
 * See https://textures.gg/docs/mods/latest/reference/events#match_setup
 */
typedef void tgg_event_match_setup_fn(const tgg_match* match);

/**
 * Event `match_start` (SIM): a match of any mode is set up, before its first
 * frame. `match` is the match's setup (rules, stage, players). Reset your
 * per-match state here.
 * See https://textures.gg/docs/mods/latest/reference/events#match_start
 */
typedef void tgg_event_match_start_fn(const tgg_match* match);

/**
 * Event `match_end` (SIM): a match scene is leaving, after GAME! or a quit.
 * tgg_in_match() is still nonzero while it runs.
 * See https://textures.gg/docs/mods/latest/reference/events#match_end
 */
typedef void tgg_event_match_end_fn(void);

/**
 * Event `fighter_spawn` (SIM): a fighter appears, at the start of a match and
 * after each KO.
 * See https://textures.gg/docs/mods/latest/reference/events#fighter_spawn
 */
typedef void tgg_event_fighter_spawn_fn(tgg_fighter fighter);

/**
 * Event `fighter_input` (SIM): a fighter's input was read this frame and is
 * about to be acted on. Change `input` and the fighter acts on your values;
 * each subscriber sees the previous one's change. L, R, or the trigger hold
 * shield, Z holds A and shield, and START cannot be changed. Its state and
 * stick timers are already set; the shield timers, which buttons went down,
 * and every later read in the frame (`tgg_fighter_buttons` included) follow
 * your changes. This changes how the game plays, so every code mod counts for
 * netplay.
 * See https://textures.gg/docs/mods/latest/reference/events#fighter_input
 */
typedef void tgg_event_fighter_input_fn(tgg_fighter fighter, tgg_input* input);

/**
 * Event `fighter_update` (SIM): after a fighter's update each frame.
 * See https://textures.gg/docs/mods/latest/reference/events#fighter_update
 */
typedef void tgg_event_fighter_update_fn(tgg_fighter fighter);

/**
 * Event `fighter_turn` (SIM): a fighter in a tilt turn that hasn't turned yet
 * checks its input. Its facing is already the direction it is turning to. Set
 * `turn->smash` to nonzero to make it a smash turn: the fighter turns now and
 * dashes back if its stick still points the new way. Set `turn->follower_too`
 * as well so the follower (Nana) dashes back on the same frame.
 * See https://textures.gg/docs/mods/latest/reference/events#fighter_turn
 */
typedef void tgg_event_fighter_turn_fn(tgg_fighter fighter, tgg_turn* turn);

/**
 * Event `fighter_check` (SIM): the game is about to decide one of its checks
 * (`check->kind`), at the point it does so, after its other conditions held.
 * Change `check->pass` to overrule it.
 * See https://textures.gg/docs/mods/latest/reference/events#fighter_check
 */
typedef void tgg_event_fighter_check_fn(tgg_fighter fighter, tgg_check* check);

/**
 * Event `stage_check` (SIM): the stage is about to decide one of its checks
 * (`check->kind`), at the point it does so. Change `check->pass` to overrule
 * it.
 * See https://textures.gg/docs/mods/latest/reference/events#stage_check
 */
typedef void tgg_event_stage_check_fn(tgg_check* check);

/**
 * Event `fighter_damage` (SIM): before damage is added to a fighter's percent.
 * Change `dmg->amount` to change the percent added, or set it to 0 to cancel
 * it. Change `dmg->knockback` to change how hard a launching hit launches
 * (before crouching, charging smash, and armor reductions, which still apply;
 * capped at 2500, and non-launching damage of 0 cannot be made to launch).
 * Damage the fighter can't take isn't reported.
 * See https://textures.gg/docs/mods/latest/reference/events#fighter_damage
 */
typedef void tgg_event_fighter_damage_fn(tgg_fighter fighter, tgg_damage* dmg);

/**
 * Event `fighter_damaged` (SIM): after that damage was added, with what was
 * added (read only).
 * See https://textures.gg/docs/mods/latest/reference/events#fighter_damaged
 */
typedef void tgg_event_fighter_damaged_fn(tgg_fighter fighter, const tgg_damage* dmg);

/**
 * Event `fighter_land` (SIM): a fighter lands during an aerial, before the
 * game picks the landing lag (read only). `land->lag_applies` is nonzero
 * unless the aerial auto-canceled; landing lag is halved (an L-cancel) when
 * `land->press_age` is below `land->window` (7). Only landings during an
 * aerial come.
 * See https://textures.gg/docs/mods/latest/reference/events#fighter_land
 */
typedef void tgg_event_fighter_land_fn(tgg_fighter fighter, const tgg_landing* land);

/**
 * Event `fighter_ko` (SIM): a fighter is KO'd, as the game takes the stock and
 * counts the KO. `ko->by` is the player who gets the KO, as the results count
 * it, or TGG_NO_PLAYER for a self-destruct. A fighter hit by its own attack
 * counts for its own player. Comes in every mode, stock or not.
 * See https://textures.gg/docs/mods/latest/reference/events#fighter_ko
 */
typedef void tgg_event_fighter_ko_fn(tgg_fighter fighter, const tgg_ko* ko);

/**
 * Event `player_spawn` (SIM): as a multiplayer match is set up, each player's
 * starting point is set; change `spawn->x`, `spawn->y`, and `spawn->facing` (1
 * right, -1 left) to move or turn the player. Use `tgg_stage`,
 * `tgg_stage_spawn_x`, and `tgg_stage_spawn_y` for the stage's own starting
 * points.
 * See https://textures.gg/docs/mods/latest/reference/events#player_spawn
 */
typedef void tgg_event_player_spawn_fn(tgg_spawn* spawn);

/**
 * Event `results_enter` (SIM): the results screen after a match is about to
 * open; set `results->skip` to nonzero to go on without it. Records, KOs, and
 * unlock checks still count.
 * See https://textures.gg/docs/mods/latest/reference/events#results_enter
 */
typedef void tgg_event_results_enter_fn(tgg_results* results);

/**
 * Event `save_loaded` (PRESENT): the save's main block is ready, loaded from
 * the memory card or made new: change it with tgg/save.h. It can come more
 * than once at boot.
 * See https://textures.gg/docs/mods/latest/reference/events#save_loaded
 */
typedef void tgg_event_save_loaded_fn(void);

/**
 * Event `rules_reset` (PRESENT): the game set the rules to its defaults, at
 * boot before the save loads: set other defaults with tgg_save_set_rule.
 * See https://textures.gg/docs/mods/latest/reference/events#rules_reset
 */
typedef void tgg_event_rules_reset_fn(void);

#if defined(TGG_EXPERIMENTAL) || defined(TGG_RUNTIME)
/**
 * Event `costume_file` (PRESENT): a fighter costume is about to load, before a
 * match or when a fighter is picked. Name another file in `costume->file` to
 * load it instead, such as a skin added with tgg_files_add. While rollback is
 * on (netplay) the game only takes a file that changes nothing but looks
 * (tgg_file_looks_only); for any other it loads the disc's and logs why, so a
 * skin never changes who a player can play. The game keeps a loaded costume
 * until the scene changes.
 * See https://textures.gg/docs/mods/latest/reference/events#costume_file
 */
typedef void tgg_event_costume_file_fn(tgg_costume_file* costume);
#endif

/**
 * Event `stage_offered` (PRESENT): the stage select opens (VS and the other
 * multiplayer modes), and asks about each stage it would show. A subscriber
 * may turn a stage off (shown dimmed in its place, and it can't be picked) or
 * hide it. Stages the player hasn't unlocked aren't asked about. Random picks
 * follow the game's Random Stage Switch, not this.
 * See https://textures.gg/docs/mods/latest/reference/events#stage_offered
 */
typedef void tgg_event_stage_offered_fn(tgg_stage_offered* stage);

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Nonzero from the `match_start` event until the `match_end` event, so while a
 * match scene is running. Use it in `tick` to skip the menus.
 * (read, sim, since 1.0)
 */
int tgg_in_match(void);

#ifdef __cplusplus
}
#endif

#endif
