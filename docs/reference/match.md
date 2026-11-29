---
title: "Match"
label: "match"
description: "Build, inspect, start, and finish matches, plus Match and MatchPlayer types."
---

A match's setup: its rules, its players and its stage, as `tgg.match.play`, `tgg.control.boot_match` and the match events take it. C reads and changes a `tgg_match` with the calls below; scripts get the same setup as a plain table, `Match`, built with `tgg.match.new()` and read with `tgg.match.current()`. Characters and stages are content ids in the table, so it can be kept in `state` and sent to another game.

## Summary

| Member | Side | Summary |
| --- | --- | --- |
| [`tgg.match.missing`](#missing) | `sim.luau` or `view.luau` | The first character or stage `match` names that isn't installed, as its content id, or nil when it has them all. |
| [`tgg.match.new`](#new) | `sim.luau` or `view.luau` | A new match with the game's own defaults, the same on every machine (never this save's rules): a time match with no time limit, items on... |
| [`tgg.match.current`](#current) | `sim.luau` or `view.luau` | The match being played, as its match_start event handed it, or nil outside a match. |
| [`tgg.match.play`](#play) | `sim.luau` or `view.luau` | Starts a VS match set up as `match` says, on every game in the session (offline, just this one). |
| [`tgg.match.choose`](#choose) | `sim.luau` or `view.luau` | From a screen: the players pick on the game's own character select, then its stage select unless `how.stage` fixes the stage. Then `done`... |
| [`tgg.match.finish`](#finish) | `view.luau` | Ends the match that's running, as if it had reached its end: the game leaves it at the end of this displayed frame and goes on to what... |

## Types

### type Match

```luau
type Match = {
    stage: string?,
    stocks: number,
    time: number,
    teams: boolean,
    items: number,
    damage_ratio: number,
    friendly_fire: boolean,
    self_destruct: number,
    pause: boolean,
    players: { MatchPlayer },
    rest: string?,
}
```

A match's setup as scripts hold it: a plain table, so it can be kept in `state`, read in the view file and sent to another game. Make one with tgg.match.new(), which gives the game's own defaults (never the save's rules), and change its fields. A field left out keeps its default. Characters and stages are content ids.

| Field | Type | Description |
| --- | --- | --- |
| `stage` | `string?` | The stage, as a content id ("melee/battlefield"); nil for none chosen yet. |
| `stocks` | `number` | The stocks each player starts with, 1 to 99, or 0 for a time match. |
| `time` | `number` | The time limit in seconds, 0 to 5999; 0 is no limit. |
| `teams` | `boolean` | True for a team match. |
| `items` | `number` | How often items appear: -1 off, 0 to 4 very low to very high. |
| `damage_ratio` | `number` | The damage ratio, 0.5 to 2; 1 is the usual. |
| `friendly_fire` | `boolean` | True when team members can hit each other. |
| `self_destruct` | `number` | What a self-destruct costs a player's score: 0, -1 or -2. |
| `pause` | `boolean` | True when players can pause. |
| `players` | `{ MatchPlayer }` | The six player slots, port 1 first. A slot left out is empty. Online, the session's first game plays the first human slot, the second game the second, and so on. |
| `rest` | `string?` | The rest of the setup, which the fields above don't name (handicaps, the item list and the like), so a match read and played again stays the same. Leave it as it is. It's only kept within one run of the game: a match saved to a file and read back later starts from the defaults for these. |

### type MatchPlayer

```luau
type MatchPlayer = {
    kind: number,
    character: string?,
    costume: number,
    team: number,
    cpu_level: number,
    side: number?,
}
```

A player slot in a `Match`.

| Field | Type | Description |
| --- | --- | --- |
| `kind` | `number` | Who plays it: tgg.player.HUMAN, CPU, DEMO or NONE (empty). |
| `character` | `string?` | The character, as a content id ("melee/fox"); nil when the slot has none. |
| `costume` | `number` | The costume, 0 the character's default. |
| `team` | `number` | The team in a team match: 0 red, 1 blue, 2 green. |
| `cpu_level` | `number` | A computer player's level, 1 to 9. 0 gives a computer player level 9. |
| `side` | `number?` | Online, the 0-based session side that plays this human slot (0 is the host). Nil leaves default sequential assignment. |

### type ChooseHow

```luau
type ChooseHow = {
    start: Match?,
    stage: string?,
}
```

Options for `tgg.match.choose`.

| Field | Type | Description |
| --- | --- | --- |
| `start` | `Match?` | Initial rules and picks for character select (`nil` for VS defaults). |
| `stage` | `string?` | Fixed stage content id to skip stage select (`nil` to let players pick). |

## Functions

### missing

```luau
tgg.match.missing(match: Match): string?
```

`sim.luau` or `view.luau` · since `1.0`

The first character or stage `match` names that isn't installed, as its content id, or nil when it has them all. For a match from somewhere else (another game, a file): tgg.match.play gives false and why for such a match, rather than an error.

### new

```luau
tgg.match.new(): Match
```

`sim.luau` or `view.luau` · `read` · `sim` · since `1.0` · C: `void tgg_match_defaults(tgg_match* match)`

A new match with the game's own defaults, the same on every machine (never this save's rules): a time match with no time limit, items on, every player slot empty, no stage.

### current

```luau
tgg.match.current(): Match?
```

`sim.luau` or `view.luau` · `read` · `sim` · since `1.0` · C: `int tgg_match_current(tgg_match* out)`

The match being played, as its match_start event handed it, or nil outside a match.

### play

```luau
tgg.match.play(match: Match): (boolean, string?)
```

`sim.luau` or `view.luau` · `write` · `shared` · `changes a match` · in `sim.luau` only from a shared screen · since `1.0` · C: `int tgg_match_play(const tgg_match* match)`

Starts a VS match set up as `match` says, on every game in the session (offline, just this one). From a screen: in sim.luau, a shared screen's code, and in view.luau a screen that isn't shared. The screen's `frame` doesn't run again until the match ends and the screen comes back. Gives true, or false and why: no screen is shown, or the match names a character or stage that isn't installed (tgg.match.missing).

### choose

```luau
tgg.match.choose(how: ChooseHow?, done: (match: Match?) -> ()): (boolean, string?)
```

`sim.luau` or `view.luau` · `write` · `shared` · `changes a match` · in `sim.luau` only from a shared screen · since `1.0` · C: `int tgg_match_choose(const tgg_match_choose_how* how, void (*done)(const tgg_match* match))`

From a screen: the players pick on the game's own character select, then its stage select unless `how.stage` fixes the stage. Then `done` runs once with what they chose, or nil if they backed out. From a shared screen's code `done` is shared code too, and every game gets the same match. Gives false when no screen is shown.

### finish

```luau
tgg.match.finish(): number
```

`view.luau` · `write` · `present` · since `1.0` · C: `int tgg_match_finish(void)`

Ends the match that's running, as if it had reached its end: the game leaves it at the end of this displayed frame and goes on to what follows (back to the screen that started it, or the results). Call it from presentation code. Returns 0, or -1 when no match is running.

## C only

These functions are part of the C API and are not exposed to Luau scripts. See [Getting started with C mods](../native/quickstart.md) and [Using the curated API in C](../native/writing.md).

### tgg_match_player

```c
int tgg_match_player(const tgg_match* match, int player);
```

`read` · `sim` · since `1.0` · header [`tgg/match.h`](../../mods/include/tgg/match.h)

Player `player`'s kind: TGG_PLAYER_HUMAN, _CPU, _DEMO or _NONE.

### tgg_match_set_player

```c
void tgg_match_set_player(tgg_match* match, int player, int kind);
```

`write` · `present` · since `1.0` · header [`tgg/match.h`](../../mods/include/tgg/match.h)



### tgg_match_player_side

```c
int tgg_match_player_side(const tgg_match* match, int player);
```

`read` · `sim` · since `1.0` · header [`tgg/match.h`](../../mods/include/tgg/match.h)

The 0-based session side assigned to player `player` in an online session, or -1 when unassigned (default sequential assignment).

### tgg_match_set_player_side

```c
void tgg_match_set_player_side(tgg_match* match, int player, int side);
```

`write` · `present` · since `1.0` · header [`tgg/match.h`](../../mods/include/tgg/match.h)



### tgg_match_character

```c
const char* tgg_match_character(const tgg_match* match, int player);
```

`read` · `sim` · since `1.0` · header [`tgg/match.h`](../../mods/include/tgg/match.h)

Player `player`'s character as a content id ("melee/fox"), or NULL when the slot has none this game knows. Safe to send and save.

### tgg_match_set_character

```c
int tgg_match_set_character(tgg_match* match, int player, const char* id);
```

`write` · `present` · since `1.0` · header [`tgg/match.h`](../../mods/include/tgg/match.h)

Sets player `player`'s character by content id. Returns 0, or -1 if this game doesn't have it (the match is left as it was).

### tgg_match_character_number

```c
int tgg_match_character_number(const tgg_match* match, int player);
```

`read` · `sim` · since `1.0` · header [`tgg/match.h`](../../mods/include/tgg/match.h)

Player `player`'s character number, for this run only (tgg/content.h).

### tgg_match_costume

```c
int tgg_match_costume(const tgg_match* match, int player);
```

`read` · `sim` · since `1.0` · header [`tgg/match.h`](../../mods/include/tgg/match.h)

Player `player`'s costume: 0 is the character's default. An added costume plays as the number its `like` gives, and which added costume a player wears is held by the game for the next match (tgg_content_costume_pick, tgg_content_costume in tgg/content.h), not in the tgg_match.

### tgg_match_set_costume

```c
void tgg_match_set_costume(tgg_match* match, int player, int costume);
```

`write` · `present` · since `1.0` · header [`tgg/match.h`](../../mods/include/tgg/match.h)



### tgg_match_stage

```c
const char* tgg_match_stage(const tgg_match* match);
```

`read` · `sim` · since `1.0` · header [`tgg/match.h`](../../mods/include/tgg/match.h)

The stage as a content id ("melee/battlefield"), or NULL for none this game knows. Safe to send and save.

### tgg_match_set_stage

```c
int tgg_match_set_stage(tgg_match* match, const char* id);
```

`write` · `present` · since `1.0` · header [`tgg/match.h`](../../mods/include/tgg/match.h)

Sets the stage by content id. Returns 0, or -1 if this game doesn't have it (the match is left as it was).

### tgg_match_stage_number

```c
int tgg_match_stage_number(const tgg_match* match);
```

`read` · `sim` · since `1.0` · header [`tgg/match.h`](../../mods/include/tgg/match.h)

The stage's number, for this run only (tgg/content.h).

### tgg_match_stocks

```c
int tgg_match_stocks(const tgg_match* match);
```

`read` · `sim` · since `1.0` · header [`tgg/match.h`](../../mods/include/tgg/match.h)

The stocks each player starts with in a stock match, or 0 for a time match.

### tgg_match_set_stocks

```c
void tgg_match_set_stocks(tgg_match* match, int stocks);
```

`write` · `present` · since `1.0` · header [`tgg/match.h`](../../mods/include/tgg/match.h)

Makes it a stock match where every player starts with `stocks` (1 to 99), or a time match with 0.

### tgg_match_time

```c
int tgg_match_time(const tgg_match* match);
```

`read` · `sim` · since `1.0` · header [`tgg/match.h`](../../mods/include/tgg/match.h)

The time limit in seconds, or 0 for none.

### tgg_match_set_time

```c
void tgg_match_set_time(tgg_match* match, int seconds);
```

`write` · `present` · since `1.0` · header [`tgg/match.h`](../../mods/include/tgg/match.h)

Sets the time limit in seconds, 0 to 5999 (99:59); 0 is no limit.

### tgg_match_teams

```c
int tgg_match_teams(const tgg_match* match);
```

`read` · `sim` · since `1.0` · header [`tgg/match.h`](../../mods/include/tgg/match.h)

Nonzero for a team match.

### tgg_match_set_teams

```c
void tgg_match_set_teams(tgg_match* match, int teams);
```

`write` · `present` · since `1.0` · header [`tgg/match.h`](../../mods/include/tgg/match.h)



### tgg_match_team

```c
int tgg_match_team(const tgg_match* match, int player);
```

`read` · `sim` · since `1.0` · header [`tgg/match.h`](../../mods/include/tgg/match.h)

Player `player`'s team in a team match: 0 red, 1 blue, 2 green.

### tgg_match_set_team

```c
void tgg_match_set_team(tgg_match* match, int player, int team);
```

`write` · `present` · since `1.0` · header [`tgg/match.h`](../../mods/include/tgg/match.h)



### tgg_match_cpu_level

```c
int tgg_match_cpu_level(const tgg_match* match, int player);
```

`read` · `sim` · since `1.0` · header [`tgg/match.h`](../../mods/include/tgg/match.h)

A computer player's level, 1 to 9 (0 in a slot no computer has played yet). Setting a slot to TGG_PLAYER_CPU with level 0 gives it level 9.

### tgg_match_set_cpu_level

```c
void tgg_match_set_cpu_level(tgg_match* match, int player, int level);
```

`write` · `present` · since `1.0` · header [`tgg/match.h`](../../mods/include/tgg/match.h)



### tgg_match_items

```c
int tgg_match_items(const tgg_match* match);
```

`read` · `sim` · since `1.0` · header [`tgg/match.h`](../../mods/include/tgg/match.h)

How often items appear: -1 off, 0 to 4 very low to very high.

### tgg_match_set_items

```c
void tgg_match_set_items(tgg_match* match, int items);
```

`write` · `present` · since `1.0` · header [`tgg/match.h`](../../mods/include/tgg/match.h)



### tgg_match_damage_ratio

```c
float tgg_match_damage_ratio(const tgg_match* match);
```

`read` · `sim` · since `1.0` · header [`tgg/match.h`](../../mods/include/tgg/match.h)

The damage ratio, 1 the usual; set from 0.5 to 2.

### tgg_match_set_damage_ratio

```c
void tgg_match_set_damage_ratio(tgg_match* match, float ratio);
```

`write` · `present` · since `1.0` · header [`tgg/match.h`](../../mods/include/tgg/match.h)



### tgg_match_friendly_fire

```c
int tgg_match_friendly_fire(const tgg_match* match);
```

`read` · `sim` · since `1.0` · header [`tgg/match.h`](../../mods/include/tgg/match.h)

Nonzero when team members can hit each other.

### tgg_match_set_friendly_fire

```c
void tgg_match_set_friendly_fire(tgg_match* match, int on);
```

`write` · `present` · since `1.0` · header [`tgg/match.h`](../../mods/include/tgg/match.h)



### tgg_match_self_destruct

```c
int tgg_match_self_destruct(const tgg_match* match);
```

`read` · `sim` · since `1.0` · header [`tgg/match.h`](../../mods/include/tgg/match.h)

What a self-destruct costs a player's score: 0, -1 or -2.

### tgg_match_set_self_destruct

```c
void tgg_match_set_self_destruct(tgg_match* match, int points);
```

`write` · `present` · since `1.0` · header [`tgg/match.h`](../../mods/include/tgg/match.h)



### tgg_match_pause

```c
int tgg_match_pause(const tgg_match* match);
```

`read` · `sim` · since `1.0` · header [`tgg/match.h`](../../mods/include/tgg/match.h)

Nonzero when players can pause. Off sets TGG_MATCH_NO_PAUSE: nobody can pause, as on Slippi online.

### tgg_match_set_pause

```c
void tgg_match_set_pause(tgg_match* match, int on);
```

`write` · `present` · since `1.0` · header [`tgg/match.h`](../../mods/include/tgg/match.h)


