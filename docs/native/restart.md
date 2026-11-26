---
title: Restarting into a replay's mods
label: Replay restart
description: Relaunch the game with the exact mod set recorded in a replay.
---

# Restarting into a replay's mods

A replay plays back as it was played only with the mods it was played with, at the same
versions and settings. Every replay the recorder writes names them (`metadata.tgg.profile`),
and a Slippi replay's gecko codes map to the mods that reproduce them. When the running game
doesn't have them, a mod that plays replays can ask the game to restart into them for one
session, then come back. `tgg/restart.h` is the API.

`tgg`, which ships beside the game, does the work: it reads the replay, finds each mod on
textures.gg, asks the player before fetching anything that isn't official, downloads the
mods (and the game version, if the replay needs another) into a folder of their own, and
leaves the player's own mods folder alone.

## Asking

```c
#include "tgg/restart.h"

/* The player picked a replay on your screen */
if (tgg_restart_with("me.browser", path, "browser") != 0) {
    /* No tgg beside the game (a dev build): play it here as it is */
}
```

Then, each frame, `tgg_restart_poll` says where it is:

| State | What to do |
| --- | --- |
| `TGG_RESTART_WORKING` | Show `label`, and `bytes` of `total` when `total` isn't 0. `tgg_restart_cancel` stops it. |
| `TGG_RESTART_NEEDS_TRUST` | Ask the player about the publishers in `trust`, then `tgg_restart_trust(yes, remember)`. |
| `TGG_RESTART_NOT_NEEDED` | The running game already plays it as it was played: play it here. |
| `TGG_RESTART_FAILED` | Show `message`. |

When a restart is needed, the game relaunches with the replay's mods and the replay starts
at once. Nothing after that reaches the mod that asked: it isn't loaded in that game.

## Coming back

The replay player calls `tgg_restart_back` when the replay's match is over, or when the player
leaves it, and the player's own game starts again, past the intro. There,
`tgg_restarted("me.browser")` gives back the `then` the mod passed (`"browser"` above), so it
can open its screen where the player was:

```c
static void on_frame(void)
{
    static int done;
    const char* then = done ? NULL : tgg_restarted("me.browser");
    if (then == NULL) {
        done = 1;
    } else if (tgg_screen_open(&browser) == 0) {
        done = 1; /* the screen opens once the game is at a menu */
    }
}
TGG_ON(frame, on_frame);
```

`tgg.replay-browser` does all of this; read its `src/browser.c`.

## For tools

`tgg_restart_with` runs `tgg profile prepare <source> --machine` (`TGG_CLI` names another
`tgg`). The relaunched game gets `TGG_MODS_DIR` and `TGG_SETTINGS` for the profile's folder,
`TGG_REPLAY_PLAYER_FILE` for a replay, and `TGG_RETURN_*`, which `tgg_restart_back` reads to
start the player's own game again with what it had. The JSON lines `tgg` prints are in
the textures.gg repository's `docs/mod-profiles.md`.
