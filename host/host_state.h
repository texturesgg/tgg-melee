/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Simulation state saving, CoW snapshots, and determinism checksums (state.c, snapshot.c). */
#ifndef TGG_HOST_STATE_H
#define TGG_HOST_STATE_H

#include <stddef.h>
#include <stdint.h>

/* state.c */
typedef struct HostState HostState;
HostState* host_state_new(void);
void host_state_save(HostState* state);
void host_state_restore(const HostState* state);
size_t host_state_bytes(const HostState* state);
void host_state_add_extra(void* ptr, size_t len);
int host_state_game_ranges(uint8_t* ptr[3], size_t len[3]);
void host_state_each_fixed(void (*fn)(uint8_t* ptr, size_t len, void* user), void* user);

/* Snapshots (state.c, snapshot.c) */
typedef struct HostSnapshot HostSnapshot;
HostSnapshot* host_snapshot_take(const HostSnapshot* like);
void host_snapshot_put(const HostSnapshot* s);
void host_snapshot_drop(HostSnapshot* s);
size_t host_snapshot_new_bytes(const HostSnapshot* s);
size_t host_snapshot_alive_bytes(void);
void host_snapshots_boundary(void);
void host_snapshots_match_setup(void);

/* Checksums */
enum { HOST_SUM_FRAME, HOST_SUM_RNG, HOST_SUM_FIGHTERS, HOST_SUM_ITEMS, HOST_SUM_MODS,
       HOST_SUM_PARTS };
extern const char* const host_sum_names[HOST_SUM_PARTS];
void host_state_checksum(uint64_t out[HOST_SUM_PARTS], const char* skip_id);
int host_state_checksum_by_mod(const char* id[], size_t id_len[], uint64_t sum[], int max);

#endif
