/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Rollback, page tracking, synctest, replays, pads, input scripts, control and boot. */
#ifndef TGG_HOST_ROLLBACK_H
#define TGG_HOST_ROLLBACK_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

struct PADStatus;
struct StartMeleeData;

/* track.c */
typedef struct HostTrackSave HostTrackSave;
bool host_track_begin(void);
void host_track_end(void);
bool host_track_active(void);
HostTrackSave* host_track_save_new(void);
HostTrackSave* host_track_undo_new(void);
void host_track_save(HostTrackSave* save);
void host_track_restore(const HostTrackSave* save);
void host_track_forget(const HostTrackSave* save);
size_t host_track_bytes(const HostTrackSave* save);
uint64_t host_track_faults(void);
void host_track_touch(void* ptr, size_t len);
void host_track_copy_added(void* ptr, size_t len);
void host_track_copy_removed(void* ptr);
void host_track_reset(void);
void host_track_bypass(bool on);

/* rollback.c */
bool host_rollback_enabled(void);
unsigned host_match_number(void);
int host_rollback_final_frame(void);
const struct PADStatus* host_rollback_rerun_report(void);
void host_rollback_record_report(const struct PADStatus* report);
bool host_rollback_guessing(void);
void host_rollback_report(void);
void host_rollback_loaded(void);
void host_live_keep(bool begin);

/* synctest.c */
bool host_synctest_enabled(void);
void host_synctest_report(void);

/* replay.c */
bool host_replay_open(void);
bool host_replay_enabled(void);
void host_replay_commit(int final);
void host_replay_match_setup(void);
void host_replay_pad(void);

/* pads.c */
#define HOST_PAD_QUEUE_MAX 8
typedef struct HostPadQueue {
    uint8_t qread, qwrite, qcount, reset;
    uint8_t data[HOST_PAD_QUEUE_MAX * 4 * 16];
} HostPadQueue;
void host_pads_queue_save(HostPadQueue* queue);
void host_pads_queue_load(const HostPadQueue* queue);

/* input.c */
void host_viewer_input_update(void);

/* input_script.c */
void host_input_script_open(void);
void host_input_script_frame(unsigned frame);
void host_run_controls_frame(unsigned frame);

/* control.c */
void host_saves_frame(void);

/* boot.c */
void host_boot_match_env(void);
void host_boot_match_set(const struct StartMeleeData* data, const char* by);
void host_match_from_console(struct StartMeleeData* data, const void* console);
void host_match_to_console(const struct StartMeleeData* data, void* console);

#endif
