/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Host OS, alarms, clock, ARAM, disc/archives, paths/prefs, net and lifecycle. */
#ifndef TGG_HOST_IO_H
#define TGG_HOST_IO_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define HOST_MEM1_SIZE (24u * 1024u * 1024u)

typedef struct TggConvert TggConvert;
struct HSD_Archive;
struct GcOverlayFile;

/* sdk/os.c */
void host_os_init(void);
void host_card_init(void);
void host_async_post(void);
uint32_t host_async_posts(void);
/* Runs every due alarm; called at the frame boundary and whenever the game
 * thread re-enables interrupts. */
void host_run_alarms(void);
/* Synctest / rollback interrupt and alarm holds. */
void host_hold_interrupts(bool hold);
void host_hold_alarms(bool hold);
/* Finishes disc, ARAM and memory card work posted so far and fires due alarms. */
void host_io_drain(void);
/* At each retrace under TGG_SYNC_DISC: delivers everything finished. */
void host_io_retrace(void);
/* Saved OS alarms (left untouched by rollback restores). */
#define HOST_ALARMS_MAX 64
typedef struct HostAlarms {
    int count;
    void* alarm[HOST_ALARMS_MAX];
    uint8_t data[HOST_ALARMS_MAX][64];
} HostAlarms;
void host_alarms_save(HostAlarms* alarms);
void host_alarms_load(const HostAlarms* alarms);
/* What host_async_activity counts, by kind, so far */
enum {
    HOST_IO_ALARM_SET,
    HOST_IO_ALARM_CANCEL,
    HOST_IO_ALARM_FIRE,     /* a one-shot alarm */
    HOST_IO_ALARM_PERIODIC, /* the controller poll's */
    HOST_IO_ARAM,           /* ARAM transfers delivered */
    HOST_IO_CARD,
    HOST_IO_DISC,
    HOST_IO_KINDS
};
void host_io_counts(unsigned counts[HOST_IO_KINDS]);
unsigned host_async_activity(void);
unsigned host_resim_arq_delivered(void);

/* sdk/clock.c: with TGG_SYNC_DISC=1 the OS clock follows the retrace count. */
void host_clock_init(void);
void host_clock_set_timescale(float scale);
int host_clock_virtual(void);
void host_clock_advance_to(int64_t target);

/* aram.c */
void host_aram_record_write(uint32_t dest, uint32_t length);
void host_aram_track(bool on);
uint64_t host_aram_mark(void);
void host_aram_undo(uint64_t mark);
void host_aram_forget(uint64_t mark);

/* paths.c, prefs.c & restart.c */
const char* host_types_path(void);
const char* host_symbols_path(void);
const char* host_pack_path(const TggConvert* ctx);
bool host_pack_default(void);
void host_packs_prune(const TggConvert* ctx);
const char* host_mods_dir(void);
const char* host_cache_dir(void);
const char* host_data_dir(void);
const char* host_settings_path(void);
const char* host_prefs_path(void);
void host_prefs_load(void);
int host_prefs_fullscreen(void);
void host_prefs_set_fullscreen(int on);
int host_prefs_volume(void);
void host_prefs_set_volume(int percent);
void host_restart_args(int argc, char** argv);
bool host_mkdirs(const char* path);
bool host_mkdirs_for(const char* file);

/* parallel.c */
void host_parallel(size_t count, void (*fn)(size_t index, void* user),
                   void* user);

/* clean.c */
void host_disc_clean(const char* iso);
void host_disc_overlay(const struct GcOverlayFile* files, size_t count);
void host_disc_add_counted(void);
bool host_free_path(const char* disc_path);

/* archives.c */
typedef enum HostPackStatus {
    HOST_PACK_OK,
    HOST_PACK_MISSING,
    HOST_PACK_STALE, /* made by another converter or other types */
    HOST_PACK_BAD,
} HostPackStatus;
HostPackStatus host_archives_map(const TggConvert* ctx, const char* path);
HostPackStatus host_archives_check(const TggConvert* ctx, const char* path);
int64_t host_archives_pack_count(const TggConvert* ctx, const char* path);
bool host_archives_build(const TggConvert* ctx, const char* path);
void host_archives_each(void (*fn)(uint8_t* copy, size_t size, void* user),
                        void* user);
void host_archives_each_state(void (*fn)(uint8_t* state, size_t size, void* user),
                              void* user);
void host_archives_tick(unsigned keep);
void host_archives_pin(uint8_t* copy);
void host_archives_unpin(uint8_t* copy);
void host_archives_restore_begin(void);
void host_archives_restore_end(void);
struct HSD_Archive* host_archive_private(const char* disc_path);

/* dol.c */
bool host_dol_load(void);

/* net.c */
void host_net_close_all(void);

/* main.c */
bool host_headless(void);
void host_quit(void);

/* companion.c */
typedef int (*host_mod_handoff_fn)(const char* action,
                                   const char* action_json,
                                   char* reason,
                                   int reason_cap,
                                   void* user);
void host_companion_init(void);
void host_companion_frame(void);
bool host_companion_quit_requested(void);
void host_companion_restarting(void);
void host_companion_close(void);
int host_status_set_for_mod(const char* mod_id, const char* key, const char* json_data);
int host_status_emit_for_mod(const char* mod_id, const char* event, const char* json_data);
int host_handoff_register_for_mod(const char* mod_id,
                                  const char* action,
                                  host_mod_handoff_fn fn,
                                  void* user);
void host_companion_clear_mod(const char* mod_id);
void host_companion_clear_mod_topics(const char* mod_id);

#endif
