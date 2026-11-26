---
title: Publish a mod
label: Publish
description: Sign in, prepare a store listing, push a tagged release with tgg mod publish, and understand review and updates.
---

Publish your mod on textures.gg so players can install it by id (`tgg mod install me.my-mod`) or include it in a set. textures.gg builds packages from your committed git source so players can inspect what they install.

## Before you publish

Make sure your mod folder is ready:

1. **Git repository with committed source.** `tgg mod new` initializes git automatically. If you created the folder by hand, run `git init`, add your files, and commit them. `tgg mod publish` refuses dirty working trees.
2. **Valid `manifest.json`.** Include `api` (`"tgg-melee/1"`), a unique `id` (prefix with your handle, like `yourname.my-mod`; `tgg.*` is reserved for official mods), `name`, `version` (semver, like `"1.0.0"`), and `"script": true` for Luau mods.
3. **Optional store listing files.** Add these to your repo root and `manifest.json` so your mod page looks complete:
   - `README.md` at the repo root becomes the mod page description (not shipped inside the game `.zip`).
   - `CHANGELOG.md` with headings matching your version (`## 1.0.0` or `## [1.0.0] - 2026-12-01`) supplies release notes (not shipped inside the `.zip`).
   - `icon` (square PNG under `assets/`, up to 512 KiB), `screenshots` (up to 8 PNGs under `assets/`, up to 4 MiB each), `tags` (up to 5 valid tags), `description`, `license`, and `homepage` in `manifest.json`. See [Store listing](../reference/manifest.md#store-listing).

## 1. Sign in

Sign in to your textures.gg account once (shared with the desktop app):

```sh
tgg login
```

`tgg` prints a short code and opens your browser to confirm it. On a headless machine or remote shell, pass `--no-browser` to print the link instead. Check or end a session later with `tgg logout`.

## 2. Publish a release

From your mod's folder, run:

```sh
tgg mod publish
```

Here is what `tgg mod publish` does step by step:

1. Reads `manifest.json`, confirms the directory is a clean git repo, and runs `tgg mod build` locally so syntax errors, refused APIs, or broken listing images fail before anything is pushed. (Pass `--skip-build` only if you want textures.gg to run the build without building locally first.)
2. Creates the mod on textures.gg from `manifest.json` if it does not exist yet. (You can also reserve the id ahead of time with `tgg mod register` without pushing a tag.)
3. Creates an annotated git tag `v<version>` (for example, `v1.0.0`) at `HEAD` if it does not already exist. If that tag points to an older commit, bump `version` in `manifest.json` first.
4. Requests a short-lived push token (valid for one hour) and pushes `HEAD:refs/heads/main` and `refs/tags/v<version>` to your mod's repository on textures.gg.

```text
Built me.my-mod 1.0.0
Created me.my-mod on textures.gg
Tagged v1.0.0
Pushed me.my-mod 1.0.0. It builds in a few seconds, and its page on textures.gg shows the result.
```

## 3. Automated builds and review

Every pushed tag triggers a clean build on textures.gg in an isolated container with no internet access:

- **Script and content-only mods** build once (`tgg-script pack`) and produce one platform-independent package that works on Linux, Windows, and macOS across port releases.
- **Native C mods** run a Linux check build first. Once approved, textures.gg builds the remaining active platforms (Windows and macOS) and automatically rebuilds approved releases when a new port layout ships.

If the build fails (for example, a missing dependency in the registry, an invalid PNG icon, or a compile error), the release status becomes `failed` and the build log appears on your mod's page on textures.gg.

### What review checks

After a build succeeds, the release enters `pending` review. Reviewers compare the release against your previous approved release (if any) and check:

- **Source diff:** files added, modified, or removed since the last approved version.
- **Capabilities and class:** for script mods, `tgg-script pack` computes `gameplay` vs `display` and lists every API used (`uses`) and match-writing call (`sim_writes`). For native C mods, reviewers verify hooks and decide whether a mod qualifies for `display`. Mods with `"class": "offline"` stay `offline`.
- **Listing and dependencies:** icon, screenshots, tags, README, and every dependency declared in `depends` (all dependencies must exist in the registry).

While a release is `pending`, only you and moderators can see it. Once approved, it becomes publicly installable with `tgg mod install <id>` and appears in the catalog.

## 4. Publishing an update

To ship a new version:

1. Edit your code or assets and test with `tgg mod dev` (and `TGG_SYNCTEST=1` for gameplay mods).
2. Bump `"version"` in `manifest.json` (following semver: patch for bug fixes, minor for new features or settings, major for breaking changes).
3. Add a `## <version>` section to `CHANGELOG.md`.
4. Commit your changes and run `tgg mod publish`.

```sh
git add manifest.json CHANGELOG.md scripts/
git commit -m "Fix combo reset on respawn"
tgg mod publish
```

## Related

- [Manifest reference](../reference/manifest.md): store listing fields, tags, and dependency ranges.
- [CLI reference](../reference/cli.md#tgg-mod): all `tgg mod` and `tgg login` flags.
- [Netplay classes](../concepts/netplay-classes.md): how `gameplay`, `display`, and `offline` are decided.
- [Testing](../ship/testing.md): validating scripts and rollback before publishing.
