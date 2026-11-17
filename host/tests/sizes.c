/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * The sizes of the structs mods fill in, hand the port in arrays or keep in
 * their records. A mod built for API 1.0 lays them out as 1.0 did, on every
 * minor after it, so they never grow: what a later minor adds goes in their
 * reserved room. Every platform the port runs on has the same sizes (64-bit
 * pointers and size_t, 32-bit int).
 */
#define TGG_RUNTIME 1
#include "tgg/draw.h"
#include "tgg/input.h"
#include "tgg/match.h"
#include "tgg/menu.h"
#include "tgg/mod.h"
#include "tgg/net.h"
#include "tgg/screen.h"
#include "tgg/settings.h"

#define SIZE(type, bytes)                                                                          \
    _Static_assert(sizeof(type) == (bytes), #type " changed size: put what's new in its reserved room")

SIZE(tgg_match, 376);
SIZE(tgg_screen, 80);
SIZE(tgg_match_choose_how, 48);
SIZE(tgg_menu_entry, 120);
SIZE(tgg_setting, 104);
SIZE(tgg_controller_state, 72);
SIZE(tgg_net_addr, 24);
SIZE(tgg_net_interface, 112);
SIZE(tgg_color, 4);
SIZE(tgg_rect, 16);
SIZE(tgg_decl, 136);
SIZE(tgg_state_decl, 136);

int main(void)
{
    return 0;
}
