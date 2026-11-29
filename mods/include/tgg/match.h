/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * A match's setup: its rules, its players and its stage, as tgg_boot_match,
 * tgg_match_play and the match events take it.
 *
 *     static tgg_match match;
 *     tgg_match_defaults(&match);
 *     tgg_match_set_player(&match, 0, TGG_PLAYER_HUMAN);
 *     tgg_match_set_character(&match, 0, "melee/fox");
 *     tgg_match_set_player(&match, 1, TGG_PLAYER_CPU);
 *     tgg_match_set_character(&match, 1, "melee/falco");
 *     tgg_match_set_stage(&match, "melee/final-destination");
 *     tgg_boot_match(&match);
 *
 * A tgg_match holds the setup as the console holds it in memory: the same
 * bytes as the Game Info block of a Slippi replay. Read and change it with
 * the calls below, not byte by byte.
 *
 * Characters and stages are numbers in the bytes, and the numbers of the
 * ones mods add depend on the mods loaded. So a tgg_match is good within one
 * run of the game. Anything that leaves it (a message to another game, a
 * replay, a saved file) carries the content ids instead
 * (tgg_match_character, tgg_match_stage) and sets them again on the other
 * side. The number calls (tgg_match_character_number, tgg_match_stage_number)
 * are for this run only.
 */
#ifndef TGG_MATCH_H
#define TGG_MATCH_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/** The setup's size as the console holds it: the bytes in tgg_match::console. */
#define TGG_CONSOLE_MATCH_SIZE 0x138

/** How many players a match has room for */
#define TGG_MATCH_PLAYERS 6

/** tgg_match::flags: nobody can pause the match, as on Slippi online. */
#define TGG_MATCH_NO_PAUSE 0x1u

/**
 * A match's setup. Make one with tgg_match_defaults, or take one from an
 * event. It can be copied as bytes.
 */
typedef struct tgg_match {
    /** The setup as the console holds it in memory: big-endian, bitfields
     * most significant bit first. Slippi's Game Info block is these bytes. */
    uint8_t console[TGG_CONSOLE_MATCH_SIZE];
    /** TGG_MATCH_* flags: what the setup needs that the console's bytes
     * don't hold. */
    uint32_t flags;
    /** Session side assigned to each player slot: 0 for default sequential
     * assignment, or (side + 1) for explicit 0-based session side. */
    uint8_t player_side[TGG_MATCH_PLAYERS];
    uint8_t player_side_pad[2];
    /** Room for what later versions add: 188 bytes, so the struct stays 512
     * bytes. tgg_match_defaults zeroes it. */
    uint32_t reserved[47];
} tgg_match;

/** A player slot's kind, tgg_match_player */
enum {
    TGG_PLAYER_HUMAN = 0,
    TGG_PLAYER_CPU = 1,
    TGG_PLAYER_DEMO = 2,
    TGG_PLAYER_NONE = 3,
};

/**
 * Fills `match` with the game's own defaults, the same on every machine
 * (never this save's rules): a time match with no time limit, items on,
 * every player slot empty, no stage chosen.
 */
void tgg_match_defaults(tgg_match* match);

/** Player `player`'s kind: TGG_PLAYER_HUMAN, _CPU, _DEMO or _NONE. */
int tgg_match_player(const tgg_match* match, int player);
void tgg_match_set_player(tgg_match* match, int player, int kind);

/**
 * The 0-based session side assigned to player `player` in an online session,
 * or -1 when unassigned (default sequential assignment).
 */
int tgg_match_player_side(const tgg_match* match, int player);
void tgg_match_set_player_side(tgg_match* match, int player, int side);

/**
 * Player `player`'s character as a content id ("melee/fox"), or NULL when
 * the slot has none this game knows. Safe to send and save.
 */
const char* tgg_match_character(const tgg_match* match, int player);

/**
 * Sets player `player`'s character by content id. Returns 0, or -1 if this
 * game doesn't have it (the match is left as it was).
 */
int tgg_match_set_character(tgg_match* match, int player, const char* id);

/** Player `player`'s character number, for this run only (tgg/content.h). */
int tgg_match_character_number(const tgg_match* match, int player);

/**
 * Player `player`'s costume: 0 is the character's default. An added
 * costume plays as the number its `like` gives, and which added costume a
 * player wears is held by the game for the next match (tgg_content_costume_pick,
 * tgg_content_costume in tgg/content.h), not in the tgg_match.
 */
int tgg_match_costume(const tgg_match* match, int player);
void tgg_match_set_costume(tgg_match* match, int player, int costume);

/** The stage as a content id ("melee/battlefield"), or NULL for none this
 * game knows. Safe to send and save. */
const char* tgg_match_stage(const tgg_match* match);

/** Sets the stage by content id. Returns 0, or -1 if this game doesn't have
 * it (the match is left as it was). */
int tgg_match_set_stage(tgg_match* match, const char* id);

/** The stage's number, for this run only (tgg/content.h). */
int tgg_match_stage_number(const tgg_match* match);

/**
 * The stocks each player starts with in a stock match, or 0 for a time match.
 */
int tgg_match_stocks(const tgg_match* match);

/**
 * Makes it a stock match where every player starts with `stocks` (1 to 99),
 * or a time match with 0.
 */
void tgg_match_set_stocks(tgg_match* match, int stocks);

/** The time limit in seconds, or 0 for none. */
int tgg_match_time(const tgg_match* match);

/** Sets the time limit in seconds, 0 to 5999 (99:59); 0 is no limit. */
void tgg_match_set_time(tgg_match* match, int seconds);

/** Nonzero for a team match. */
int tgg_match_teams(const tgg_match* match);
void tgg_match_set_teams(tgg_match* match, int teams);

/** Player `player`'s team in a team match: 0 red, 1 blue, 2 green. */
int tgg_match_team(const tgg_match* match, int player);
void tgg_match_set_team(tgg_match* match, int player, int team);

/**
 * A computer player's level, 1 to 9 (0 in a slot no computer has played yet).
 * Setting a slot to TGG_PLAYER_CPU with level 0 gives it level 9.
 */
int tgg_match_cpu_level(const tgg_match* match, int player);
void tgg_match_set_cpu_level(tgg_match* match, int player, int level);

/** How often items appear: -1 off, 0 to 4 very low to very high. */
int tgg_match_items(const tgg_match* match);
void tgg_match_set_items(tgg_match* match, int items);

/** The damage ratio, 1 the usual; set from 0.5 to 2. */
float tgg_match_damage_ratio(const tgg_match* match);
void tgg_match_set_damage_ratio(tgg_match* match, float ratio);

/** Nonzero when team members can hit each other. */
int tgg_match_friendly_fire(const tgg_match* match);
void tgg_match_set_friendly_fire(tgg_match* match, int on);

/** What a self-destruct costs a player's score: 0, -1 or -2. */
int tgg_match_self_destruct(const tgg_match* match);
void tgg_match_set_self_destruct(tgg_match* match, int points);

/**
 * Nonzero when players can pause. Off sets TGG_MATCH_NO_PAUSE: nobody can
 * pause, as on Slippi online.
 */
int tgg_match_pause(const tgg_match* match);
void tgg_match_set_pause(tgg_match* match, int on);

/**
 * The match being played, as its match_start event handed it: fills `out`
 * and returns 0, or returns -1 outside a match.
 */
int tgg_match_current(tgg_match* out);

#ifdef __cplusplus
}
#endif

#endif
