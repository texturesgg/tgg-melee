/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * MEP-2 (Melee Game Status Protocol) read-only local NDJSON publisher.
 *
 * Publishes `<registry_dir>/<pid>.json` and streams strictly read-only status
 * snapshots (`session`, `online`, `match`, `replay`) and one-shot events
 * (`match_ended`, `replay_saved`, `restarting`) over a Unix domain socket
 * (POSIX, mode 0600) or loopback TCP socket (Windows, 127.0.0.1) without ever
 * blocking the 60fps simulation thread.
 */
#ifndef TGG_HOST_MEP2_H
#define TGG_HOST_MEP2_H

#include <stdint.h>

struct tgg_companion_online;

void host_mep2_init(void);
void host_mep2_poll(uint64_t now_ms);
void host_mep2_set_session(const char* activity, const char* profile, const char* replay_path);
void host_mep2_set_online(const struct tgg_companion_online* status);
void host_mep2_set_match_json(const char* match_json, int structural_changed, uint64_t now_ms);
void host_mep2_set_replay(const char* path, int frame, int paused, uint64_t now_ms);
void host_mep2_emit_match_ended(const char* match_json, const int* winners, int n_winners,
                                const char* end_reason);
void host_mep2_emit_event(const char* name, const char* json_data);
void host_mep2_restarting(void);
void host_mep2_close(void);

#endif
