/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Internal companion bridge between tgg-melee's host and official mods
 * (tgg.direct-connect, tgg.replay-player, tgg.replay-recorder).
 * Not part of the public mod API; may change without notice. */
#ifndef TGG_INTERNAL_COMPANION_H
#define TGG_INTERNAL_COMPANION_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define TGG_COMPANION_MAX_PLAYERS 8
#define TGG_COMPANION_UNHANDLED 1

typedef struct tgg_companion_online {
    /* "idle", "connecting", "signing-in", "choosing", "searching", "matched",
     * "room-waiting", "room-playing", "getting-mods", "ended" */
    const char* state;
    const char* queue_label;
    uint64_t search_ms;
    /* Other players in a matched session (empty when not matched) */
    const char* players[TGG_COMPANION_MAX_PLAYERS];
    int n_players;
    /* Room fields (empty when not in a room) */
    const char* room_code;
    const char* room_link;
    const char* room_host;
    const char* room_players[TGG_COMPANION_MAX_PLAYERS];
    int room_n_players;
    int room_max;
    /* Device sign-in fields (when state is "signing-in") */
    const char* signin_url;
    const char* signin_code;
    /* Human-readable reason (when state is "ended") */
    const char* why;
} tgg_companion_online;

/* Command callback registered by a mod (e.g. tgg.direct-connect, tgg.replay-player).
 * `cmd` is the command name (e.g. "start_search", "stop_search", "host_room",
 * "join_room", "leave_room", "leave_match", "load_replay").
 * `arg` is optional (e.g. room code for "join_room", mode for "start_search",
 * file path for "load_replay"), else "".
 * Return:
 *   0 on success (handled),
 *   TGG_COMPANION_UNHANDLED (>0) if this handler does not recognize `cmd`,
 *   <0 on failure (handled with error; optionally write a short machine reason
 *      like "in-match", "busy", "invalid", "bad-replay", "failed" into `reason`). */
typedef int (*tgg_companion_cmd_fn)(const char* cmd, const char* arg,
                                    char* reason, int reason_cap);

void tgg_companion_add_cap(const char* cap);
void tgg_companion_set_online(const tgg_companion_online* status);
void tgg_companion_set_replay(const char* path);
void tgg_companion_emit_event(const char* name, const char* json_data);
void tgg_companion_on_command(tgg_companion_cmd_fn fn);

#ifdef __cplusplus
}
#endif

#endif
