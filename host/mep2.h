/* SPDX-License-Identifier: MIT */
/* C99 declarations synced with melee-status 0.2.0 (`bindings/c/include/melee_status.h`),
 * statically linked into tgg-melee via `melee_status::export_c_api!()` in tgg-convert / tgg-gfx.
 * NOTE: The published `melee-status` 0.2.0 crate on crates.io does not ship `bindings/c/include/melee_status.h`
 * in its crate tarball, so CI builds cannot include it from the cargo registry until a future crate release
 * packages the header. Keep this file synced 1:1 with canonical `melee_status.h`. */
#ifndef TGG_HOST_MEP2_H
#define TGG_HOST_MEP2_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define MELEE_STATUS_VERSION_MAJOR 0
#define MELEE_STATUS_VERSION_MINOR 2
#define MELEE_STATUS_VERSION_PATCH 0

typedef struct MeleeStatusServer MeleeStatusServer;

typedef uint8_t MeleeStatusPlayerKind;
enum {
    MELEE_STATUS_PLAYER_HUMAN = 0,
    MELEE_STATUS_PLAYER_CPU = 1,
    MELEE_STATUS_PLAYER_DEMO = 2
};

typedef struct MeleeStatusPlayer {
    uint8_t port;
    MeleeStatusPlayerKind kind;
    uint16_t character_id;
    uint8_t costume;
    uint16_t stocks;
    uint16_t percent;
    uint8_t team;
    const char* character_slug;
    const char* tag;
    const char* connect_code;
} MeleeStatusPlayer;

typedef struct MeleeStatusMatch {
    uint16_t stage_id;
    const char* stage_slug;
    const char* stage_name;
    const char* match_kind;
    uint32_t timer_secs;
    uint32_t time_limit_secs;
    uint8_t has_timer;
    uint8_t has_time_limit;
    uint8_t teams;
    uint8_t paused;
    uint8_t has_frame;
    int32_t frame;
    const MeleeStatusPlayer* players;
    size_t player_count;
} MeleeStatusMatch;

typedef struct MeleeStatusOnline {
    const char* state;
    const char* queue;
    uint64_t search_ms;
    uint8_t has_search_ms;
    const char* const* players;
    size_t player_count;
    uint8_t has_lobby;
    const char* lobby_host;
    const char* const* lobby_players;
    size_t lobby_player_count;
    uint16_t lobby_max;
    const char* reason;
} MeleeStatusOnline;

MeleeStatusServer* melee_status_server_bind(
    const char* host_name,
    const char* host_version,
    const char* dir_override);
void melee_status_server_poll(MeleeStatusServer* server, uint64_t now_ms);
size_t melee_status_server_observer_count(const MeleeStatusServer* server);
void melee_status_server_set_session(
    MeleeStatusServer* server,
    const char* activity,
    const char* profile,
    const char* replay_path);
void melee_status_server_set_online(
    MeleeStatusServer* server,
    const MeleeStatusOnline* online);
void melee_status_server_set_match(
    MeleeStatusServer* server,
    const MeleeStatusMatch* match_state,
    uint64_t now_ms);
void melee_status_server_set_replay(
    MeleeStatusServer* server,
    const char* path,
    int32_t frame,
    uint32_t total_frames,
    uint8_t has_total_frames,
    uint8_t paused,
    uint8_t takeover,
    uint64_t now_ms);
void melee_status_server_emit_match_ended(
    MeleeStatusServer* server,
    const MeleeStatusMatch* final_match,
    const uint8_t* winners,
    size_t winner_count,
    const char* end_reason);
void melee_status_server_emit_replay_saved(
    MeleeStatusServer* server,
    const char* path);
void melee_status_server_emit_restarting(MeleeStatusServer* server);
void melee_status_server_free(MeleeStatusServer* server);

#ifdef __cplusplus
}
#endif

#endif
