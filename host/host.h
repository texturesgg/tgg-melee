/* SPDX-License-Identifier: GPL-3.0-or-later */
/* What the host's parts call in each other. */
#ifndef TGG_HOST_H
#define TGG_HOST_H

#include <stdbool.h>

/* sdk/os.c */
void host_os_init(void);
/* Runs every due alarm; called at the frame boundary and whenever the game
 * thread re-enables interrupts. */
void host_run_alarms(void);

/* sdk/audio.c */
/* Mixes the audio frames due and runs the game's AX callback after each;
 * called with interrupts masked, where the AX interrupt would have run. */
void host_audio_pump(void);

/* archives.c */
/* Maps the pack of converted archives HSD_ArchiveParse reads from. */
bool host_archives_open(const char* path);

/* dol.c */
/* Copies what the game keeps in its executable (the fonts) from the disc's
 * main.dol. */
bool host_dol_load(void);

/* input_script.c */
/* Reads $TGG_INPUT_SCRIPT, if set, and drives port 1 from it each frame. */
void host_input_script_open(void);
void host_input_script_frame(unsigned frame);
void host_run_controls_frame(unsigned frame);

/* sdk/vi.c */
/* Starts the first frame; VIWaitForRetrace ends each frame and starts the
 * next. */
void host_vi_begin(void);

#endif
