/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * The converter (game/tools/dat-cli, the library behind `melee-dat
 * convert`) as the host calls it: archives from a disc's or a mod's file in,
 * archives in the layout this build reads out, and the packs they are kept
 * in. Everything here is thread-safe unless it says otherwise.
 */
#ifndef TGG_CONVERT_H
#define TGG_CONVERT_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef struct TggConvert TggConvert;
typedef struct TggPack TggPack;

/* What the conversion left as it was in an archive */
typedef struct TggQuality {
    uint64_t raw_relocs;
    uint64_t interior;
    uint64_t unrelocated;
    uint64_t ambiguous_unions;
    uint64_t overlaps;
    uint64_t untyped_bytes;
} TggQuality;

/* Reads the compact types file and dat_symbols.txt. NULL on failure, with
 * the reason in `err`. */
TggConvert* tgg_convert_open(const char* types_path, const char* symbols_path,
                             char* err, size_t err_len);
void tgg_convert_close(TggConvert* ctx);

/* Which converter this is: the version of its code, and a fingerprint of
 * the types and symbols it was opened with. A pack records both; it is
 * current when they match. */
uint32_t tgg_convert_version(void);
uint64_t tgg_convert_fingerprint(const TggConvert* ctx);

/* Called per converted archive, from the calling thread. `name` is the
 * file's name, with `@0xOFFSET` or `:symbol@0xOFFSET` for archives packed
 * inside it. */
typedef void (*TggArchiveFn)(void* user, const char* name, uint64_t hash,
                             uint32_t disc_size, const uint8_t* native,
                             size_t native_size, const TggQuality* quality);

/* Converts the archives in a file of the disc (`name` is its disc path),
 * including the ones packed inside it. A file whose name says it holds no
 * archives gives none. Returns how many, or -1 with the reason in `err`
 * (the callback may have run for some of them by then). */
int64_t tgg_convert_file(const TggConvert* ctx, const char* name,
                         const uint8_t* bytes, size_t len, TggArchiveFn fn,
                         void* user, char* err, size_t err_len);

/* Whether a file of this name holds archives; tgg_convert_file converts
 * only those */
bool tgg_convert_is_archive_name(const char* name);

/* Whether a mod's costume file (`modded`) differs from the disc's file of the
 * same name (`vanilla`) only in what cannot affect play: meshes, materials,
 * textures and colors, not the joint tree the simulation measures bones
 * from. Returns 1 for yes. Returns 0 when it may affect play or can't be
 * read, with a short noun phrase in `why` for what differs. Returns -1 when
 * the disc's file isn't a costume, so there is nothing to compare. */
int tgg_costume_check(const uint8_t* vanilla, size_t vanilla_len,
                      const uint8_t* modded, size_t modded_len, char* why,
                      size_t why_len);

/* Whether a mod's stage, effect or HUD file (`modded`) differs from the
 * disc's file `name` (`vanilla`) only in what cannot affect play: models'
 * meshes, materials, textures and colors, lights, fog and particle images,
 * not collision, spawn points, joints, animations or particle scripts.
 * Returns 1 for yes. Returns 0 when it may affect play or can't be read,
 * with a short phrase in `why` for what differs. */
int tgg_looks_check(const TggConvert* ctx, const char* name,
                    const uint8_t* vanilla, size_t vanilla_len,
                    const uint8_t* modded, size_t modded_len, char* why,
                    size_t why_len);

/* Hash of an archive's disc bytes, as packs are keyed (64-bit FNV-1a) */
uint64_t tgg_hash(const uint8_t* bytes, size_t len);

/* SHA-256 of `bytes`, as 64 lowercase hex digits and a NUL */
void tgg_sha256_hex(const uint8_t* bytes, size_t len, char out[65]);

/* A pack being built. tgg_pack_add may be called from several threads. */
TggPack* tgg_pack_new(void);
void tgg_pack_free(TggPack* pack);
void tgg_pack_add(TggPack* pack, const char* name, uint64_t hash,
                  uint32_t disc_size, const uint8_t* native,
                  size_t native_size);
size_t tgg_pack_count(const TggPack* pack);
/* Writes the pack to `path` (through a temporary file, so a reader never
 * sees half of it), stamped with `ctx`'s version and fingerprint. */
bool tgg_pack_write(const TggPack* pack, const TggConvert* ctx,
                    const char* path, char* err, size_t err_len);

#endif
