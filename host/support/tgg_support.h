/* SPDX-License-Identifier: GPL-3.0-or-later */
/* C99 interface to host/support (tgg-support): CLI subprocess streaming
 * (account/restart), JSON helpers, saves/prefs JSON, paths, and clean disc check. */
#ifndef TGG_SUPPORT_H
#define TGG_SUPPORT_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* ---- Paths ---------------------------------------------------------------- */

const char* tgg_support_types_path(void);
const char* tgg_support_symbols_path(void);
const char* tgg_support_pack_path(uint32_t version, uint64_t fingerprint);
bool tgg_support_pack_default(void);
void tgg_support_packs_prune(uint32_t version, uint64_t fingerprint);
const char* tgg_support_mods_dir(void);
const char* tgg_support_cache_dir(void);
const char* tgg_support_data_dir(void);
const char* tgg_support_data_dir_no_slash(void);
const char* tgg_support_settings_path(void);
const char* tgg_support_prefs_path(void);
bool tgg_support_mkdirs(const char* path);
bool tgg_support_mkdirs_for(const char* file);

/* ---- Prefs ---------------------------------------------------------------- */

bool tgg_support_prefs_load(const char* path, int32_t* out_fullscreen, int32_t* out_volume);
bool tgg_support_prefs_save(const char* path, int32_t fullscreen, int32_t volume);

/* ---- Content saves -------------------------------------------------------- */

#define TGG_SAVES_STAT_COUNT 19

typedef struct TggSavesFighter {
    const char* id;
    int32_t played;
    int64_t stats[TGG_SAVES_STAT_COUNT];
    const uint32_t* play_time;
    size_t play_time_count;
} TggSavesFighter;

typedef struct TggSavesKo {
    const char* killer;
    const char* victim;
    uint32_t count;
} TggSavesKo;

/* Return non-zero if the host accepted the fighter/KO, 0 to preserve it in Rust. */
typedef int32_t (*TggSavesFighterCb)(void* user,
                                     const char* id,
                                     int32_t played,
                                     const int64_t stats[TGG_SAVES_STAT_COUNT],
                                     const uint32_t* play_time,
                                     size_t play_time_count);
typedef int32_t (*TggSavesKoCb)(void* user,
                                const char* killer,
                                const char* victim,
                                uint32_t count);

bool tgg_support_saves_load(const char* path,
                            TggSavesFighterCb on_fighter,
                            TggSavesKoCb on_ko,
                            void* user);
bool tgg_support_saves_write(const char* path,
                             const TggSavesFighter* fighters,
                             size_t fighter_count,
                             const TggSavesKo* kos,
                             size_t ko_count);

/* ---- Clean disc check & overlay ------------------------------------------- */

typedef struct TggCleanOverlayFile {
    const char* disc_path;
    const char* host_path;
    size_t size;
} TggCleanOverlayFile;

typedef uint8_t* (*TggCleanReadFileFn)(const char* path, size_t* size);
typedef void (*TggCleanFreeBufFn)(void* ptr);
typedef bool (*TggCleanIsFreePathFn)(const char* disc_path);
typedef void (*TggCleanSetOverlayFn)(const TggCleanOverlayFile* files, size_t count);
typedef void (*TggCleanAddCountedFn)(const char* path, const uint8_t sha256[32]);

typedef struct TggCleanHooks {
    TggCleanReadFileFn read_disc_file;
    TggCleanFreeBufFn free_buf;
    TggCleanIsFreePathFn is_free_path;
    TggCleanSetOverlayFn set_overlay;
    TggCleanAddCountedFn add_counted;
} TggCleanHooks;

void tgg_support_disc_clean(const char* iso, const TggCleanHooks* hooks);
void tgg_support_disc_overlay(const TggCleanOverlayFile* files,
                              size_t count,
                              TggCleanSetOverlayFn set_overlay);
void tgg_support_disc_add_counted(TggCleanAddCountedFn add_counted);

/* ---- CLI subprocess streaming (account & restart) ------------------------- */

/* Mirrors tgg_account_status layout in mods/include/tgg/account.h */
typedef struct TggSupportAccountStatus {
    int32_t state;
    char code[32];
    char url[256];
    char ticket[512];
    char name[64];
    char message[256];
} TggSupportAccountStatus;

int32_t tgg_support_account_start(const char* service);
void tgg_support_account_poll(TggSupportAccountStatus* status);
void tgg_support_account_close(void);

/* Mirrors tgg_restart_status layout in mods/include/tgg/restart.h */
typedef struct TggSupportRestartStatus {
    int32_t state;
    int32_t step;
    int32_t steps;
    double bytes;
    double total;
    char label[128];
    char trust[256];
    char message[256];
} TggSupportRestartStatus;

typedef void (*TggRestartSetEnvFn)(const char* name, const char* value);
typedef void (*TggRestartRelaunchFn)(const char* exe);

int32_t tgg_support_restart_with(const char* mod_id, const char* source, const char* then_arg);
void tgg_support_restart_poll(TggSupportRestartStatus* status,
                              TggRestartSetEnvFn set_env,
                              TggRestartRelaunchFn relaunch);
int32_t tgg_support_restart_trust(int32_t yes, int32_t remember);
void tgg_support_restart_cancel(void);
int32_t tgg_support_restart_back(TggRestartSetEnvFn set_env, TggRestartRelaunchFn relaunch);

/* ---- JSON helpers --------------------------------------------------------- */

/* Extracts a non-empty top-level string field `key` from JSON object `json`.
 * Returns true if found and written to `out` (NUL-terminated), else false. */
bool tgg_support_extract_json_string(const char* json,
                                     const char* key,
                                     char* out,
                                     size_t cap);

/* Encodes private MEP-3 `x.tgg.online_private` payload JSON:
 * {"room_code":"...","room_link":"...","signin_url":"...","signin_code":"..."}.
 * NULL inputs are treated as "". Returns true if full JSON fits in `out`. */
bool tgg_support_encode_online_private_json(const char* room_code,
                                            const char* room_link,
                                            const char* signin_url,
                                            const char* signin_code,
                                            char* out,
                                            size_t cap);

/* Validates that `json` is non-empty valid UTF-8 JSON within `max_bytes`
 * (when `max_bytes > 0`). */
bool tgg_support_validate_json(const char* json, size_t max_bytes);

/* ---- GX texture encoding (gx-texture) ------------------------------------- */

/* Encoded byte size for a GameCube GX_TF_RGBA8 4x4-tiled texture (0 if invalid). */
size_t tgg_gx_rgba8_size(uint16_t width, uint16_t height);

/* Encodes row-major RGBA8 pixels (width * height * 4 bytes) into GX_TF_RGBA8
 * 4x4 tiles, zero-padding edge texels. `out_len` must equal tgg_gx_rgba8_size(w, h). */
bool tgg_gx_encode_rgba8(const uint8_t* rgba,
                         uint16_t width,
                         uint16_t height,
                         uint8_t* out,
                         size_t out_len);

#ifdef __cplusplus
}
#endif

#endif /* TGG_SUPPORT_H */
