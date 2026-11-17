/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Written by mods/api/gen.py from mods/api/curated.json: edit the table. */
#ifndef TGG_TGG_MODE_H
#define TGG_TGG_MODE_H

#include "tgg/version.h"

/** The game modes. */
#define TGG_MODE_TITLE                 0
#define TGG_MODE_MENU                  1
#define TGG_MODE_VS                    2
#define TGG_MODE_CLASSIC               3
#define TGG_MODE_ADVENTURE             4
#define TGG_MODE_ALL_STAR              5
#define TGG_MODE_DEBUG                 6
#define TGG_MODE_DEBUG_SOUND_TEST      7
#define TGG_MODE_HANYU_CSS             8
#define TGG_MODE_HANYU_SSS             9
#define TGG_MODE_CAMERA_MODE           10
#define TGG_MODE_TOY_GALLERY           11
#define TGG_MODE_TOY_LOTTERY           12
#define TGG_MODE_TOY_COLLECTION        13
#define TGG_MODE_DEBUG_VS              14
#define TGG_MODE_TARGET_TEST           15
#define TGG_MODE_SUPER_SUDDEN_DEATH_VS 16
#define TGG_MODE_INVISIBLE_VS          17
#define TGG_MODE_SLOMO_VS              18
#define TGG_MODE_LIGHTNING_VS          19
#define TGG_MODE_CHALLENGER_APPROACH   20
#define TGG_MODE_CLASSIC_GAME_OVER     21
#define TGG_MODE_ADVENTURE_GAME_OVER   22
#define TGG_MODE_ALL_STAR_GAME_OVER    23
#define TGG_MODE_OPENING_MOVIE         24
#define TGG_MODE_DEBUG_CUTSCENE        25
#define TGG_MODE_DEBUG_GAME_OVER       26
#define TGG_MODE_TOURNAMENT            27
#define TGG_MODE_TRAINING              28
#define TGG_MODE_TINY_VS               29
#define TGG_MODE_GIANT_VS              30
#define TGG_MODE_STAMINA_VS            31
#define TGG_MODE_HOME_RUN_CONTEST      32
#define TGG_MODE_TEN_MAN_VS            33
#define TGG_MODE_HUNDRED_MAN_VS        34
#define TGG_MODE_THREE_MINUTE_VS       35
#define TGG_MODE_FIFTEEN_MINUTE_VS     36
#define TGG_MODE_ENDLESS_VS            37
#define TGG_MODE_CRUEL_VS              38
#define TGG_MODE_PROGRESSIVE_SCAN      39
#define TGG_MODE_BOOT                  40
#define TGG_MODE_MEMORY_CARD           41
#define TGG_MODE_CAMERA_VS             42
#define TGG_MODE_EVENT                 43
#define TGG_MODE_SINGLE_BUTTON_VS      44

#ifdef __cplusplus
extern "C" {
#endif

/**
 * The game mode now, a `TGG_MODE_*`.
 * (read, sim, since 1.0)
 */
int tgg_mode(void);

/**
 * Nonzero while a match is on its pause screen.
 * (read, sim, since 1.0)
 */
int tgg_mode_pause_screen(void);

/**
 * Nonzero in a 1P mode: Classic, Adventure, All-Star, the Stadium modes,
 * Training and the special VS that are played alone.
 * (read, sim, since 1.0)
 */
int tgg_mode_single_player(void);

#ifdef __cplusplus
}
#endif

#endif
