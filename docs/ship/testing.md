---
title: Testing
label: Testing
description: Validate scripts offline with tgg-script, drive headless matches and input scripts, run synctest, and test online modes locally.
---

Test your mod without clicking through menus every time: run static checks offline, boot straight into a headless match, verify rollback determinism with synctest, and launch two local instances for online modes.

## Offline checks with `tgg-script`

The SDK includes `tgg-script` (`"$(tgg sdk path)/tools/tgg-script"`), which embeds the exact same Luau loader and runtime as the game:

```sh
TGG_SCRIPT="$(tgg sdk path)/tools/tgg-script"

# Static scan, phase/event rules, netplay class, and 32-bit float warnings
"$TGG_SCRIPT" check .

# Run tick handlers for 600 frames twice each from saved state to check determinism and budget
"$TGG_SCRIPT" run .

# Print the manifest metadata tgg mod build records (class, min API, capabilities)
"$TGG_SCRIPT" pack .
```

`tgg mod build` runs the same validation before writing the `.zip` package.

## Headless runs

Set `TGG_HEADLESS=1` to run tgg-melee with no window, no display server, and no GPU. Drawing runs with no GPU submission while GX state updates keep camera and on-screen checks matching a visible run, and audio is muted unless `SDL_AUDIODRIVER` picks a device.

Combine with `TGG_UNPACED=1` and `TGG_EXIT_FRAME=<n>` to run matches flat out and exit cleanly after `n` displayed frames:

```sh
TGG_HEADLESS=1 TGG_UNPACED=1 TGG_SYNC_DISC=1 \
  TGG_BOOT_MATCH=fox:cpu,marth:cpu,31 \
  TGG_EXIT_FRAME=3000 \
  tgg mod dev
```

`TGG_SYNC_DISC=1` finishes disc reads on the next frame so timings stay repeatable on busy machines.

## Starting a match without the menus

`TGG_BOOT_MATCH` jumps straight into a VS match, skipping the intro, title screen, and character/stage select (and creating a save automatically in a fresh data folder):

```sh
TGG_BOOT_MATCH=fox,marth,31 tgg mod dev
```

- **Fighters:** character name (`fox`, `falco`, `marth`, `puff`, `doc`, `ganon`, `popo`, ...), `CharacterKind` number, or added fighter content id (`me.heavy-mario/heavy-mario`).
- **CPU and costumes:** append `:cpu` (level 9) or `:cpu5` (levels 1 to 9), and `:c0`..`:c5` for costume index (`puff:cpu7:c2`).
- **Stage:** `StKind` number (for example, `31` is Battlefield, `32` is Final Destination, `8` is Yoshi's Story, `2` is Fountain of Dreams, `3` is Pokemon Stadium, `28` is Dream Land).
- **3 or 4 players:** append extra fighters after the stage (`fox,marth,31,falco:cpu,peach:cpu`).
- **Rules:** override defaults with `TGG_VS_MODE=1` (stock), `TGG_VS_STOCKS=4`, `TGG_VS_TIME=8`, `TGG_VS_ITEMS=-1` (off), `TGG_VS_TEAMS=1`, and `TGG_RNG_SEED=<n>`.

`TGG_BOOT_MATCH` takes precedence over `tgg.control.boot_match` and `tgg.control.boot_mode`.

## Input scripts

Drive menus, screens, or matches automatically with `TGG_INPUT_SCRIPT=<file>`. Each line sets a controller's state from that displayed frame until the next line for the same port:

```text
# frame  [port]  buttons and sticks
120 P1
125 P1 START
130 P1
240 P1 DOWN
244 P1
250 P1 A
254 P1
```

- Port defaults to `P1` (`P2`..`P4` for other ports).
- Buttons: `A B X Y Z L R START UP DOWN LEFT RIGHT`.
- Sticks: `SX`, `SY`, `CX`, `CY` from `-128` to `127`.
- A line with no buttons releases everything; `#` starts a comment.
- A controller's first line connects it, so send an empty line a few frames before pressing its first button (`120 P1`).
- Input scripts feed both match input and viewer input (`tgg.input.menu()`, `tgg.input.controller()`), so you can test custom screens headless.

## Checking rollback with synctest

`TGG_SYNCTEST=1` saves state before every match logic frame, runs the frame, restores the snapshot, runs it again, and compares checksums (frame counter, RNG, fighters, items, and every mod's `tgg.state`):

```sh
TGG_HEADLESS=1 TGG_UNPACED=1 TGG_SYNC_DISC=1 \
  TGG_BOOT_MATCH=fox:cpu,marth:cpu,31 \
  TGG_SYNCTEST=1 TGG_EXIT_FRAME=3000 \
  tgg mod dev
```

```text
synctest: 2661 frames re-run, 0 mismatched, 208 skipped (0 waited for the display, 208 moved disc, ARAM, card or alarm state)
synctest: me.my-rule changes the game (first at frame 412: fighters), 120 frames checked
synctest: me.my-hud doesn't change the game, 120 frames checked
```

- `0 mismatched` confirms your `sim.luau` state rolls back cleanly.
- If a mismatch reports `mod state`, check that your script does not depend on anything outside `state` or non-deterministic inputs.
- To verify a failure is in your mod rather than the game, run the same match with `TGG_MODS_DIR=/nonexistent`.
- For deeper multi-frame rollback tests, use `TGG_ROLLBACK_TEST=7` (rolls back 7 frames before every frame) or `TGG_JITTER=<seed>` (injects timing jitter).

## Profiling and environment variables

| Variable | Effect |
| --- | --- |
| `TGG_SCRIPT_STATS=1` | Prints per-frame script timing, safepoint peaks, save/restore time, and `state` byte size on exit |
| `TGG_DRAW_TRACE=<file>` | Logs every `tgg.draw.*` call per displayed frame to verify visual output diffs |
| `TGG_SKIP_INTRO=1` | Skips the opening movie and auto-creates a save in a fresh data folder |
| `TGG_FRAME_TRACE=1` | Prints the frame number every 300 frames |
| `TGG_CPU_GPU=1` | Allows software Vulkan (such as lavapipe) for off-screen screenshot runs |
| `SDL_AUDIODRIVER=dummy` | Mutes audio |
| `TGG_SET="id:key=val"` | Overrides mod settings for one run without editing `settings.json` |
| `TGG_MODS_DIR=<dir>` | Loads mods from a custom folder instead of the default mods folder |

## Testing two local games

To test a shared online mode (see [Online modes](../guides/online-modes.md)) on one machine without waiting on another player, launch two instances with separate data folders so their saves and settings do not collide:

```sh tab="Instance 1 (host)"
HOME=/tmp/tgg-p1 XDG_DATA_HOME=/tmp/tgg-p1/data \
  SDL_AUDIODRIVER=dummy tgg mod dev
```

```sh tab="Instance 2 (guest)"
HOME=/tmp/tgg-p2 XDG_DATA_HOME=/tmp/tgg-p2/data \
  SDL_AUDIODRIVER=dummy tgg mod dev
```

Install the same gameplay mods (and netplay mod) in both instances, host a room from Instance 1, join from Instance 2, and open your shared screen from the host's main menu. Both windows receive lockstep ticks and verify `state` hashes before every match and every 30 shared ticks.

## Related

- [Debugging](debugging.md): reading logs, hot-reload errors, and refusal messages.
- [State and rollback](../concepts/state.md): keeping `sim.luau` deterministic.
- [Online modes](../guides/online-modes.md): building shared screens that play online.
