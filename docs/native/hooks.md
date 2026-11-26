---
title: Hooks
description: Install before, after, and replace hooks on game functions and inspect statics.
---

# Hooks

A hook runs your code when the game calls one of its functions. Any function in the game's
own code can be hooked, by name: the game is compiled with a few spare bytes at the start
of every function, and the port turns them into a jump to your hooks when it loads your mod.
Every call goes through it, direct calls and calls through function pointers alike, and the
function's own code is left alone.

Use an [event](../reference/events.md) when there is one. Hooks are for everything else.

Hooks are the game tier ([tiers](tiers.md)): the macros are in
[`tgg/game/hooks.h`](../../mods/include/tgg/game/hooks.h), and a mod with a hook is built for
one game layout.

## Before, after, replace

```c
#include "tgg/game/hooks.h"

#include <melee/ft/fighter.h>
#include <melee/ft/kinds/ftCommon/ftCo_Landing.h>
#include <melee/ft/types.h>

/* Before and after hooks take the function's parameters and return void. */
static void before_landing(Fighter_GObj* gobj) { /* ... */ }
TGG_BEFORE(ftCo_Landing_IASA, before_landing);

static void after_landing(Fighter_GObj* gobj) { /* ... */ }
TGG_AFTER(ftCo_Landing_IASA, after_landing);

/* A replacement has the function's exact type. */
static void landing(Fighter_GObj* gobj)
{
    if (GET_FIGHTER(gobj)->cur_anim_frame < 8.0f) {
        return;
    }
    TGG_ORIGINAL(ftCo_Landing_IASA)(gobj);
}
TGG_REPLACE(ftCo_Landing_IASA, landing);
```

When the game calls a hooked function:

1. every before hook runs, in mod load order;
2. the function runs, or its replacement if a mod has one;
3. every after hook runs, in mod load order;
4. the caller gets the return value of the function or its replacement.

Before and after hooks get copies of the arguments, so they can't change what the function
is called with or what it returns (they can change what a pointer argument points at, like
the fighter). To change what a function does, replace it.

Any number of mods can add before and after hooks to the same function. Only one can
replace it: a second mod replacing the same function is refused.

The hooked function has to be declared by a header you include, and the compiler checks a
replacement's type against it. A typo in a name fails to compile.

## Calling the original

`TGG_ORIGINAL(name)` is the game's function itself, skipping every hook and replacement.
A replacement that calls it keeps the game's behavior and changes only what it needs to,
which is usually what you want ([landing-lag-x2](../../mods/examples/landing-lag-x2) does
this). You can call it from anywhere, not only from the replacement.

Everything else in the game you use directly: include the header and call the function,
or read the global. That works for the game's own functions and variables, the lines in
`symbols.txt` without a `file.c:` in front and not marked `local`. The GameCube SDK
functions the game calls (`OS*`, `VI*`, `GX*`, `PAD*`) are the port's, and mods can't use
them: a mod calling one compiles, but fails the build's check (and the game refuses it at
load with `undefined symbol`).

Two things differ from plain C. First, a function's address in your mod is a small jump to the
game's function. Calling it through a pointer works, and so does passing it to the game as a
callback, but `==` against a function pointer the game stored is false even when it's the same
function. Whenever you need a game function as a value rather than a call, write
`TGG_GAME_FN(f)`:

```c
if (fp->anim_cb == ftCo_Wait_Anim) { ... }                  /* never true */
if (fp->anim_cb == TGG_GAME_FN(ftCo_Wait_Anim)) { ... }    /* what you meant */
```

Second, a game variable can't be named in a static initializer (`static int* p =
&game_variable;`): set a pointer in `TGG_INIT` instead. Variables no header declares aren't
reachable by name at all; use `TGG_GAME_SYMBOL`, below.

### A game function's address

`TGG_GAME_FN(f)` (`tgg/mod.h`) is the game's own address of the function `f`. Write it whenever
you need a game function as a value rather than a call: comparing it with a pointer the game
stored, storing it in a game structure, putting it in a table. Then plain `==` works. `f` is the
function's name, and the compiler checks it.

It reads the address at run time, so it can't go in a static initializer; set those in
`TGG_INIT`. Calling `f`, or passing it to the game as a callback, needs nothing.

The build warns where your mod uses a game function's name as a value, one line per place (the
file and the function it's in), so you can find the ones that need `TGG_GAME_FN`. A call isn't
flagged, and passing the function to the game as a callback is fine, but the build can't tell
that from a comparison.

## Static functions and data

Lots of the game is `static`: helper functions and tables that no header declares. Name
those by string, as `file.c:name`, with the `_NAMED` forms:

```c
/* the jab's static checkAttack11 in ftCo_Attack1.c */
static void before_jab_check(Fighter_GObj* gobj) { /* ... */ }
TGG_BEFORE_NAMED("ftCo_Attack1.c:checkAttack11", before_jab_check);

/* the character select's static icon table */
static CSSIcon (*icons)[26];
TGG_GAME_SYMBOL(icons, "mncharsel.c:icons");
```

- `TGG_BEFORE_NAMED`, `TGG_AFTER_NAMED` and `TGG_REPLACE_NAMED` work like the plain forms,
  without the compile-time checks. Get the signature right yourself.
- `TGG_ORIGINAL_NAMED(type, "file.c:name")` is the original, cast to the function pointer
  type you give it.
- `TGG_GAME_SYMBOL(ptr, "file.c:name")` points `ptr` at a static variable (or any game
  symbol). It's set before your `TGG_INIT` runs.

`file.c` is the source file's name without its folder. A plain name means the game's
exported function or variable of that name, or else the one static with that name. Lots of
names repeat across files (most stage files have their own `stageGObj0_OnInit`), and a mod
naming one of those plainly is refused. Some names are both: there's an exported `doEnter`
and several static ones, and plain `doEnter` means the exported one. Use `file.c:name`
whenever you mean a static. The SDK's `symbols.txt` lists every name a mod can
use, one per line.

## What can't be hooked

- **Anything that isn't the game's own code.** The C library, the GameCube SDK functions
  the port provides (`OS*`, `GX*`, `PAD*`), and the port's own host code have no entry pad.
  If it's not a `func` line in `symbols.txt`, or it's marked `runtime` (the mod API's own
  functions), it can't be hooked.
- **Statics the compiler copied.** GCC sometimes makes a private copy of a static function
  for some of its callers, and calls to the copy would skip your hook. `symbols.txt` marks
  those `copied`, and a mod hooking one is refused.
- **Calls the compiler inlined.** A call GCC inlined into its caller never reaches the
  function, so it never reaches your hook. The game is built to avoid this, but GCC still
  inlines very small functions, and `static inline` helpers in headers are usually inlined.
  `symbols.txt` marks a function with inlined call sites `inlined`, with their count
  (`sites=N`). A hook on one still loads, and the log warns with the count; the hook runs
  for the calls that reach the function and misses the inlined ones. Hook the callers
  instead if you need every call. A function the compiler inlined at every call has no body
  and no symbol, so a hook on it is refused (`has no out-of-line body`); hook its callers.
- **Functions with more than eight arguments on the stack**, or that return a `long double`.
- **Before and after hooks on struct returns larger than 16 bytes.** Such a function takes
  a hidden pointer as its first argument, so a before or after hook would see that pointer
  first and every real argument one place later. `symbols.txt` marks these `sret`, and a
  mod using `TGG_BEFORE` or `TGG_AFTER` on one is refused. Use `TGG_REPLACE`: it has the
  real signature and isn't affected. On Apple silicon the hidden pointer has a register of
  its own, so nothing shifts there, nothing is marked `sret`, and these hooks load.

## Hooks and rollback

Hooks on game logic run again when frames are re-run after a rollback, just like the game
code around them. That's what keeps them correct, so don't try to avoid it. `tgg_resim()`
is nonzero during a re-run if you need to skip something outside the game, like writing a
file. `tgg_log` already drops its lines then. [State and rollback](state-and-rollback.md)
has the rest.
