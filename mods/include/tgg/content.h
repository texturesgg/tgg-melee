/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * Content: the fighters, costumes and stages this game has, by content id.
 *
 *     const char* id = tgg_content_character_id(n);          // "melee/mario", "tgg.heavy-mario/heavy-mario"
 *     int n = tgg_content_character_number("melee/fox");     // 2
 *
 * A match only holds numbers: the character number of each player, the
 * costume they play as (tgg/match.h). The numbers of fighters and stages
 * mods add depend on the mods loaded, so anything that outlives the run (a
 * replay's metadata, a save, a message to another game) keeps the content id
 * beside the number, and turns it back into this game's number with these.
 * Numbers are valid from TGG_INIT on and don't change while the game runs.
 * Scripts only see content ids: tgg.content.characters() and stages().
 */
#ifndef TGG_CONTENT_H
#define TGG_CONTENT_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Character numbers go from 0 to tgg_content_character_count() - 1. Some numbers in
 * that range aren't a character (tgg_content_character_id gives NULL). */
int tgg_content_character_count(void);

/* A character number's content id: "melee/<name>" for the game's own
 * ("melee/mario", "melee/popo" for the Ice Climbers), "<mod id>/<fighter id>"
 * for a fighter a mod adds. NULL for a number that isn't a character. */
const char* tgg_content_character_id(int number);

/* The character number of a content id, or -1 if this game doesn't have it */
int tgg_content_character_number(const char* id);

/* The costume a mod adds that a player picked ("<mod id>/<costume id>"), or
 * NULL for the character's own costumes. The match has the costume's `like`
 * number as the player's costume. */
const char* tgg_content_costume(int player);

/* Plays player `player` as the added costume `id` in the next match, as
 * picking it on the character select does. Returns the costume's `like`
 * number to give tgg_match_set_costume, or -1 if this game doesn't have the
 * costume. NULL (or a costume this game lacks) leaves the player on the
 * character's own costumes. */
#if defined(TGG_EXPERIMENTAL) || defined(TGG_RUNTIME)
int tgg_content_costume_pick(int player, const char* id);
#endif

/* Stage numbers (what a tgg_match's stage, the stage select and Slippi use)
 * go from 0 to tgg_content_stage_count() - 1. Most numbers in that range
 * aren't a stage you can pick (tgg_content_stage_id gives NULL). */
int tgg_content_stage_count(void);

/* A stage number's content id: "melee/<name>" for the game's own on the stage
 * select ("melee/final-destination", "melee/yoshis-story"),
 * "<mod id>/<stage id>" for a stage a mod adds. NULL for any other number. */
const char* tgg_content_stage_id(int number);

/* The stage number of a content id, or -1 if this game doesn't have it */
int tgg_content_stage_number(const char* id);

/* A stage's name ("Final Destination") by its content id, or NULL if this
 * game doesn't have it */
const char* tgg_content_stage_name(const char* id);

/* A hash of every fighter's and added stage's content id in number order. Two
 * games with the same hash give the same numbers to the same fighters and
 * stages. */
#if defined(TGG_EXPERIMENTAL) || defined(TGG_RUNTIME)
uint64_t tgg_content_hash(void);
#endif

#ifdef __cplusplus
}
#endif

#endif
