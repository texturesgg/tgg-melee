/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Host modding runtime, content registries, hotload, saves, items, and bridge helpers. */
#ifndef TGG_HOST_MODS_H
#define TGG_HOST_MODS_H

#include <stddef.h>
#include <stdint.h>

typedef struct TggConvert TggConvert;
struct HSD_GObj;
struct HSD_ImageDesc;

/* mods/src/events.c */
int tgg_in_match(void);

/* script_api.cpp & mods/src/script.cpp */
void host_script_api_init(void);
void host_scripts_present(void);
const char* host_scripts_dev_error(void);

/* mods.c */
void host_mods_load(const TggConvert* ctx);
int host_files_hotload(const char* disc_path, const char* host_path,
                       int* looks_only, int* live_swapped,
                       char* why, size_t why_cap,
                       char* err, size_t err_cap);
int host_files_hotload_clear(const char* disc_path);
const char* host_costume_disc_file(int kind, int costume);
const char* host_content_resolve_file(const char* disc_path,
                                      char* id_out, size_t id_cap,
                                      int* costume_out);
int host_files_add_gameplay(const char* host_path, const char* like, char* out, int cap);

/* hotload.c */
int host_hotload_apply_live_fighters(const char* disc_path);

/* registry.c */
int host_registry_check(void);
void host_registry_resolve(void);
void host_registry_build(void);
struct HSD_ImageDesc* host_png_image(const char* path);
int host_registry_swap_character(int slot, int ckind);
int host_registry_character(const char* id);
int host_registry_character_of(int kind);
void host_costumes_add_manifests(void);
int host_costume_add(int mod, const char* id, const char* fighter, const char* file, int like,
                     const char* portrait, const char* stock_icon);
void host_costumes_build(void);
const char* host_costume_added_file(int kind, int slot);
void host_stages_add_files(void);
void host_stages_build(void);

/* saves.c */
void host_saves_build(void);
void host_saves_write(void);

/* items.c */
void host_items_match_setup(void);
int32_t host_item_of(struct HSD_GObj* gobj);
struct HSD_GObj* host_item_gobj(int32_t item);

/* bridge.c */
extern int host_spawning_players;

/* The limits on what a mod writes into the game, past which the game's own checks stop it
 * (a position past 50000 asserts in the camera): v within -limit to limit, NaN as 0 */
#define HOST_POSITION_LIMIT 10000.0f /* stage units, far past every blast zone */
#define HOST_SPEED_LIMIT 1000.0f     /* stage units a frame */
static inline float host_clamp(float v, float limit)
{
    return v != v ? 0.0f : v < -limit ? -limit : v > limit ? limit : v;
}

#endif
