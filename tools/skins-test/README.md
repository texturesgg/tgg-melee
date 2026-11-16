# Skins test

Checks that stage, effect, HUD and menu skins load through the `tgg.skins` mod, and that a
stage skin that changes more than looks stays out of netplay matches. Run everything in the
dev shell (`direnv exec .`), with `TGG_MELEE_ISO` set to the disc image. The skins are made
from it, never kept in git.

`make.sh OUT SKINS` builds `tgg.skins` from `SKINS` (`skins/` in the official mods repo)
against this tree's SDK, and has `gen/` make the skins from the disc into `OUT/files/`:

| File | What it is |
|---|---|
| `GrNBa-pink.dat` | Battlefield, pink |
| `GrNBa-raised.dat` | Battlefield, pink, with its collision 12 units higher |
| `EfCoData-green.dat` | The common effects (hits, dust, shields), green |
| `IfAll-green.usd` | The HUD (timer, damage, stock icons), green |
| `MnSlChr-pink.usd` | The character select, pink |

Each case is a data folder with a `skins.json`, for `XDG_DATA_HOME=OUT/<case>`: `looks`
(Battlefield, effects, HUD and character select), `raised` (the raised Battlefield) and
`none`.

## Checks

```sh
O=/tmp/skins-test
tools/skins-test/make.sh $O ~/dev/texturesgg/mods/skins
R=tools/registries-test
```

- **On screen.** Each case on Battlefield (stage 31), with screenshots:
  `SHOTS=300 $R/run.sh /tmp/st-looks $O/mods/tgg.skins -- XDG_DATA_HOME=$O/looks
  TGG_BOOT_MATCH=fox:cpu9,falco:cpu9,31 TGG_EXIT_FRAME=320`. `looks` shows a pink stage, green
  timer, stock icons and dust; `raised` shows the fighters standing above the floor; `none`
  shows Battlefield as it is. The log says where each file comes from.
- **The character select.** The same with `tgg.quick-start` (from the mods repo, in a folder
  named `tgg.quick-start`) and `"TGG_SET=tgg.quick-start:start=VS mode"`, `SHOTS=300`
  `TGG_EXIT_FRAME=310`: pink with `looks`.
- **Netplay.** `$R/netplay.sh` with `tgg.netplay` and `tgg.skins` in both `MODS0` and
  `MODS1`, `MATCH0=fox,falco,31 MATCH1=fox,falco,31`, and each side's skins in `DATA0` and
  `DATA1` (`$O/<case>/tgg-melee`):
  - `raised` against `none`: the raised side logs `GrNBa.dat is the disc's while rollback
    is on`, and the checksums all match.
  - `looks` against `raised`: the `looks` side plays on its pink Battlefield with its own
    effects and HUD, the other on the disc's, and the checksums all match.
- **The check alone.** `build/cargo-melee-dat/release/melee-dat looks build/types.bin
  build/dat_symbols.txt <disc file> <skin>` prints `free`, or `counted:` and what differs.
