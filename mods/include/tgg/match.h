/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * A match's setup: its rules, its players and its stage, as tgg_boot_match,
 * tgg_play_match and the match events take it.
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
 * side. The number calls (tgg_match_character_kind, tgg_match_stage_kind)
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
    /** Room for what later versions add. tgg_match_defaults zeroes it. */
    uint32_t reserved[15];
} tgg_match;

/** A player slot's kind, tgg_match_player */
enum {
    TGG_PLAYER_HUMAN = 0,
    TGG_PLAYER_CPU = 1,
    TGG_PLAYER_DEMO = 2,
    TGG_PLAYER_NONE = 3,
};

/**
 * Fills `match` as a new save's rules have it: a two-minute time match with
 * items, every player slot empty, no stage chosen.
 */
void tgg_match_defaults(tgg_match* match);

/** Player `player`'s kind: TGG_PLAYER_HUMAN, _CPU, _DEMO or _NONE. */
int tgg_match_player(const tgg_match* match, int player);
void tgg_match_set_player(tgg_match* match, int player, int kind);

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
int tgg_match_character_kind(const tgg_match* match, int player);

/**
 * Player `player`'s costume: 0 is the character's default. An added
 * costume plays as the number its `like` gives, and which added costume a
 * player wears is held by the game for the next match (tgg_costume_pick,
 * tgg_costume_id in tgg/content.h), not in the tgg_match.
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
int tgg_match_stage_kind(const tgg_match* match);

#ifdef __cplusplus
}
#endif

#endif
