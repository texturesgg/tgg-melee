---
title: "Menu"
label: "menu"
description: "Add or change entries in the game's menus and open the on-screen keyboard."
---

Entries in the game's own menus (`tgg.menu.ADD`, `tgg.menu.CHANGE`), and the on-screen keyboard.

## Summary

| Member | Side | Summary |
| --- | --- | --- |
| [`tgg.menu.add`](#add) | `view.luau` | Adds an entry to one of the game's menus, by its id ("main/drills": the menu, then the entry's own name). Called while view.luau loads. |
| [`tgg.menu.change`](#change) | `view.luau` | Changes one of the game's own entries ("main/vs"): what's given replaces it. Called while view.luau loads; one mod changes an entry. |
| [`tgg.menu.back`](#back) | `view.luau` | From an entry's action in a submenu: goes back to the entry it opened from, as B does (without calling `leave`). |
| [`tgg.menu.keyboard`](#keyboard) | `view.luau` | From an entry's action in a submenu: opens the game's own Name Entry keyboard, for up to four characters (a room code). |
| [`tgg.menu.shared`](#shared) | `view.luau` | The id of entry `i` (from 0) among the main menu's entries that play online (`shared`, with a screen), in the menu's order... |
| [`tgg.menu.label`](#label) | `view.luau` | Entry `id`'s label, or nil when there's no such entry. |
| [`tgg.menu.pick`](#pick) | `view.luau` | Picks the main menu's shared entry `id` as if the player had: opens its screen, and on the host of a netplay session, on every game. |

## Types

### type MenuEntry

```luau
type MenuEntry = {
    label: string?,
    description: string?,
    after: string?,
    hidden: boolean?,
    screen: Screen?,
    action: (() -> ())?,
    submenu: string?,
    describe: (() -> string)?,
    leave: (() -> ())?,
    picture: string?,
}
```

Description for `tgg.menu.add` and `tgg.menu.change`.

| Field | Type | Description |
| --- | --- | --- |
| `label` | `string?` | Menu row label (about 16 characters fit). |
| `description` | `string?` | Help line shown under the menu while selected. |
| `after` | `string?` | Menu entry id this entry appears after. |
| `hidden` | `boolean?` | Hides the entry when true. |
| `screen` | `Screen?` | Screen to open when selected. |
| `action` | `(() -> ())?` | Callback run when selected. |
| `submenu` | `string?` | Submenu id to open when selected. |
| `describe` | `(() -> string)?` | Per-frame dynamic description callback. |
| `leave` | `(() -> ())?` | Called when leaving the submenu. |
| `picture` | `string?` | Game entry id whose preview picture shows beside this entry. |

## Functions

### add

```luau
tgg.menu.add(id: string, entry: MenuEntry): ()
```

`view.luau` · since `1.0`

Adds an entry to one of the game's menus, by its id ("main/drills": the menu, then the entry's own name). Called while view.luau loads.

### change

```luau
tgg.menu.change(id: string, entry: MenuEntry): ()
```

`view.luau` · since `1.0`

Changes one of the game's own entries ("main/vs"): what's given replaces it. Called while view.luau loads; one mod changes an entry.

### back

```luau
tgg.menu.back(): ()
```

`view.luau` · `write` · `present` · since `1.0` · C: `void tgg_menu_back(void)`

From an entry's action in a submenu: goes back to the entry it opened from, as B does (without calling `leave`).

### keyboard

```luau
tgg.menu.keyboard(done: (text: string?) -> ()): boolean
```

`view.luau` · `write` · `present` · since `1.0` · C: `int tgg_menu_keyboard(void (*done)(const char* text))`

From an entry's action in a submenu: opens the game's own Name Entry keyboard, for up to four characters (a room code). `done` gets what was typed, in ASCII, or nil when the player backs out, on the next displayed frame; the submenu is back on the entry. 0, or -1 outside a submenu.

### shared

```luau
tgg.menu.shared(i: number): string?
```

`view.luau` · `read` · `present` · since `1.0` · C: `const char* tgg_menu_shared(int i)`

The id of entry `i` (from 0) among the main menu's entries that play online (`shared`, with a screen), in the menu's order: "main/first-to-3". nil past the last. For a mod that lists the modes there are to play online, such as a match maker.

### label

```luau
tgg.menu.label(id: string): string?
```

`view.luau` · `read` · `present` · since `1.0` · C: `const char* tgg_menu_label(const char* id)`

Entry `id`'s label, or nil when there's no such entry.

### pick

```luau
tgg.menu.pick(id: string): number
```

`view.luau` · `write` · `present` · since `1.0` · C: `int tgg_menu_pick(const char* id)`

Picks the main menu's shared entry `id` as if the player had: opens its screen, and on the host of a netplay session, on every game. From presentation code. 0, or -1 when `id` isn't a shared entry with a screen or the screen can't open.
