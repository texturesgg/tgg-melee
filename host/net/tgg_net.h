/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Host networking layer (host/net, implementing mods/include/tgg/net.h). */
#ifndef TGG_NET_HOST_H
#define TGG_NET_HOST_H

#ifdef __cplusplus
extern "C" {
#endif

typedef int (*TggNetModsOfFn)(const void* addr);
typedef const char* (*TggNetModsIdFn)(int mod);

/* Register the simulation-frame flag pointer and mod-identification callbacks
 * before mods run. Passing NULL clears the corresponding hook. */
void tgg_net_set_hooks(const int* in_logic_frame, TggNetModsOfFn mods_of, TggNetModsIdFn mods_id);

#ifdef __cplusplus
}
#endif

#endif
