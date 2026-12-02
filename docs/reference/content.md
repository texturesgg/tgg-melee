---
title: "Content"
label: "content"
description: "List installed characters and stages and look up costumes and stage display names."
---

Characters, costumes and stages by content id: the game's own ("melee/fox", "melee/battlefield") and those mods add.

## Summary

| Member | Side | Summary |
| --- | --- | --- |
| [`tgg.content.stages`](#stages) | `sim.luau` or `view.luau` | Every stage there is, its own and the mods' added ones, as content ids ("melee/battlefield"). |
| [`tgg.content.characters`](#characters) | `sim.luau` or `view.luau` | Every character there is, its own and the mods' added ones, as content ids ("melee/fox"). |
| [`tgg.content.resolve_file`](#resolve_file) | `sim.luau` or `view.luau` | Resolves a disc filename ("PlFxOr.dat", "GrPs.dat") against the game's tables: returns ("costume", character_id, costume_slot), ("stage"... |
| [`tgg.content.costume`](#costume) | `sim.luau` or `view.luau` |  |
| [`tgg.content.stage_name`](#stage_name) | `sim.luau` or `view.luau` |  |

## Functions

### stages

```luau
tgg.content.stages(): { string }
```

`sim.luau` or `view.luau` · since `1.0`

Every stage there is, its own and the mods' added ones, as content ids ("melee/battlefield").

### characters

```luau
tgg.content.characters(): { string }
```

`sim.luau` or `view.luau` · since `1.0`

Every character there is, its own and the mods' added ones, as content ids ("melee/fox").

### resolve_file

```luau
tgg.content.resolve_file(disc_path: string): (string?, string?, number?)
```

`sim.luau` or `view.luau` · since `1.0`

Resolves a disc filename ("PlFxOr.dat", "GrPs.dat") against the game's tables: returns ("costume", character_id, costume_slot), ("stage", stage_id, nil), or nil for other files.

### costume

```luau
tgg.content.costume(player: number): string?
```

`sim.luau` or `view.luau` · `read` · `sim` · since `1.0` · C: `const char* tgg_content_costume(int player)`



### stage_name

```luau
tgg.content.stage_name(id: string): string?
```

`sim.luau` or `view.luau` · `read` · `sim` · since `1.0` · C: `const char* tgg_content_stage_name(const char* id)`



## C only

These functions are part of the C API and are not exposed to Luau scripts. See [Getting started with C mods](../native/quickstart.md) and [Using the curated API in C](../native/writing.md).

### tgg_content_character_count

```c
int tgg_content_character_count(void);
```

`read` · `sim` · since `1.0` · header [`tgg/content.h`](../../mods/include/tgg/content.h)



### tgg_content_character_id

```c
const char* tgg_content_character_id(int number);
```

`read` · `sim` · since `1.0` · header [`tgg/content.h`](../../mods/include/tgg/content.h)



### tgg_content_character_number

```c
int tgg_content_character_number(const char* id);
```

`read` · `sim` · since `1.0` · header [`tgg/content.h`](../../mods/include/tgg/content.h)



### tgg_content_costume_pick

```c
int tgg_content_costume_pick(int player, const char* id);
```

`write` · `present` · since `1.0` · header [`tgg/content.h`](../../mods/include/tgg/content.h)



### tgg_content_stage_count

```c
int tgg_content_stage_count(void);
```

`read` · `sim` · since `1.0` · header [`tgg/content.h`](../../mods/include/tgg/content.h)



### tgg_content_stage_id

```c
const char* tgg_content_stage_id(int number);
```

`read` · `sim` · since `1.0` · header [`tgg/content.h`](../../mods/include/tgg/content.h)



### tgg_content_stage_number

```c
int tgg_content_stage_number(const char* id);
```

`read` · `sim` · since `1.0` · header [`tgg/content.h`](../../mods/include/tgg/content.h)



### tgg_content_hash

```c
uint64_t tgg_content_hash(void);
```

`read` · `present` · since `1.0` · header [`tgg/content.h`](../../mods/include/tgg/content.h)


