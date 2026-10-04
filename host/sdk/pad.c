/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * PAD sampling rate: on the GameCube this sets the SI poll interval in
 * milliseconds (clamped to 1..11 by the caller) for the controller read
 * loop. aurora polls every controller once per frame, so there is nothing
 * to configure; melee-pc's src/pc/misc.c treats it the same way.
 */
#include <dolphin/pad.h>

#include <sdk/sdk.h>

void PADSetSamplingRate(u32 msec)
{
    (void) msec;
}
