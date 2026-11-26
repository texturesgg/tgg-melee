---
title: "Save"
label: "save"
description: "Read and change VS rules, random stage switch toggles, and unlocks on the save."
---

The save's settings and unlocks: the VS rules the rules screen starts from, the item switch, the Random Stage Switch list, and unlocking everything. These change what the menus offer, not a match being played. The save comes from the memory card at boot: change it from `save_loaded` ([events](events.md#save_loaded)), and set other default rules from `rules_reset`.

## Summary

| Member | Side | Summary |
| --- | --- | --- |
| [`tgg.save.rule`](#rule) | `view.luau` | A rule's value in the save, a `tgg.rule.*`: `tgg.rule.STOCKS` is the stock count, `tgg.rule.DAMAGE_RATIO` tenths (10 is 1.0)... |
| [`tgg.save.set_rule`](#set_rule) | `view.luau` | Sets a rule in the save, as the rules screen would. |
| [`tgg.save.rule_default`](#rule_default) | `view.luau` | A rule's value in a new save: a save whose value is still this one most likely never had it changed. |
| [`tgg.save.random_stage`](#random_stage) | `view.luau` | True when the Random Stage Switch list has the stage on: random picks choose among those. |
| [`tgg.save.set_random_stage`](#set_random_stage) | `view.luau` | Turns a stage on or off in the Random Stage Switch list. |
| [`tgg.save.random_stages_untouched`](#random_stages_untouched) | `view.luau` | True while the Random Stage Switch list is a new save's, every stage on. |
| [`tgg.save.unlock_all`](#unlock_all) | `view.luau` | Unlocks every character, stage, option and trophy, as the game's debug build does. True when the save had something still locked. |

## Functions

### rule

```luau
tgg.save.rule(rule: number): number
```

`view.luau` · `read` · `present` · since `1.0` · C: `int tgg_save_rule(int rule)`

A rule's value in the save, a `tgg.rule.*`: `tgg.rule.STOCKS` is the stock count, `tgg.rule.DAMAGE_RATIO` tenths (10 is 1.0), `tgg.rule.ITEM_FREQUENCY` -1 for items off and 0 to 4 from very low to very high. -1 for an unknown rule.

### set_rule

```luau
tgg.save.set_rule(rule: number, value: number): ()
```

`view.luau` · `write` · `present` · since `1.0` · C: `void tgg_save_set_rule(int rule, int value)`

Sets a rule in the save, as the rules screen would.

### rule_default

```luau
tgg.save.rule_default(rule: number): number
```

`view.luau` · `read` · `present` · since `1.0` · C: `int tgg_save_rule_default(int rule)`

A rule's value in a new save: a save whose value is still this one most likely never had it changed.

### random_stage

```luau
tgg.save.random_stage(stage: string): boolean
```

`view.luau` · `read` · `present` · since `1.0` · C: `int tgg_save_random_stage(const char* stage)`

True when the Random Stage Switch list has the stage on: random picks choose among those.

### set_random_stage

```luau
tgg.save.set_random_stage(stage: string, on: boolean): ()
```

`view.luau` · `write` · `present` · since `1.0` · C: `void tgg_save_set_random_stage(const char* stage, int on)`

Turns a stage on or off in the Random Stage Switch list.

### random_stages_untouched

```luau
tgg.save.random_stages_untouched(): boolean
```

`view.luau` · `read` · `present` · since `1.0` · C: `int tgg_save_random_stages_untouched(void)`

True while the Random Stage Switch list is a new save's, every stage on.

### unlock_all

```luau
tgg.save.unlock_all(): boolean
```

`view.luau` · `write` · `present` · since `1.0` · C: `int tgg_save_unlock_all(void)`

Unlocks every character, stage, option and trophy, as the game's debug build does. True when the save had something still locked.
