---
title: "Item"
label: "item"
description: "Read an active item's kind, position, and owner."
---

An item: a number the port gives each item when it appears in a match, counting up from 1 in the order the game makes them. The same on every machine, and safe to keep in state. A handle whose item is gone is no item: the calls that take one check it.

C handle type: `tgg_item` (`TGG_NO_ITEM` represents `nil`).

## Summary

| Member | Kind | Side | Summary |
| --- | --- | --- | --- |
| [`tgg.item.at`](#at) | function | `sim.luau` or `view.luau` | Look up a `Item` handle by number (1 to 2147483647). |
| [`item.number`](#number) | property | `sim.luau` or `view.luau` | The handle's numeric id (1 to 2147483647). |
| [`item.kind`](#kind) | property | `sim.luau` or `view.luau` | The item's kind, the game's own number for it, or -1 for nil. |
| [`item.x`](#x) | property | `sim.luau` or `view.luau` | The item's position, x. |
| [`item.y`](#y) | property | `sim.luau` or `view.luau` | The item's position, y. |
| [`item.owner`](#owner) | property | `sim.luau` or `view.luau` | The fighter holding or that last threw the item, or nil. |

## Lookup

### at

```luau
tgg.item.at(n: number): Item?
```

`sim.luau` or `view.luau` · `read` · since `1.0`

Returns the `Item` handle with number `n` (1 to 2147483647), or `nil` if out of range.

## Properties

### number

```luau
item.number: number
```

`sim.luau` or `view.luau` · `read` · since `1.0`

The handle's number (1 to 2147483647), matching the integer value of `tgg_item` in C.

### kind

```luau
item.kind: number
```

`sim.luau` or `view.luau` · `read` · `sim` · since `1.0` · C: `int tgg_item_kind(tgg_item item)`

The item's kind, the game's own number for it, or -1 for nil.

### x

```luau
item.x: number
```

`sim.luau` or `view.luau` · `read` · `sim` · since `1.0` · C: `float tgg_item_x(tgg_item item)`

The item's position, x.

### y

```luau
item.y: number
```

`sim.luau` or `view.luau` · `read` · `sim` · since `1.0` · C: `float tgg_item_y(tgg_item item)`

The item's position, y.

### owner

```luau
item.owner: Fighter?
```

`sim.luau` or `view.luau` · `read` · `sim` · since `1.0` · C: `tgg_fighter tgg_item_owner(tgg_item item)`

The fighter holding or that last threw the item, or nil.
