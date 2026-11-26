---
title: "Session"
label: "session"
description: "Inspect online session players, local seat, shared menu input, and shared RNG."
---

Playing together: how many games are in the session, their shared menu input and random numbers, and starting a match on every game. Offline is a session of one.

## Summary

| Member | Side | Summary |
| --- | --- | --- |
| [`tgg.session.players`](#players) | `sim.luau` or `view.luau` | How many games play together: 1 offline. |
| [`tgg.session.me`](#me) | `view.luau` | This game's place in the session, from 0; 0 is the host. 0 offline. |
| [`tgg.session.menu_input`](#menu_input) | `sim.luau` | Player `player`'s menu input this tick, as tgg.menu.* bits (tgg/input.h), the same on every game. In a shared screen's frame. Offline... |
| [`tgg.session.name`](#name) | `view.luau` | Player `player`'s name, for showing: the Name Tag they picked on the character select, else the name their game set with... |
| [`tgg.session.random`](#random) | `sim.luau` | A roll of the session's shared random numbers: 0 to `n` - 1 (`n` from 1), the same on every game. |

## Functions

### players

```luau
tgg.session.players(): number
```

`sim.luau` or `view.luau` · `read` · `present` · since `1.0` · C: `int tgg_session_players(void)`

How many games play together: 1 offline.

### me

```luau
tgg.session.me(): number
```

`view.luau` · `read` · `present` · since `1.0` · C: `int tgg_session_me(void)`

This game's place in the session, from 0; 0 is the host. 0 offline.

### menu_input

```luau
tgg.session.menu_input(player: number): number
```

`sim.luau` · `read` · `shared` · `changes a match` · since `1.0` · C: `uint32_t tgg_session_menu_input(int player)`

Player `player`'s menu input this tick, as tgg.menu.* bits (tgg/input.h), the same on every game. In a shared screen's frame. Offline, player 0's is this machine's (tgg.input.menu) and the others' are 0.

### name

```luau
tgg.session.name(player: number): string?
```

`view.luau` · `read` · `present` · since `1.0` · C: `const char* tgg_session_name(int player)`

Player `player`'s name, for showing: the Name Tag they picked on the character select, else the name their game set with tgg_session_set_name, else nil (show "P2" and so on). Each game's own goes to the others. A tag in kana, which the port's font can't draw, counts as none.

### random

```luau
tgg.session.random(n: number): number
```

`sim.luau` · `write` · `shared` · `changes a match` · since `1.0` · C: `uint32_t tgg_session_random(void)`

A roll of the session's shared random numbers: 0 to `n` - 1 (`n` from 1), the same on every game. From a shared screen's code; in a match, tgg.random.

## C only

These functions are part of the C API and are not exposed to Luau scripts. See [Getting started with C mods](../native/quickstart.md) and [Using the curated API in C](../native/writing.md).

### tgg_session_set_name

```c
void tgg_session_set_name(const char* name);
```

`write` · `present` · since `1.0` · header [`tgg/session.h`](../../mods/include/tgg/session.h)

This game's player's name when they pick no Name Tag: their textures.gg name, say. NULL or "" for none. The port copies it.

### tgg_session_provide

```c
int tgg_session_provide(const tgg_session_provider* provider);
```

`write` · `present` · since `1.0` · header [`tgg/session.h`](../../mods/include/tgg/session.h)

A netplay mod opened a session (`provider`) or closed it (NULL). One at a time: returns 0, or -1 while another provider's session is open.

### tgg_session_posted

```c
void tgg_session_posted(int from, const void* data, int len);
```

`write` · `present` · since `1.0` · header [`tgg/session.h`](../../mods/include/tgg/session.h)

A netplay mod passes on another game's post (`from`, its place).

### tgg_session_match_offered

```c
void tgg_session_match_offered(const tgg_match* match);
```

`write` · `present` · since `1.0` · header [`tgg/session.h`](../../mods/include/tgg/session.h)

A netplay mod passes on the host's offer_match on every other game: the game plays `match` next, through its own menus.
