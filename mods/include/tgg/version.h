/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * The mod API's version.
 *
 * A mod built for API 1.a loads on every game with API 1.b where b is a or
 * higher. Additions (a call, an event, an event field, a constant) come in a
 * new minor and never stop an older mod from loading; only a new major does.
 *
 * TGG_API_TARGET_MINOR is the minor a mod is built for. It starts at the
 * SDK's own, and `tgg mod build` lowers it to the oldest minor the mod builds
 * against: the headers leave out whatever a newer minor added, so a mod that
 * uses something newer doesn't build for an older target.
 * See https://textures.gg/docs/mods/latest/native/package-format#records
 */
#ifndef TGG_VERSION_H
#define TGG_VERSION_H

/** The mod API's major version. A mod built for another major doesn't load. */
#define TGG_API_MAJOR 1
/** The mod API's minor version: each one only adds. */
#define TGG_API_MINOR 1

#ifndef TGG_API_TARGET_MINOR
/** The minor this mod is built for, recorded in it. */
#define TGG_API_TARGET_MINOR TGG_API_MINOR
#endif

#endif
