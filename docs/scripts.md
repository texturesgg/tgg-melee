# Script mods

A script mod is Luau source the game runs in a sandbox. There's no library and no build, and
the same files work on every platform.

```text
me.combo-counter/
  manifest.json      "script": true
  .luaurc            the editor's @tgg alias (below)
  scripts/
    sim.luau         optional: runs in the simulation, every logic frame and every re-run
    view.luau        optional: runs once per shown frame
    *.luau           other files, pulled in with require("./name")
```

```json
{
  "api": "tgg-melee/1",
  "id": "me.combo-counter",
  "version": "1.0.0",
  "script": true
}
```

`tgg mod new my-mod` starts one, from a template that already runs: a rule (`--template
rule`), something drawn over the game (`hud`) or a menu entry and its screen (`screen`).

## When to write C

Write a script unless the mod needs one of these:

- patching a game function (a hook or a replacement)
- the game's own headers and types (the game tier)
- sockets, or files outside the mod's data folder
- something the curated table can't express yet

A native C mod needs a build for every platform and a manual review. When the reason is the
last one, asking for the API is often the better fix:
[open an issue](https://github.com/texturesgg/texturesgg/issues/new).
`tgg mod new --native` starts a C mod.

## The API

```lua
--!strict
local tgg = require("@tgg")

local state = tgg.state({ landings = 0 })

tgg.on.fighter_land(function(fighter, land)
    if land.press_age < land.window then
        state.landings += 1
    end
end)
```

The API is the C one ([curated.md](curated.md), whose Script column gives each call's name
here), made from the same table:

- **Events:** `tgg.on.<event>(fn)` watches an event. `tgg.change.<event>(fn)` watches it with
  its struct to change, for the events that have something to change: set `dmg.amount` in a
  `tgg.change.fighter_damage` handler and the game uses it. Each handler sees the one before's
  change, in load order, C mods and scripts together: mods by id, byte by byte, each after
  the mods it depends on ([manifest.md](manifest.md)). So `me.no-shield` changes the buttons
  before `tgg.ucf` sees them, and `zz.remap` after. A struct argument is a table of its
  fields; in a `tgg.on` handler it's read-only.
- **Handles:** fighters, players and items are handles, not numbers. A handle's reads are
  properties (`fighter.percent`, `fighter.grounded`) and its writes are methods
  (`fighter:set_percent(0)`). `tgg.fighter.at(port, follower)` is the fighter in a slot,
  and `fighter.number` the number C has. Handles compare with `==`, work as table keys,
  and go in `state`. No fighter is `nil`.
- **The rest** is in namespaces: `tgg.stage.camera_left()`, `tgg.mode.current()`,
  `tgg.random(6)`.
- **Constants:** `tgg.mode.VS`, `tgg.action.WAIT`, `tgg.check.OFFSCREEN_DAMAGE`.
- **Snapshots:** `tgg.snapshot.save()` keeps the match as it is (nil outside a match or
  online), `tgg.snapshot.load(s)` puts it back (`tgg.snapshot.OK`, or why not), and
  `tgg.snapshot.free(s)` lets it go; one nothing refers to is freed too, in time. A mod holds
  up to 32 at once, and saving a 33rd is an error. `view.luau` only; the
  official `tgg.save-states` (texturesgg/mods, `save-states/`) is the whole feature.
- Numbers going to the game are checked: a whole number where C takes an `int`, a finite one
  where it takes a `float` (rounded to 32 bits, as the game holds it), a boolean for a
  boolean. A wrong one is an error at that line.
- `tgg.log(text)`, and `tgg.f32(x)` to round a number the way the game would hold it. UCF
  (texturesgg/mods, `ucf/`) does the game's 32-bit arithmetic this way, and `ucf-compare`
  checks it against the C it replaced on every stick value. `tgg-script check` warns when a
  game float is compared with a decimal 32 bits can't hold, as in `fighter.x < 0.8`. The
  game's C compares with `0.8f`, so write `tgg.f32(0.8)`.
- `tgg.post(value)` in `sim.luau` gives `view.luau`'s `tgg.on.posted` the value once, when
  its frame is final (see View scripts).

`require("@tgg")` gives the same table as the global `tgg`. Use the require: it's what the
editor types.

## What a script uses, and its class

The game reads each file before it runs and lists what it names: every event it watches with
`tgg.on.<event>` or changes with `tgg.change.<event>`, every `tgg.` call and constant, and
every handle method. A script gets exactly that list, nothing more. So:

- `tgg` is used only as `tgg.<name>`: not stored in another variable or indexed with `[...]`.
- `require` takes `"./file"`, a file beside it in `scripts/`, or `"@tgg"` kept in a local.
- `_G`, `getfenv` and `setfenv` aren't there.
- A call for the other file is refused: `tgg.draw.*` in `sim.luau`, `tgg.random` in
  `view.luau`.
- A call written straight in a handler it does nothing in is refused, with the events it
  works in: `fighter:set_percent` inside `tgg.change.fighter_damage(function ... end)`. Called
  through a function of your own, it's an error at that line when it runs.

The class follows from the list, and the log says why:

```text
mods: me.double-damage: gameplay (changes fighter_damage, sim.luau:2)
mods: me.combo-counter: display
```

- **gameplay:** it changes an event that reaches a match, or calls something that does
  (`tgg.random`, `fighter:set_percent`). It counts toward the mod-set id, which hashes its
  files.
- **display:** anything else. It can't change a match, because it was never handed a way to.
- **offline:** `"class": "offline"` in the manifest. It's off during netplay.

## Sim scripts and `state`

**Top-level variables are constants. Everything that changes between frames is in `state`.**

- `tgg.state(defaults)` is called once, at the top of `sim.luau`. It holds numbers,
  booleans, strings, handles and tables of those, with string, number, boolean or handle
  keys, up to 64 KB.
- The game writes `state` out before every save and checksum, and rebuilds it after every
  restore and at the start of every logic frame. A rollback puts it back, and both machines
  compare it.
- Assigning to a top-level variable from a function is refused when the file is read.
- Once `sim.luau` has loaded, every table its functions can reach is frozen, except `state`.
  Changing one is an error at that line.
- `math.random`, `os`, `debug`, `coroutine`, `collectgarbage` and the clock aren't there. Math
  gives the same bits on every platform.

## View scripts

`view.luau` runs once per shown frame and never in a re-run, so its own variables are its own:
counters, timers and animations live in plain locals.

- `tgg.state(defaults)` in `view.luau` is a read-only copy of `sim.luau`'s state, as of the
  last logic frame. Give it the same defaults (a module both files `require`) so the editor
  types it. It's copied only on a frame that reads it after the sim ran.
- `tgg.on.advance` runs before each logic frame, never in a re-run. `tgg.frame()` is the
  frame being run and `tgg.frame_final()` the newest frame no rollback can change.
- To count something once, `sim.luau` calls `tgg.post(value)` and `view.luau` gets the value
  in `tgg.on.posted(function(value) ... end)`, once, when the frame it was posted on is final.
  A rollback takes back the posts of the frames it runs again, and the re-runs post them
  again. With rollback off, a post is final at the next frame. The value is anything `state`
  holds, up to 4 KB, and a post is kept 600 frames, 256 at a time. The L-cancel trainer
  (texturesgg/mods, `lcancel-trainer/`) posts each landing's result.
- `tgg.on.frame` runs once per shown frame, and `tgg.on.hud_draw` draws over the match.
- `tgg.on.init` runs once at startup, after the mod's settings are read, where a C mod's
  `TGG_INIT` runs: the place for `tgg.control.boot_mode` and anything else that needs a
  setting before the game starts. The rest of the top level runs earlier, with the settings
  at their defaults.

## Settings

A script mod's settings are in its manifest, and show on the Mods page as a C mod's do:

```json
"settings": [
  { "key": "where", "label": "Show it", "choices": ["Training Mode", "Every match"],
    "default": "Training Mode", "local": true },
  { "key": "rate", "label": "Show the rate", "default": true, "local": true },
  { "key": "size", "label": "Size", "default": 20, "min": 10, "max": 40 }
]
```

A default that's a boolean makes a switch, a number a value between `min` and `max`, and
`choices` a list. `tgg.settings.<key>` reads one: a boolean, a number, or the choice's text.
`"local": true` keeps a setting out of the mod-set id, for one that is the player's own and
never changes how a match plays. A key the manifest doesn't have is refused when the
script starts.

## Drawing

`tgg.draw.*` is for `view.luau`, in the game's 640 by 480 coordinates (`tgg.draw.bounds()` is
the part the window shows).

- A color is `{ r = 255, g = 120, b = 100, a = 255 }`: whole channels, `a` 255 when left out.
- A rect is `{ x = 0, y = 0, w = 100, h = 20 }`; `tgg.draw.clip(rect)` clips what's drawn
  after it, and `tgg.draw.clip()` ends it.
- `tgg.draw.text(x, y, size, color, align, text)` returns the width drawn;
  `tgg.draw.text_width` measures, and `text_fit` and `text_fit_end` cut text to a width.
- `tgg.image.stock_icon("fox", 0)`, `image_stage("battlefield")` and
  `image_stage_name(...)` give an image, or nil; `tgg.draw.image(img, x, y, w, h, tint)` draws
  it. `tgg.image.asset("icons/star.png")` is a PNG from your mod's `assets/` folder.
- Shapes: `tgg.draw.line(x0, y0, x1, y1, width, color)`, `triangle`, `polygon(points, color)`
  with `points` as `{x0, y0, x1, y1, ...}`, `circle`, and outlines: `rect_outline`,
  `polygon_outline`, `circle_outline`. A mod draws `tgg.draw.MAX_SHAPES` (2000) shapes a frame
  at most, rectangles included; one more is an error.
- `tgg.draw.world_to_screen(fighter.x, fighter.y)` gives where a point in the stage is on
  the screen, and whether the camera shows it, so you can draw over a fighter.
  `tgg.draw.world_line` and `tgg.draw.world_box` take stage units straight away:
  `tgg.draw.world_box(f.x - 8, f.y, f.x + 8, f.y + 18, 2, color)` is a box around a fighter.
  `tgg.draw.fighter_tint(f, color)` blends a flash color over a fighter's 3D model on the next
  drawn frame without touching the simulation.
- `tgg.stage.blast_zone_left()` (and `_right`, `_top`, `_bottom`) and
  `tgg.stage.camera_left()` (and the rest) are the stage's blast zones and camera bounds, in
  the same units.
- `tgg.sound.play(id, volume, pan)` plays one of the game's sound effects by its number, and
  `tgg.sound.menu(tgg.sound.MOVE)` plays a menu sound. You hear them, the match never does.

`TGG_DRAW_TRACE=<file>` writes every draw call with its exact numbers, a `--` line per shown
frame; `tools/replay-harness/draw-compare.sh` uses it to check that two versions of a mod
draw the same on a set of replays.

## Screens, menus and input

These are made while the file loads. A screen `view.luau` adds runs on your game only. One
`sim.luau` adds is shared, for a mode that plays online ([below](#modes-that-play-online)).

```lua
local drills = tgg.screen.add("drills", {
    title = "Drills", -- a row on the Mods page
    enter = function() end,
    frame = function() end, -- once per shown frame while it's up
    draw = function() end,
    leave = function() end,
})

tgg.menu.add("main/drills", {
    label = "Drills",
    description = "Practice one thing at a time.",
    after = "main/vs",
    screen = drills, -- or action = function() ... end, or submenu = "..."
})
```

`tgg.menu.change("main/vs", {...})` changes one of the game's own entries, and
`tgg.screen.open(screen)` shows a screen from code. On a screen, `tgg.input.menu()` is the
menu buttons pressed this frame (`tgg.menu.ACCEPT`, `tgg.menu.UP`, ...), `tgg.input.controller(port)`
a controller's whole state (`held`, `pressed`, `released`, `stick_x`, ... or nil),
`tgg.sound.menu(tgg.sound.MOVE)` plays a menu sound, and `tgg.menu.keyboard(fn)` asks for
text and calls `fn` with it, or nil when the player backs out.

## Matches

A match's setup is a plain table, `tgg.Match`: its stage, rules and six player slots, with
characters and stages as content ids. Since it's a plain table you can keep it in `state`,
read it in `view.luau`, and save it to a file.

```lua
local match = tgg.match.new() -- the game's own defaults, the same on every machine
match.stage = "melee/final-destination"
match.stocks, match.time, match.items = 4, 480, -1
match.players[1] = { kind = tgg.player.HUMAN, character = "melee/fox", costume = 0, team = 0, cpu_level = 0 }
match.players[2] = { kind = tgg.player.CPU, character = "melee/falco", costume = 0, team = 0, cpu_level = 9 }
local ok, why = tgg.match.play(match) -- from a screen
```

- `tgg.match.play(match)` starts it from a screen. When it ends, the screen comes back and
  its `enter` gets true. A shared screen starts its matches from `sim.luau`. It gives false and why when no screen is showing, or when the match
  names a character or stage that isn't installed.
- `tgg.match.choose(how, done)` lets the players pick on the game's own character
  select, then its stage select unless `how.stage` sets one. `done` gets the match, or nil if
  they backed out.
- `tgg.control.boot_match(match)`, from `tgg.on.init`, starts the game straight into a match.
- `tgg.match.current()` is the match being played, nil outside one. `match_setup` and
  `match_start` hand you the same table.
- `tgg.match.missing(match)` is the first character or stage id that isn't installed, or
  nil. Check it for a match that came from somewhere else.

A field you leave out keeps its default. `rest` carries what the named fields don't
(handicaps, the item list and so on), so a match you read and play again stays the same.
Leave it alone. It's only kept within one run of the game: a match saved to a file and read
back later starts from the defaults for those. A wrong field, like `stocks = 120`, a player
with no character, or a costume the character doesn't have, is an error at that line.

## Modes that play online

A mode is a shared screen: `tgg.screen.add` in `sim.luau`. Its `enter`, `frame` and `leave`
run in step on every game in an online session, so they decide the same thing everywhere.
`view.luau` adds the same id with `draw` only. Offline it plays the same, with the
controllers plugged in. The [First to 3 example](../mods/examples/script-first-to-3) is a whole
mode, and the shape is

```lua
-- sim.luau
tgg.screen.add("first-to-3", {
    title = "First to 3",
    enter = function(from_match) end, -- from_match is true when a round it started ends
    frame = function() end,           -- each shared tick
})

-- view.luau
local screen = tgg.screen.add("first-to-3", { draw = function() end })
tgg.menu.add("main/first-to-3", { label = "First to 3", after = "main/vs", screen = screen })
```

Online, the host's main menu has the entry, and picking it opens the mode on every game.

Shared code (a shared screen's functions and the `done` of a `choose_match` it calls) gets
these. Each one works in shared code only, and anywhere else it's an error at that line:

- `tgg.session.menu_input(player)` is that player's menu buttons this tick (`tgg.menu.ACCEPT`
  and the rest), the same on every game.
- `tgg.session.random(n)` is 0 to `n` - 1 from the session's own random numbers. In a match
  use `tgg.random`, which rolls back. `tgg.random` in shared code is an error too.
- `tgg.match.play`, `tgg.match.choose` and `tgg.screen.close` start, pick and end on
  every game.

`tgg.session.players()` is how many games are playing, anywhere. `tgg.session.me()` (which
game is yours) and `tgg.session.name(player)` are for `view.luau`, since they differ between
games.

Keep what the mode remembers in `state`. Its match handlers write the result there, and the
shared screen reads it when it comes back. During a session, outside a match, a gameplay
script's `tick` and `tick_end` don't run, because the games' frames outside a match aren't in
step.

The games check they agree. At every match a shared screen starts, and every 30 shared ticks,
each game sends a hash of each gameplay script's `state`. If they differ, the mode ends on
every game and the screen says which mod, as in "First to 3 stopped (the games disagree on
first-to-3)". A match only starts once every game's hashes for it are in and agree, so it waits
a moment online. A fault in shared code, or in the match a mode started, ends it the same way,
with the line: "First to 3 stopped (sim.luau:31)". You're back on the main menu, still
connected.

## Calling a native mod

A native mod can offer functions to scripts, and `tgg.mod(id)` gets them: a table of that
mod's functions, or nil when it isn't loaded (or is switched off for a netplay session). The
practice drills start their Training this way:

```lua
local practice = assert(tgg.mod("tgg.practice-stage"))

tgg.menu.add("practice/lcancel", {
    label = "L-cancel",
    action = function()
        practice.start("tgg.lcancel-drill", "melee/final-destination", false, false)
    end,
})
```

`view.luau` only, and the functions run as presentation code. Only a mod that doesn't count
for netplay offers them (an offline mod, or a display one): a script could call a gameplay
mod's function on one side of a netplay session, so a gameplay mod's table is empty. A script that needs the mod lists
it in its manifest's `"depends"`; one that only uses it when it's there checks for nil, and
looks it up in `tgg.on.init`, once every mod has loaded. Any loaded mod gives a table, so
`tgg.mod(id) ~= nil` also asks whether a mod is there.

The native mod describes what it offers in `assets/script-api.json`, each function as
`mods/api/curated.json` describes the port's own:

```json
{
  "functions": [
    {
      "name": "reset",
      "export": "practice_reset@1",
      "returns": "bool",
      "params": [["say", "bool"]],
      "doc": "Puts the match back to the reset point. True if there was one."
    }
  ]
}
```

`export` is the function's `TGG_EXPORT` name (`TGG_API` exports `name@major`), and `name`
when left out. Types are `int`, `bool`, `float` and `string`, with `void` for no result, up to
4 parameters; a `bool` or `int` is a C `int`, a `string` a `const char*`. The table must match
the C function: the game calls it as the table says. A string a script passes lasts only for
the call, so copy one you keep; a string the function returns is copied at once, and NULL is
nil. A wrong table refuses the mod at load, with the reason.

## The data folder

`tgg.data` keeps a mod's own files in `mod-data/<id>/` in the game's data folder: high
scores, a drill's progress. `view.luau` only.

- `tgg.data.read(name)` is the text, or nil.
- `tgg.data.write(name, text)` replaces the file whole (a crash leaves the old one), up to
  1 MB.
- `tgg.data.list()` and `tgg.data.remove(name)`.

Names are a-z, 0-9, '.', '-' and '_', up to 64 characters, not ending in '.' and not a
Windows device name (`con`, `nul`, `com1.txt`). The folder holds up to 16 MB in 1024 files.

## Hot reload

`tgg mod dev` runs the game with `TGG_SCRIPT_DEV=<id>`, and the game checks that mod's
`scripts/` once per shown frame:

- **A view script** is replaced by the new code on the next shown frame, its own variables
  starting over.
- **A sim script** takes over at the next logic frame. `state` carries over: keys the new
  defaults add take their defaults, and keys it no longer has go.
- A file that doesn't compile or load keeps the old code running and shows the error on
  screen until a save fixes it.
- A new screen or menu entry, a file added or removed, or a change of class needs the game
  restarted, and the log says so. A gameplay script doesn't reload during netplay.

The log gives each reload's time and how long after the save it ran:

```text
mods: me.combo-counter: view.luau reloaded
mods: me.combo-counter: reloaded in 0.3 ms, 11.1 ms after the file was saved
```

## Faults and budgets

When a sim script errors, runs past its budget or past its memory, its mod is switched off
until the match ends. The switch is in the mod's rolled-back state, so it happens on the same
frame on both machines. The log names the mod, the file and the event. A `tgg.change` handler
that leaves a field the wrong type (`dmg.amount = "x"`), or changes one that can't be changed,
faults the same way.

| | Budget |
|---|---|
| A sim script, per logic frame | 5,000 interpreter safepoints, about 0.25 ms. Counted, not timed |
| A view script, per event | 2 ms by the clock |
| Memory | 4 MB per sim state, 16 MB per view state |

`tgg-script run` says how much of the sim budget its busiest frame took, and `tgg mod dev`
logs it once the script runs and again each time the busiest frame passes another tenth.
Past half, it says so:

```text
mods: me.combo-counter: sim.luau's busiest logic frame took 3001 of the 5000 safepoints a frame has (60%). That's over half, and running out switches it off until the match ends
```

`TGG_SCRIPT_STATS=1` logs each script mod's time per frame, save, restore and view state
copy, its safepoints and its state's size when the game quits.

## Refused

A script mod is refused, with the line, when:

- a file isn't source text: bytecode is refused;
- it uses a name that isn't in the list, or `tgg` some other way than `tgg.<name>`;
- a sim file assigns to a top-level variable from a function, or any file assigns a global;
- it ships a library;
- it needs a newer mod API than the game has (its `api_version`);
- a file doesn't parse or its top level fails.

`tgg-script check <mod folder>` (the SDK's `tools/tgg-script`) gives the same answer without
the game, and `tgg-script run <mod folder>` runs its `tick` handlers twice from each saved
state to show they agree. `tgg-script pack <mod folder>` prints what `tgg mod build` records in
the package: the class, the lowest API version the scripts need, what they use and the files
the port reads.

## The editor

`tgg.luau` is the API as Luau declarations with the reference's docs, made from the same
table (`mods/api/tgg.luau`; in the SDK, `luau/tgg.luau`). `tgg mod new` starts a mod from one
of the SDK's script templates (`script-rule`, `script-hud`, `script-screen`), whose `.luaurc`
names `build/tgg.luau`, and `tgg mod new` and `tgg mod dev` copy the SDK's file there. With
[luau-lsp](https://github.com/JohnnyMorganz/luau-lsp) and a `.luaurc` that points `@tgg` at it:

```json
{ "languageMode": "strict", "aliases": { "tgg": "path/to/tgg" } }
```

`tgg.on.` completes the events, a handler's arguments are typed (`land.` lists `press_age`,
`window`, `lag_applies`), `fighter:` completes the methods, hover shows each call's doc with
its phase, whether it changes a match and the events a write may be called from, and
go-to-definition opens the declaration. Under `--!strict`, a misspelled field or a player
passed where a fighter goes is an error.

The editor doesn't know which file is sim and which is view: a sim-only call in `view.luau`
type-checks, and the game and `tgg-script check` refuse it.

In Zed, install the Luau extension; it uses `luau-lsp` from the PATH. Turn its Roblox
features off and use the standard platform (the template's `.zed/settings.json`):

```json
{
  "lsp": {
    "luau-lsp": {
      "settings": {
        "roblox": { "enabled": false },
        "luau-lsp": { "platform": { "type": "standard" } }
      }
    }
  }
}
```
