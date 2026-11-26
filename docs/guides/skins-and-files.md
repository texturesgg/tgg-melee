---
title: Skins and files
description: Replace disc files, bundle new assets, and handle DAT conversion.
---

# Files and assets

A mod can carry game files as well as code, or instead of it. Two folders sit next to its
`manifest.json`:

```text
my-costume/
  manifest.json
  files/PlMrNr.dat      replaces Mario's default costume
  assets/extra.dat      a new file, at /mods/my-costume/extra.dat on the disc
```

## Replacing the game's files: files/

A file at `files/<path>` replaces the disc's file at `<path>`: `files/PlMrNr.dat` is
Mario's default costume, `files/GrNBa.dat` is Battlefield, `files/audio/` holds the music.
Paths compare without case, as the game's own lookups do.

The file has to exist on the disc. A path the disc doesn't have is refused (the rest of the
mod still loads) and the log says so:

```text
mods: my-costume/files/PlMrNew.dat: not a file on the disc, refused (new files go in assets/)
```

To see what's on the disc, open the image in Dolphin (right-click the game, Properties,
Filesystem) or a tool like DAT Texture Wizard or HSDRaw, which can also export the files.

### A mod of files alone

A mod doesn't need any code. This is a whole costume mod:

```text
my-costume/
  manifest.json
  files/PlMrNr.dat
```

```json
{
  "api": "tgg-melee/1",
  "id": "my-costume",
  "name": "My costume",
  "version": "1.0.0"
}
```

There's nothing to compile: put the folder in the mods folder
(`~/.local/share/tgg-melee/mods/my-costume`) and start the game. Or run `tgg mod build` in it,
which packs it into a zip, and `tgg mod install` that.

## New files: assets/

A file at `assets/<path>` is added to the game's view of the disc at
`/mods/<id>/<path>`. Each mod gets its own folder there, so two mods can't collide by adding
a file with the same name. The game's own file functions find it there like any disc file.
Give archives a lowercase `.dat` or `.usd` ending, which is how the port knows to convert
them.

## DAT files

Ship plain GameCube `.dat` files: what HSDRaw, DAT Texture Wizard and other Melee tools
make. The port runs a 64-bit build of the game that reads its archives as C structs, so at
startup it converts each `.dat` and `.usd` in a mod (`files/` and `assets/`) to its own
layout, the same way it converted the disc. The result is cached by the file's SHA-256 in
`~/.cache/tgg-melee/mods/`, so a file is converted once.

The conversion uses the decomp's types to find every value and pointer in an archive. The
parts of an archive the decomp doesn't describe yet are copied as they are. Usually that's
fine, since most of those bytes are things the game never reads. The log warns about two
cases worth a look:

```text
mods: my-costume/files/PlMrNr.dat: converts worse than the disc's file: 41 unconverted places (rawrel 41, inter 0, unrel 0, ambig 0, ovrlp 0) against 12
mods: my-mod/assets/thing.dat: no archives in it that the converter knows how to read
```

The first means your file has more data the converter couldn't place than the file it
replaces. Whatever's there may not work in the port, even if it works on console. The second
means the converter found nothing it could convert in it.

### What gets refused

When a file fails to convert outright (it isn't an archive, or it's damaged), what happens
depends on the file:

- Any file that can affect play (everything except the menu and trophy files below, so
  costumes, fighters, stages and items among them), or any archive in the mod's own
  `assets/`: the whole mod is refused. It can't run as made.
- A menu or trophy file (`Mn*.dat`, `Mn*.usd`, `Ty*.dat`, `Ty*.usd`): just that file is
  left out, and the game keeps the disc's.

```text
mods: my-stage: refused, my-stage/files/GrNBa.dat didn't convert: ...
mods: my-costume: refused, my-costume/files/PlMrNr.dat didn't convert: ...
mods: my-menu/files/MnSlChr.usd: ...; left out
```

## When two mods replace the same file

The mod later in load order wins (mods load by id, with every mod after the ones it depends
on), and the log says which lost:

```text
mods: /PlMrNr.dat: aaa.mario-red/files/PlMrNr.dat lost to zzz.mario-blue/files/PlMrNr.dat
```

Both mods still load. To pick the other one, turn one off by renaming its folder to start
with a dot.

## An edited disc

The port plays the files of a clean NTSC 1.02 disc, and it knows each of them by its
contents. The first time it sees a disc it compares every file, and keeps a copy of each
clean costume, stage and effects file (about 150 MB, in `clean/` in the data folder), the
files people put skins into. It remembers the result for that disc image, so later starts
skip the comparison.

So a disc you've installed skins into for Dolphin still plays clean here:

- an edited file it kept a clean copy of is played from the copy;
- an edited menu or trophy file is played as it is, since it never reaches a match;
- any other edited file is played as it is and counts for netplay, like a mod's file, so
  someone with a clean disc gets "other mods" up front instead of a desync.

The log says what it found:

```text
disc: 3 files differ from a clean NTSC 1.02 disc: 2 played from clean copies, 0 menu or trophy files played as they are, 1 counted for netplay: PlFx.dat
```

Run the port once on a clean disc before editing it and every costume and stage edit is
covered. Skins for the port itself go through a skin loader mod instead
([adding files](../native/files.md#adding-files)).

## Files and netplay

A mod of files alone only has to match between players when one of its files can affect
play. Menu and trophy files (`Mn*.dat`, `Mn*.usd`, `Ty*.dat`, `Ty*.usd`, in the disc's root)
can't: only menu code loads them, outside a match. Every other file can, so a mod that
replaces one counts toward the mod-set id and the file is part of it.

Costumes are the one kind the game looks inside. A costume file (`PlMrNr.dat`) has the
fighter's skeleton in it, and the game measures hit and hurt boxes from the skeleton's
bones, so a costume that moves bones changes what hits what. A recolor doesn't, so the game
compares each costume you replace with the disc's file:

- **Free:** the joint tree is the same, and only meshes (display lists, vertices, envelope
  weights), materials, textures, palettes, colors and material animation differ, along with
  how the meshes are skinned (the joints' skinning flags and inverse bind matrices) and the
  flags that only change how a joint draws (lighting, texture generation, specular, which
  render passes it belongs to). Nothing in a match reads those. That covers recolors and
  most model imports, which keep the skeleton.
- **Counted:** anything else. A different tree shape, a joint's other flags, rest
  translation, rotation or scale, its class, a constraint or IK reference, or a different set
  of roots in the archive. The game also counts a costume it can't read all the way through,
  such as one with a pointer that doesn't point anywhere or a spline or particle joint,
  because it can't tell what that does.

The log says which one it was, and for a counted costume what differs:

```text
mods: me.mario-recolor 1.0.0 (free: costume looks only)
mods: me.big-mario 1.0.0 (counted: costume changes PlMrNr.dat's joint transforms (joint 1))
```

The check covers the costume files in the disc's root (`Pl*.dat`, `Pl*.usd`). The fighter
data and animation files with the same prefix (`PlMr.dat`, `PlMrAJ.dat`) aren't costumes
and count. A mod with code counts whatever its costumes are. Stage, effect and sound files
in `files/` count too.

Stage, effect and HUD skins that a skin loader loads with
[`tgg_files_replace`](../native/files.md#adding-files) get a check of their own. These files hold
what the game plays by beside its models: a stage file (`Gr*.dat`) has the stage's
collision, spawn points, blast zones, camera bounds and moving parts; an effect file
(`Ef*.dat`) has particle scripts, and particles draw from the game's random numbers. The
game compares the skin with the disc's file, part by part:

- **Looks only:** models' meshes, materials, textures, palettes and colors, material and
  shape animation, lights, fog, and the images of particles.
- **More than looks:** anything else, such as collision, a joint or its animation, a
  particle script, or a part the check can't read.

A skin that changes more than looks still loads offline. While rollback is on, the game
loads the disc's file in its place, on that player's screen only, and the log says so.

If the mod has code, all of it counts, whatever its files are. See [manifest and
packaging](../reference/manifest.md#what-counts-for-netplay).
