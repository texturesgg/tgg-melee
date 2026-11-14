/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * The port's functions scripts get (mods/src/script.h), by their names in the
 * script list (mods/src/script_list.inc). A script is handed only those its
 * files name. The rest of the list comes with the generated API.
 */
#include "lua.h"
#include "lualib.h"

#include <cmath>
#include <cstdint>

extern "C" {
#include "tgg/random.h"

void tgg_script_bind(const char* name, int (*fn)(lua_State* L));
void host_script_api_init(void);
}

/* tgg.random(n): 0 to n - 1, from the game's generator, which rolls back */
static int l_random(lua_State* L)
{
    const double n = luaL_checknumber(L, 1);
    if (!(n >= 1 && n <= 2147483647.0 && std::floor(n) == n)) {
        luaL_error(L, "tgg.random takes a whole number from 1");
    }
    lua_pushnumber(L, tgg_random((int) n));
    return 1;
}

/* tgg.random_float(): 0 to 1, from the game's generator */
static int l_random_float(lua_State* L)
{
    lua_pushnumber(L, tgg_random_float());
    return 1;
}

void host_script_api_init(void)
{
    tgg_script_bind("random", l_random);
    tgg_script_bind("random_float", l_random_float);
}
