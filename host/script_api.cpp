/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * The port's functions scripts get (mods/src/script.h): every call in the
 * script list (mods/src/script_list.inc) whose types are plain, generated
 * from curated.json with one way of checking arguments (script_bind.inc).
 * A script is handed only those its files name.
 */
#include "lua.h"
#include "lualib.h"

extern "C" {
#include "script.h"
#include "script_bind.inc"

void host_script_api_init(void);
}

void host_script_api_init(void)
{
#define X(name, fn) tgg_script_bind(name, fn);
    TGG_SCRIPT_BINDINGS(X)
#undef X
}
