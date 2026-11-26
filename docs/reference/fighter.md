---
title: "Fighter"
label: "fighter"
description: "Read fighter state, action, position, percent, hitstun, and attributes, or modify fighters from simulation events."
---

A fighter: player slot * 2 + 1 for the follower of a pair (Nana). The same number on every machine, and safe to keep in state. A handle whose fighter is gone is no fighter: the calls that take one check it.

C handle type: `tgg_fighter` (`TGG_NO_FIGHTER` represents `nil`).

## Summary

| Member | Kind | Side | Summary |
| --- | --- | --- | --- |
| [`tgg.fighter.at`](#at) | function | `sim.luau` or `view.luau` | The fighter in player slot `port` (0 to 5), the follower of the pair when `follower` is nonzero, or `nil` when there isn't one now. |
| [`fighter.number`](#number) | property | `sim.luau` or `view.luau` | The handle's numeric id (0 to 11). |
| [`fighter.port`](#port) | property | `sim.luau` or `view.luau` | The fighter's player slot (0 to 5), or -1 for `nil`. |
| [`fighter.follower`](#follower) | property | `sim.luau` or `view.luau` | True for the follower of a pair (Nana). |
| [`fighter.character`](#character) | property | `sim.luau` or `view.luau` | The fighter's character as a content id (`"melee/fox"`). The follower of a pair has the pair's. |
| [`fighter.action`](#action) | property | `sim.luau` or `view.luau` | The action state, a `tgg.action.*`. |
| [`fighter.action_frame`](#action_frame) | property | `sim.luau` or `view.luau` | The frame of the action state's animation. |
| [`fighter.x`](#x) | property | `sim.luau` or `view.luau` | The position, in stage units. |
| [`fighter.y`](#y) | property | `sim.luau` or `view.luau` | The position, in stage units. |
| [`fighter.facing`](#facing) | property | `sim.luau` or `view.luau` | 1 facing right, -1 facing left. |
| [`fighter.grounded`](#grounded) | property | `sim.luau` or `view.luau` | True on the ground, 0 in the air. |
| [`fighter.speed_x`](#speed_x) | property | `sim.luau` or `view.luau` | Its own speed in the air: what it moves by from its own actions. |
| [`fighter.speed_y`](#speed_y) | property | `sim.luau` or `view.luau` | Its own vertical speed. |
| [`fighter.knockback_x`](#knockback_x) | property | `sim.luau` or `view.luau` | The speed knockback gives it. |
| [`fighter.knockback_y`](#knockback_y) | property | `sim.luau` or `view.luau` | The speed knockback gives it. |
| [`fighter.ground_speed`](#ground_speed) | property | `sim.luau` or `view.luau` | Its speed along the ground. |
| [`fighter.percent`](#percent) | property | `sim.luau` or `view.luau` | Its damage percent. |
| [`fighter.stocks`](#stocks) | property | `sim.luau` or `view.luau` | Stocks left. |
| [`fighter.shield`](#shield) | property | `sim.luau` or `view.luau` | The shield's health. |
| [`fighter.hitlag`](#hitlag) | property | `sim.luau` or `view.luau` | Frames of hitlag left. |
| [`fighter.jumps_used`](#jumps_used) | property | `sim.luau` or `view.luau` | Jumps used since it last touched the ground or a ledge, the first jump included. |
| [`fighter.jumps_max`](#jumps_max) | property | `sim.luau` or `view.luau` | Jumps it has in all, the first included. |
| [`fighter.cancel_press_age`](#cancel_press_age) | property | `sim.luau` or `view.luau` | Frames since L, R or Z was last pressed (up to 255), as the game counts them for L-canceling: a landing's lag is halved when it's below... |
| [`fighter.intangible`](#intangible) | property | `sim.luau` or `view.luau` | Frames left of the intangibility a ledge grab gives. |
| [`fighter.cpu`](#cpu) | property | `sim.luau` or `view.luau` | True while a computer player controls it. |
| [`fighter.out_of_play`](#out_of_play) | property | `sim.luau` or `view.luau` | True while it's out of play: KO'd and not back yet, or still entering the stage. |
| [`fighter.behaves_as`](#behaves_as) | property | `sim.luau` or `view.luau` | The content id of the fighter it behaves as: the same as `fighter.character` for the game's own fighters, the one an added fighter is... |
| [`fighter.controller`](#controller) | property | `sim.luau` or `view.luau` | The controller port (0 to 3) the fighter is on, or -1 for none. |
| [`fighter.stick_x`](#stick_x) | property | `sim.luau` or `view.luau` | The control stick the fighter acts on this frame, -1 to 1, after `fighter_input`. |
| [`fighter.stick_y`](#stick_y) | property | `sim.luau` or `view.luau` | The control stick the fighter acts on this frame, -1 to 1 (up positive), after `fighter_input`. |
| [`fighter.stick_prev_x`](#stick_prev_x) | property | `sim.luau` or `view.luau` | The control stick the fighter acted on the frame before, -1 to 1. |
| [`fighter.stick_prev_y`](#stick_prev_y) | property | `sim.luau` or `view.luau` | The control stick the fighter acted on the frame before, -1 to 1 (up positive). |
| [`fighter.cstick_x`](#cstick_x) | property | `sim.luau` or `view.luau` | The C-stick the fighter acts on this frame, -1 to 1, after `fighter_input`. |
| [`fighter.cstick_y`](#cstick_y) | property | `sim.luau` or `view.luau` | The C-stick the fighter acts on this frame, -1 to 1 (up positive), after `fighter_input`. |
| [`fighter.buttons`](#buttons) | property | `sim.luau` or `view.luau` | The buttons the fighter acts on this frame, as tgg.button.* bits, after `fighter_input`. As the game counts them: Z holds A too. |
| [`fighter.buttons_pressed`](#buttons_pressed) | property | `sim.luau` or `view.luau` | The buttons that went down this frame, as tgg.button.* bits, after `fighter_input`. In hitlag the game adds up the presses until hitlag... |
| [`fighter.trigger`](#trigger) | property | `sim.luau` or `view.luau` | How far the fighter's shield is pressed this frame, 0 to 1, after `fighter_input`. |
| [`fighter.stick_x_age`](#stick_x_age) | property | `sim.luau` or `view.luau` | Frames since the control stick's x last crossed the smash threshold (0 on the frame it crossed). A move that uses the press sets it to 254. |
| [`fighter.stick_y_age`](#stick_y_age) | property | `sim.luau` or `view.luau` | Frames since the control stick's y last crossed the smash threshold (0 on the frame it crossed). A move that uses the press sets it to 254. |
| [`fighter.stick_x_age_kept`](#stick_x_age_kept) | property | `sim.luau` or `view.luau` | Like `fighter.stick_x_age`, but no move resets it. |
| [`fighter.stick_y_age_kept`](#stick_y_age_kept) | property | `sim.luau` or `view.luau` | Like `fighter.stick_y_age`, but no move resets it. |
| [`fighter.on_platform`](#on_platform) | property | `sim.luau` or `view.luau` | True while the fighter stands on a platform it can drop through. |
| [`fighter:set_x`](#set_x) | method | `sim.luau` | Moves the fighter to `x`, as if it had moved there itself this frame. Held to -10000 to 10000. |
| [`fighter:set_y`](#set_y) | method | `sim.luau` | Moves the fighter to `y`, as if it had moved there itself this frame. Held to -10000 to 10000. |
| [`fighter:set_speed_x`](#set_speed_x) | method | `sim.luau` | Sets the fighter's own horizontal speed (not knockback), in units a frame, held to -1000 to 1000. |
| [`fighter:set_speed_y`](#set_speed_y) | method | `sim.luau` | Sets the fighter's own vertical speed (not knockback), in units a frame, up positive, held to -1000 to 1000. |
| [`fighter:set_percent`](#set_percent) | method | `sim.luau` | Sets the fighter's percent, 0 to 999, and the HUD's with it. |
| [`fighter:set_facing`](#set_facing) | method | `sim.luau` | Turns the fighter: 1 faces right, -1 left (the sign is what counts). |
| [`fighter:set_stocks`](#set_stocks) | method | `sim.luau` | Sets the stocks left of the fighter's player, 0 to 99. |
| [`fighter:enter_action`](#enter_action) | method | `sim.luau` | Puts the fighter in an action state the way the game itself enters it: `tgg.action.WAIT` on the ground, `tgg.action.FALL` in the air.... |
| [`fighter:set_intangible`](#set_intangible) | method | `sim.luau` | Makes the fighter intangible (hits pass through it) for at least `frames` more frames, as respawning does. |
| [`fighter:attribute`](#attribute) | method | `sim.luau` or `view.luau` | The fighter's own `attribute` (one of `tgg.attribute.*`): what `fighter:set_attribute` set this match, or else its character's. A metal... |
| [`fighter:set_attribute`](#set_attribute) | method | `sim.luau` | Sets the fighter's own `attribute` (one of `tgg.attribute.*`) for the rest of the match, held to 0 to 1000. A metal box, a bunny hood or a... |

## Lookup

### at

```luau
tgg.fighter.at(port: number, follower: boolean): Fighter?
```

`sim.luau` or `view.luau` · `read` · `sim` · since `1.0` · C: `tgg_fighter tgg_fighter_at(int port, int follower)`

The fighter in player slot `port` (0 to 5), the follower of the pair when `follower` is nonzero, or `nil` when there isn't one now.

## Properties

### number

```luau
fighter.number: number
```

`sim.luau` or `view.luau` · `read` · since `1.0`

The handle's number (0 to 11), matching the integer value of `tgg_fighter` in C.

### port

```luau
fighter.port: number
```

`sim.luau` or `view.luau` · `read` · `sim` · since `1.0` · C: `int tgg_fighter_port(tgg_fighter fighter)`

The fighter's player slot (0 to 5), or -1 for `nil`.

### follower

```luau
fighter.follower: boolean
```

`sim.luau` or `view.luau` · `read` · `sim` · since `1.0` · C: `int tgg_fighter_follower(tgg_fighter fighter)`

True for the follower of a pair (Nana).

### character

```luau
fighter.character: string?
```

`sim.luau` or `view.luau` · `read` · `sim` · since `1.0` · C: `const char* tgg_fighter_character(tgg_fighter fighter)`

The fighter's character as a content id (`"melee/fox"`). The follower of a pair has the pair's.

### action

```luau
fighter.action: number
```

`sim.luau` or `view.luau` · `read` · `sim` · since `1.0` · C: `int tgg_fighter_action(tgg_fighter fighter)`

The action state, a `tgg.action.*`.

### action_frame

```luau
fighter.action_frame: number
```

`sim.luau` or `view.luau` · `read` · `sim` · since `1.0` · C: `float tgg_fighter_action_frame(tgg_fighter fighter)`

The frame of the action state's animation.

### x

```luau
fighter.x: number
```

`sim.luau` or `view.luau` · `read` · `sim` · since `1.0` · C: `float tgg_fighter_x(tgg_fighter fighter)`

The position, in stage units.

### y

```luau
fighter.y: number
```

`sim.luau` or `view.luau` · `read` · `sim` · since `1.0` · C: `float tgg_fighter_y(tgg_fighter fighter)`

The position, in stage units.

### facing

```luau
fighter.facing: number
```

`sim.luau` or `view.luau` · `read` · `sim` · since `1.0` · C: `float tgg_fighter_facing(tgg_fighter fighter)`

1 facing right, -1 facing left.

### grounded

```luau
fighter.grounded: boolean
```

`sim.luau` or `view.luau` · `read` · `sim` · since `1.0` · C: `int tgg_fighter_grounded(tgg_fighter fighter)`

True on the ground, 0 in the air.

### speed_x

```luau
fighter.speed_x: number
```

`sim.luau` or `view.luau` · `read` · `sim` · since `1.0` · C: `float tgg_fighter_speed_x(tgg_fighter fighter)`

Its own speed in the air: what it moves by from its own actions.

### speed_y

```luau
fighter.speed_y: number
```

`sim.luau` or `view.luau` · `read` · `sim` · since `1.0` · C: `float tgg_fighter_speed_y(tgg_fighter fighter)`

Its own vertical speed.

### knockback_x

```luau
fighter.knockback_x: number
```

`sim.luau` or `view.luau` · `read` · `sim` · since `1.0` · C: `float tgg_fighter_knockback_x(tgg_fighter fighter)`

The speed knockback gives it.

### knockback_y

```luau
fighter.knockback_y: number
```

`sim.luau` or `view.luau` · `read` · `sim` · since `1.0` · C: `float tgg_fighter_knockback_y(tgg_fighter fighter)`

The speed knockback gives it.

### ground_speed

```luau
fighter.ground_speed: number
```

`sim.luau` or `view.luau` · `read` · `sim` · since `1.0` · C: `float tgg_fighter_ground_speed(tgg_fighter fighter)`

Its speed along the ground.

### percent

```luau
fighter.percent: number
```

`sim.luau` or `view.luau` · `read` · `sim` · since `1.0` · C: `float tgg_fighter_percent(tgg_fighter fighter)`

Its damage percent.

### stocks

```luau
fighter.stocks: number
```

`sim.luau` or `view.luau` · `read` · `sim` · since `1.0` · C: `int tgg_fighter_stocks(tgg_fighter fighter)`

Stocks left.

### shield

```luau
fighter.shield: number
```

`sim.luau` or `view.luau` · `read` · `sim` · since `1.0` · C: `float tgg_fighter_shield(tgg_fighter fighter)`

The shield's health.

### hitlag

```luau
fighter.hitlag: number
```

`sim.luau` or `view.luau` · `read` · `sim` · since `1.0` · C: `float tgg_fighter_hitlag(tgg_fighter fighter)`

Frames of hitlag left.

### jumps_used

```luau
fighter.jumps_used: number
```

`sim.luau` or `view.luau` · `read` · `sim` · since `1.0` · C: `int tgg_fighter_jumps_used(tgg_fighter fighter)`

Jumps used since it last touched the ground or a ledge, the first jump included.

### jumps_max

```luau
fighter.jumps_max: number
```

`sim.luau` or `view.luau` · `read` · `sim` · since `1.0` · C: `int tgg_fighter_jumps_max(tgg_fighter fighter)`

Jumps it has in all, the first included.

### cancel_press_age

```luau
fighter.cancel_press_age: number
```

`sim.luau` or `view.luau` · `read` · `sim` · since `1.0` · C: `int tgg_fighter_cancel_press_age(tgg_fighter fighter)`

Frames since L, R or Z was last pressed (up to 255), as the game counts them for L-canceling: a landing's lag is halved when it's below the window (`tgg_landing` in the fighter_land event).

### intangible

```luau
fighter.intangible: number
```

`sim.luau` or `view.luau` · `read` · `sim` · since `1.0` · C: `int tgg_fighter_intangible(tgg_fighter fighter)`

Frames left of the intangibility a ledge grab gives.

### cpu

```luau
fighter.cpu: boolean
```

`sim.luau` or `view.luau` · `read` · `sim` · since `1.0` · C: `int tgg_fighter_cpu(tgg_fighter fighter)`

True while a computer player controls it.

### out_of_play

```luau
fighter.out_of_play: boolean
```

`sim.luau` or `view.luau` · `read` · `sim` · since `1.0` · C: `int tgg_fighter_out_of_play(tgg_fighter fighter)`

True while it's out of play: KO'd and not back yet, or still entering the stage.

### behaves_as

```luau
fighter.behaves_as: string?
```

`sim.luau` or `view.luau` · `read` · `sim` · since `1.0` · C: `const char* tgg_fighter_behaves_as(tgg_fighter fighter)`

The content id of the fighter it behaves as: the same as `fighter.character` for the game's own fighters, the one an added fighter is built on for the others. Compare this, not the character, to check what a fighter can do.

### controller

```luau
fighter.controller: number
```

`sim.luau` or `view.luau` · `read` · `sim` · since `1.0` · C: `int tgg_fighter_controller(tgg_fighter fighter)`

The controller port (0 to 3) the fighter is on, or -1 for none. A fighter the computer plays has one too: `fighter.cpu` says whether the controller is read.

### stick_x

```luau
fighter.stick_x: number
```

`sim.luau` or `view.luau` · `read` · `sim` · since `1.0` · C: `float tgg_fighter_stick_x(tgg_fighter fighter)`

The control stick the fighter acts on this frame, -1 to 1, after `fighter_input`.

### stick_y

```luau
fighter.stick_y: number
```

`sim.luau` or `view.luau` · `read` · `sim` · since `1.0` · C: `float tgg_fighter_stick_y(tgg_fighter fighter)`

The control stick the fighter acts on this frame, -1 to 1 (up positive), after `fighter_input`.

### stick_prev_x

```luau
fighter.stick_prev_x: number
```

`sim.luau` or `view.luau` · `read` · `sim` · since `1.0` · C: `float tgg_fighter_stick_prev_x(tgg_fighter fighter)`

The control stick the fighter acted on the frame before, -1 to 1.

### stick_prev_y

```luau
fighter.stick_prev_y: number
```

`sim.luau` or `view.luau` · `read` · `sim` · since `1.0` · C: `float tgg_fighter_stick_prev_y(tgg_fighter fighter)`

The control stick the fighter acted on the frame before, -1 to 1 (up positive).

### cstick_x

```luau
fighter.cstick_x: number
```

`sim.luau` or `view.luau` · `read` · `sim` · since `1.0` · C: `float tgg_fighter_cstick_x(tgg_fighter fighter)`

The C-stick the fighter acts on this frame, -1 to 1, after `fighter_input`.

### cstick_y

```luau
fighter.cstick_y: number
```

`sim.luau` or `view.luau` · `read` · `sim` · since `1.0` · C: `float tgg_fighter_cstick_y(tgg_fighter fighter)`

The C-stick the fighter acts on this frame, -1 to 1 (up positive), after `fighter_input`.

### buttons

```luau
fighter.buttons: number
```

`sim.luau` or `view.luau` · `read` · `sim` · since `1.0` · C: `int tgg_fighter_buttons(tgg_fighter fighter)`

The buttons the fighter acts on this frame, as tgg.button.* bits, after `fighter_input`. As the game counts them: Z holds A too.

### buttons_pressed

```luau
fighter.buttons_pressed: number
```

`sim.luau` or `view.luau` · `read` · `sim` · since `1.0` · C: `int tgg_fighter_buttons_pressed(tgg_fighter fighter)`

The buttons that went down this frame, as tgg.button.* bits, after `fighter_input`. In hitlag the game adds up the presses until hitlag ends.

### trigger

```luau
fighter.trigger: number
```

`sim.luau` or `view.luau` · `read` · `sim` · since `1.0` · C: `float tgg_fighter_trigger(tgg_fighter fighter)`

How far the fighter's shield is pressed this frame, 0 to 1, after `fighter_input`. As the game counts it: L or R pressed all the way down is 1, and Z is a light press.

### stick_x_age

```luau
fighter.stick_x_age: number
```

`sim.luau` or `view.luau` · `read` · `sim` · since `1.0` · C: `int tgg_fighter_stick_x_age(tgg_fighter fighter)`

Frames since the control stick's x last crossed the smash threshold (0 on the frame it crossed). A move that uses the press sets it to 254.

### stick_y_age

```luau
fighter.stick_y_age: number
```

`sim.luau` or `view.luau` · `read` · `sim` · since `1.0` · C: `int tgg_fighter_stick_y_age(tgg_fighter fighter)`

Frames since the control stick's y last crossed the smash threshold (0 on the frame it crossed). A move that uses the press sets it to 254.

### stick_x_age_kept

```luau
fighter.stick_x_age_kept: number
```

`sim.luau` or `view.luau` · `read` · `sim` · since `1.0` · C: `int tgg_fighter_stick_x_age_kept(tgg_fighter fighter)`

Like `fighter.stick_x_age`, but no move resets it.

### stick_y_age_kept

```luau
fighter.stick_y_age_kept: number
```

`sim.luau` or `view.luau` · `read` · `sim` · since `1.0` · C: `int tgg_fighter_stick_y_age_kept(tgg_fighter fighter)`

Like `fighter.stick_y_age`, but no move resets it.

### on_platform

```luau
fighter.on_platform: boolean
```

`sim.luau` or `view.luau` · `read` · `sim` · since `1.0` · C: `int tgg_fighter_on_platform(tgg_fighter fighter)`

True while the fighter stands on a platform it can drop through.

## Methods

### set_x

```luau
fighter:set_x(x: number): ()
```

`sim.luau` · `write` · `sim` · `changes a match` · from [`tick`](events.md#tick), [`fighter_spawn`](events.md#fighter_spawn), [`fighter_update`](events.md#fighter_update), [`fighter_damaged`](events.md#fighter_damaged) · since `1.0` · C: `void tgg_fighter_set_x(tgg_fighter fighter, float x)`

Moves the fighter to `x`, as if it had moved there itself this frame. Held to -10000 to 10000.

### set_y

```luau
fighter:set_y(y: number): ()
```

`sim.luau` · `write` · `sim` · `changes a match` · from [`tick`](events.md#tick), [`fighter_spawn`](events.md#fighter_spawn), [`fighter_update`](events.md#fighter_update), [`fighter_damaged`](events.md#fighter_damaged) · since `1.0` · C: `void tgg_fighter_set_y(tgg_fighter fighter, float y)`

Moves the fighter to `y`, as if it had moved there itself this frame. Held to -10000 to 10000.

### set_speed_x

```luau
fighter:set_speed_x(speed: number): ()
```

`sim.luau` · `write` · `sim` · `changes a match` · from [`tick`](events.md#tick), [`fighter_spawn`](events.md#fighter_spawn), [`fighter_update`](events.md#fighter_update), [`fighter_damaged`](events.md#fighter_damaged) · since `1.0` · C: `void tgg_fighter_set_speed_x(tgg_fighter fighter, float speed)`

Sets the fighter's own horizontal speed (not knockback), in units a frame, held to -1000 to 1000.

### set_speed_y

```luau
fighter:set_speed_y(speed: number): ()
```

`sim.luau` · `write` · `sim` · `changes a match` · from [`tick`](events.md#tick), [`fighter_spawn`](events.md#fighter_spawn), [`fighter_update`](events.md#fighter_update), [`fighter_damaged`](events.md#fighter_damaged) · since `1.0` · C: `void tgg_fighter_set_speed_y(tgg_fighter fighter, float speed)`

Sets the fighter's own vertical speed (not knockback), in units a frame, up positive, held to -1000 to 1000.

### set_percent

```luau
fighter:set_percent(percent: number): ()
```

`sim.luau` · `write` · `sim` · `changes a match` · from [`tick`](events.md#tick), [`fighter_spawn`](events.md#fighter_spawn), [`fighter_update`](events.md#fighter_update), [`fighter_damaged`](events.md#fighter_damaged) · since `1.0` · C: `void tgg_fighter_set_percent(tgg_fighter fighter, float percent)`

Sets the fighter's percent, 0 to 999, and the HUD's with it.

### set_facing

```luau
fighter:set_facing(facing: number): ()
```

`sim.luau` · `write` · `sim` · `changes a match` · from [`tick`](events.md#tick), [`fighter_spawn`](events.md#fighter_spawn), [`fighter_update`](events.md#fighter_update), [`fighter_damaged`](events.md#fighter_damaged) · since `1.0` · C: `void tgg_fighter_set_facing(tgg_fighter fighter, float facing)`

Turns the fighter: 1 faces right, -1 left (the sign is what counts).

### set_stocks

```luau
fighter:set_stocks(stocks: number): ()
```

`sim.luau` · `write` · `sim` · `changes a match` · from [`tick`](events.md#tick), [`fighter_spawn`](events.md#fighter_spawn), [`fighter_update`](events.md#fighter_update), [`fighter_damaged`](events.md#fighter_damaged) · since `1.0` · C: `void tgg_fighter_set_stocks(tgg_fighter fighter, int stocks)`

Sets the stocks left of the fighter's player, 0 to 99.

### enter_action

```luau
fighter:enter_action(action: number): boolean
```

`sim.luau` · `write` · `sim` · `changes a match` · from [`tick`](events.md#tick), [`fighter_spawn`](events.md#fighter_spawn), [`fighter_update`](events.md#fighter_update), [`fighter_damaged`](events.md#fighter_damaged) · since `1.0` · C: `int tgg_fighter_enter_action(tgg_fighter fighter, int action)`

Puts the fighter in an action state the way the game itself enters it: `tgg.action.WAIT` on the ground, `tgg.action.FALL` in the air. Returns 0, changing nothing, for any other state, or one that doesn't fit where the fighter is.

### set_intangible

```luau
fighter:set_intangible(frames: number): ()
```

`sim.luau` · `write` · `sim` · `changes a match` · from [`tick`](events.md#tick), [`fighter_spawn`](events.md#fighter_spawn), [`fighter_update`](events.md#fighter_update), [`fighter_damaged`](events.md#fighter_damaged) · since `1.0` · C: `void tgg_fighter_set_intangible(tgg_fighter fighter, int frames)`

Makes the fighter intangible (hits pass through it) for at least `frames` more frames, as respawning does. A longer timer it already has stays.

### attribute

```luau
fighter:attribute(attribute: number): number
```

`sim.luau` or `view.luau` · `read` · `sim` · since `1.0` · C: `float tgg_fighter_attribute(tgg_fighter fighter, int attribute)`

The fighter's own `attribute` (one of `tgg.attribute.*`): what `fighter:set_attribute` set this match, or else its character's. A metal box, a bunny hood or a size change changes the number the game uses but not this one. 0 for one that isn't on the list.

### set_attribute

```luau
fighter:set_attribute(attribute: number, value: number): ()
```

`sim.luau` · `write` · `sim` · `changes a match` · from [`tick`](events.md#tick), [`fighter_spawn`](events.md#fighter_spawn), [`fighter_update`](events.md#fighter_update), [`fighter_damaged`](events.md#fighter_damaged) · since `1.0` · C: `void tgg_fighter_set_attribute(tgg_fighter fighter, int attribute, float value)`

Sets the fighter's own `attribute` (one of `tgg.attribute.*`) for the rest of the match, held to 0 to 1000. A metal box, a bunny hood or a size change still changes it the way they do. Every fighter starts the next match with its character's again.
