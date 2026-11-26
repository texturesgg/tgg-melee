# Contributing

See [BUILDING.md](BUILDING.md) to set up a local build.

## Where changes belong

- **Port, host, mod runtime, SDK, and docs:** this repository (`texturesgg/tgg-melee`).
- **Official mods:** [texturesgg/mods](https://github.com/texturesgg/mods).
- **`tgg` CLI and `tgg-studio`:** [texturesgg/texturesgg](https://github.com/texturesgg/texturesgg).
- **Website and mod registry:** [texturesgg/site](https://github.com/texturesgg/site).

## Before opening a pull request

- Never commit copyrighted game data (ISOs, `.dat`/`.usd`/`.hps`/`.ssm`/`.sem` files, or
  extracted assets).
- Keep vanilla gameplay identical to Melee 1.02 when no mods are loaded. Gameplay changes
  belong in mods, not built into the port.
- Changes under `game/` must keep the console matching build intact (`ninja` in `game/` prints
  `main.dol: OK`), with PC-only changes guarded by `TARGET_PC`.
- Run `ctest --test-dir build`, `scripts/check-doc-links.sh`, and (when you have a disc image)
  `tools/replay-harness/gate.sh`.
- If you add or change a linked or bundled third-party library, update
  `licenses/third-party.json` so `scripts/notices.py` stays green.
