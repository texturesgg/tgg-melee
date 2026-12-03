/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Where the port keeps its pack, mods and cache (backed by host/support). */
#include "host.h"
#include "convert/tgg_convert.h"
#include "support/tgg_support.h"
/* The port's own code: the API's declarations, without a mod's records */
#define TGG_RUNTIME 1
#include "tgg/files.h"

const char* host_types_path(void)
{
    return tgg_support_types_path();
}

const char* host_symbols_path(void)
{
    return tgg_support_symbols_path();
}

const char* host_pack_path(const TggConvert* ctx)
{
    return tgg_support_pack_path(tgg_convert_version(), tgg_convert_fingerprint(ctx));
}

bool host_pack_default(void)
{
    return tgg_support_pack_default();
}

void host_packs_prune(const TggConvert* ctx)
{
    tgg_support_packs_prune(tgg_convert_version(), tgg_convert_fingerprint(ctx));
}

const char* host_mods_dir(void)
{
    return tgg_support_mods_dir();
}

const char* host_cache_dir(void)
{
    return tgg_support_cache_dir();
}

const char* host_data_dir(void)
{
    return tgg_support_data_dir();
}

/* tgg/files.h: the data folder, without its trailing '/' */
const char* tgg_data_dir(void)
{
    return tgg_support_data_dir_no_slash();
}

const char* host_settings_path(void)
{
    return tgg_support_settings_path();
}

const char* host_prefs_path(void)
{
    return tgg_support_prefs_path();
}

bool host_mkdirs(const char* path)
{
    return tgg_support_mkdirs(path);
}

bool host_mkdirs_for(const char* file)
{
    return tgg_support_mkdirs_for(file);
}
