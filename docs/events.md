# Events

An event is a point in the game where it calls into mods. You subscribe with `TGG_ON`, and
the compiler checks your function against the event's signature:

```c
#include "tgg/events.h"

static void on_damage(Fighter_GObj* gobj, tgg_damage* dmg)
{
    dmg->amount *= 1.5f;
}
TGG_ON(fighter_damage, on_damage);
```

[`tgg/events.h`](../mods/include/tgg/events.h) is the source of truth: every event, its
parameters, and the `tgg_*` structs.

## The rules

- **Notify or adjust.** A `const` pointer is for reading. A pointer to a `tgg_*` struct is
  yours to change, and the game uses what's in it after every subscriber has run.
- **Load order.** Subscribers run in mod load order: built-in modules first, then mods by
  id, with every mod after the mods it depends on. Each subscriber sees the previous one's
  changes.
- **Fixed at load.** Subscriptions come from records, so they can't be added or removed
  while the game runs.
- **Sim or present.** Sim events run inside the game's logic frame and again whenever
  frames are re-run after a rollback. Present events run once per displayed frame and never
  during a re-run. See [state and rollback](state-and-rollback.md).
- **Free when unused.** An event nobody subscribes to costs the game a check of a count.

## Every event

| Event | Phase | Parameters | Adjusts |
|---|---|---|---|
| [`tick`](#tick) | sim | none | |
| [`frame`](#frame) | present | none | |
| [`match_start`](#match_start) | sim | `const StartMeleeData* data` | |
| [`match_end`](#match_end) | sim | none | |
| [`pad_read`](#pad_read) | sim | `tgg_pads* pads` | every port's input |
| [`fighter_spawn`](#fighter_spawn) | sim | `Fighter_GObj* gobj` | |
| [`fighter_input`](#fighter_input) | sim | `Fighter_GObj* gobj, tgg_input* input` | sticks |
| [`fighter_update`](#fighter_update) | sim | `Fighter_GObj* gobj` | |
| [`fighter_turn`](#fighter_turn) | sim | `Fighter_GObj* gobj, tgg_turn* turn` | smash turn |
| [`fighter_check`](#fighter_check) | sim | `Fighter_GObj* gobj, tgg_check* check` | pass or fail |
| [`fighter_damage`](#fighter_damage) | sim | `Fighter_GObj* gobj, tgg_damage* dmg` | damage |
| [`fighter_damaged`](#fighter_damaged) | sim | `Fighter_GObj* gobj, const tgg_damage* dmg` | |

The `Fighter_GObj*` is the fighter's game object. `GET_FIGHTER(gobj)` (from
`melee/ft/inlines.h`) gets its `Fighter` struct (`melee/ft/types.h`).

### tick

Each logic frame, before the game's objects run, in every scene: menus too, not only
matches. Use it for per-frame simulation work. Check `tgg_in_match()` if you only care
about matches.

### frame

Once per displayed frame, before the next one starts. It never runs during a re-run, so it's
the place for anything that only reads or reports, like logging or timing, and anything
that must happen once.

### match_start

A match of any mode is set up, before its first frame. `data` is the match's setup
(`StartMeleeData`, `melee/mn/types.h`): rules, stage and players. Reset your
per-match state here.

### match_end

A match scene is leaving, after GAME! or a quit. `tgg_in_match()` is still nonzero while
it runs.

### pad_read

Each logic frame, in every scene, right after the game reads its controllers and before
anything acts on them. Change what `pads` points at and the frame runs on your input: a
recording, a script, a remote player's.

```c
typedef struct tgg_pads {
    HSD_PadStatus* status;   /* [4], by port: what the frame uses (HSD_PadMasterStatus) */
    PADStatus* raw;          /* [4], by port: the controller reports it was made from */
} tgg_pads;
```

Both are arrays of four in the game's own memory, indexed by port (0 is port 1).

- `status` is what the rest of the frame reads, from the menus to every fighter: buttons,
  sticks and triggers both in raw units (`stickX`, `analogL`) and from -1 to 1 (`nml_stickX`,
  0 to 1 for `nml_analogL`), already clamped and scaled (`HSD_PadStatus`,
  `sysdolphin/baselib/controller.h`).
- `raw` is what the controller reported, before the game clamped and scaled it (`PADStatus`,
  `dolphin/pad.h`): the pad queue entry the game just read. UCF reads raw sticks from it,
  so a mod that replaces a port's input sets both. The game doesn't process `raw` again:
  `HSD_PadRenewMasterStatus` (`controller.c`) shows how it turns a report into `status`.
- Set `button`, and leave `trigger`, `release` and `repeat`: after every subscriber, wherever
  `button` changed, the game works them out again from it, as it does when it reads a report.
- `err` is nonzero for a port with no controller; set it to 0 for a port you play.

It's part of the simulation. When frames are run again (rollback), the input for each frame
is read again, so a mod that plays input from a recording keeps its place in the recording
in `TGG_STATE` ([state and rollback](state-and-rollback.md)) and gives every frame its own
input. Synctest re-runs each frame from just after this event, with the input it left.

### fighter_spawn

A fighter appears: at the start of a match, and after each KO.

### fighter_input

A fighter's controller input was read this frame and is about to be acted on. `input`
holds the control stick and C-stick, each axis from -1 to 1, as the game read them (or as a
computer player set them). Change them and the fighter acts on your values. The fighter's
state and its input timers are already set for the frame.

```c
typedef struct tgg_input {
    float stick_x, stick_y;
    float cstick_x, cstick_y;
} tgg_input;
```

UCF's 1.0 cardinals snap the sticks here ([`ucf.c`](../mods/builtin/ucf.c)).

### fighter_update

After the game updates a fighter each frame (`Fighter_procUpdate`, in
`melee/ft/fighter.c`).

### fighter_turn

A fighter in a tilt turn that hasn't turned yet checks its input. Its facing is already the
direction it's turning to. Set `turn->smash` to nonzero to make it a smash turn: the fighter
turns now and dashes back if its stick still points the new way. UCF's dashback fix is this.

### fighter_check

The game is about to decide one of its own input checks, at the point it decides it: the
check's other conditions have already passed. `check->kind` says which check, and
`check->pass` is what the game decided. Change `pass` to overrule it.

| `kind` | The check | `pass` means |
|---|---|---|
| `TGG_CHECK_SDI` | smash DI in hitlag | the stick moved within the SDI window |
| `TGG_CHECK_SHIELD_SDI` | the same on a shield, along the floor, from the x axis alone | the same |
| `TGG_CHECK_TUMBLE_FALL` | a sideways stick ending tumble | the stick crossed within the window |
| `TGG_CHECK_SQUAT_RELEASE` | the crouch's release | the stick is no longer held down enough |
| `TGG_CHECK_PLATFORM_DROP` | shield held, stick down, dropping through a platform | the stick is at or below the threshold |

### fighter_damage

Before damage is added to a fighter's percent. Change `dmg->amount` to change the percent
added, or set it to 0 to cancel it. Knockback still comes from the hit itself. Damage the
fighter can't take at the moment isn't reported.

```c
typedef struct tgg_damage {
    float amount;       /* the percent to add */
    HSD_GObj* source;   /* the object whose hit dealt it, or NULL */
} tgg_damage;
```

`source` is the fighter, item or stage hazard whose hit it was, or `NULL` for damage that
isn't from a hit.

### fighter_damaged

After the damage was added, with what was added. The fighter's percent already includes
it.

## Missing an event?

Use a [hook](hooks.md) in the meantime. Events get added where real mods need them, and a
hook several mods need is a good sign one belongs there.
