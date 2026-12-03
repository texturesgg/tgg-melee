/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Host GameCube DVD layer (host/dvd, backed by nod). */
#ifndef TGG_DVD_H
#define TGG_DVD_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct TggOverlayFile {
    const char* disc_path; /* "/PlFxNr.dat" (leading slash) */
    const char* host_path; /* path on host filesystem */
    size_t size;
} TggOverlayFile;

typedef struct TggDvdFile {
    char* path; /* "/dir/name", malloc'd; caller frees each path and the array */
} TggDvdFile;

typedef void (*TggDvdTouchFn)(void* addr, size_t len);
typedef void (*TggDvdAsyncPostFn)(void);

/* Register rollback write-tracking and async-completion hooks before open. */
void tgg_dvd_set_hooks(TggDvdTouchFn touch, TggDvdAsyncPostFn async_post);

/* Open a GameCube/Wii disc image (.iso/.ciso/.gcz/.rvz/.wia/.wbfs). */
bool tgg_dvd_open(const char* disc_path);
void tgg_dvd_close(void);

/* Replace the active overlay file table and rebuild the merged FST. */
void tgg_dvd_overlay_files(const TggOverlayFile* files, size_t count);

/* List every file in the active disc FST (malloc'd array and paths). */
bool tgg_dvd_list_files(TggDvdFile** files, size_t* count);

/* Read a disc/overlay file synchronously into a malloc'd buffer (thread-safe). */
uint8_t* tgg_dvd_read_file(const char* path, size_t* size);

/* Deliver completed async DVD callbacks on the game thread. Returns count. */
int tgg_dvd_deliver(void);

/* Block until the DVD worker thread has finished all queued commands. */
void tgg_dvd_wait_idle(void);

#ifdef __cplusplus
}
#endif

#endif
