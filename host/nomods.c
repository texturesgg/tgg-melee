/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * The port without the mod runtime (-DTGG_MODS=OFF):
 * what the game, main and the synctest call of it, answering as a runtime
 * with no mods and no hooks would. The event emitters are mods/src/events.c.
 */
#include <stddef.h>

#include "host.h"
#include "internal.h"
#include "tgg_mods.h"

#ifndef TGG_VERSION_STRING
#define TGG_VERSION_STRING "dev"
#endif

const char tgg_game_abi[] = "none";
const char tgg_game_api_version[] = "none";
const char tgg_game_docs_url[] = "https://textures.gg/docs/mods/latest";
const char tgg_game_target[] = "x86_64-windows-gnu (no mods)";
const char tgg_game_version[] = TGG_VERSION_STRING;

int tgg_skipped_mod = -1;
const bool* tgg_mods_off;

static int g_resim;

int tgg_resim(void)
{
    return g_resim;
}

void tgg_mods_set_resim(bool resim)
{
    g_resim = resim;
}

void host_mods_load(const TggConvert* ctx)
{
    (void) ctx;
}

int tgg_mods_state(const tgg_state_region** regions)
{
    *regions = NULL;
    return 0;
}

int tgg_mods_order(const int** order)
{
    *order = NULL;
    return 0;
}

int tgg_mods_has_code(int mod)
{
    (void) mod;
    return 0;
}

const char* tgg_mods_id(int mod)
{
    (void) mod;
    return NULL;
}

void tgg_mods_set_skip(int mod)
{
    (void) mod;
}

bool tgg_mod_offline(int mod)
{
    (void) mod;
    return false;
}

void tgg_mods_set_online(bool online)
{
    (void) online;
}

bool tgg_mods_is_off(int mod)
{
    (void) mod;
    return false;
}

void tgg_mods_each_record(uint32_t kind, tgg_mods_record_fn* fn, void* user)
{
    (void) kind;
    (void) fn;
    (void) user;
}

const char* tgg_mods_name(int mod)
{
    (void) mod;
    return NULL;
}

int tgg_mods_fighters(int mod, const tgg_mods_fighter** fighters)
{
    (void) mod;
    *fighters = NULL;
    return 0;
}

int tgg_mods_costumes(int mod, const tgg_mods_costume** costumes)
{
    (void) mod;
    *costumes = NULL;
    return 0;
}

int tgg_mods_stages(int mod, const tgg_mods_stage** stages)
{
    (void) mod;
    *stages = NULL;
    return 0;
}

int tgg_mods_depends_on(int mod, const char* id)
{
    (void) mod;
    (void) id;
    return 0;
}

int tgg_mods_settings_count(void)
{
    return 0;
}

const tgg_setting* tgg_mods_setting(int i, int* mod, const char** key)
{
    (void) i;
    (void) mod;
    (void) key;
    return NULL;
}

int tgg_mods_setting_changed(int i)
{
    (void) i;
    return -1;
}

int tgg_mods_of(const void* addr)
{
    (void) addr;
    return -1;
}

size_t tgg_mods_state_used(const tgg_state_region* region)
{
    return region->len;
}

void tgg_scripts_frame(void)
{
}

void tgg_scripts_flush(void)
{
}

void tgg_scripts_restored(void)
{
}

void tgg_scripts_stats(void)
{
}

void tgg_scripts_dev_frame(bool netplay, bool replay)
{
    (void) netplay;
    (void) replay;
}

const char* tgg_scripts_dev_error(void)
{
    return NULL;
}

int tgg_scripts_shared_hashes(int* mods, uint32_t* hashes, int cap)
{
    (void) mods;
    (void) hashes;
    (void) cap;
    return 0;
}

void host_script_api_init(void)
{
}
