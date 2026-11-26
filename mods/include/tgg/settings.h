/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * Settings: values the player picks, kept where the port keeps its data and
 * changed on the Mods page. Each declares a variable of the mod's own, which
 * the port fills before TGG_INIT runs, from the player's saved value or the
 * default:
 *
 *     static int sort;
 *     TGG_SETTING_CHOICE(sort, "sort", "Sort", 0, "Newest first", "Oldest first");
 *
 *     static int show_cpus;
 *     TGG_SETTING_BOOL(show_cpus, "cpus", "Show CPU games", 1);
 *
 *     static char folder[512];
 *     TGG_SETTING_TEXT(folder, "folder", "Replay folder", "");
 *
 * The variable is the setting: read it anywhere. It changes only between
 * matches (the Mods page, tgg_setting_store), never during one, so
 * simulation code sees the same value for a whole match.
 *
 * Values are saved in settings.json in the port's data folder, by mod id and
 * key. TGG_SET in the environment overrides them for a run:
 * TGG_SET="tgg.replay-browser:folder=/home/me/Slippi;tgg.replay-browser:sort=1".
 *
 * Docs: https://textures.gg/docs/mods/latest/guides/settings
 */
#ifndef TGG_SETTINGS_H
#define TGG_SETTINGS_H

#include "tgg/mod.h"

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/** What kind of value a setting holds. */
enum {
    TGG_SETTING_KIND_BOOL = 1,   /* int, 0 or 1 */
    TGG_SETTING_KIND_INT = 2,    /* int, min to max */
    TGG_SETTING_KIND_CHOICE = 3, /* int, an index into choices */
    TGG_SETTING_KIND_TEXT = 4,   /* char[size], a string such as a path */
};

/** A setting's description: what the TGG_SETTING_* macros write. */
typedef struct tgg_setting {
    int kind;
    const char* label;
    void* var;
    size_t size;
    int def, min, max;
    const char* def_text;
    const char* const* choices;
    int n_choices;
    /** Room for what later versions add. The TGG_SETTING_ macros zero it. */
    const void* reserved[4];
} tgg_setting;

#define TGG_SETTING_DESC_ TGG_CAT_(tgg_setting_, __LINE__)

/**
 * Or'ed into a setting's kind by the _LOCAL macros: the setting is this
 * player's own, such as their input delay or the address they last joined,
 * and isn't part of the mod-set id, so two players can differ in it. Only
 * for a setting that never changes how a match plays.
 */
#define TGG_SETTING_LOCAL 0x100

/** A yes or no, in an int: 0 or 1. */
#define TGG_SETTING_BOOL(var, key, label, def) TGG_SETTING_BOOL_(0, var, key, label, def)
/** A yes or no that is the player's own (TGG_SETTING_LOCAL). */
#define TGG_SETTING_BOOL_LOCAL(var, key, label, def)                           \
    TGG_SETTING_BOOL_(TGG_SETTING_LOCAL, var, key, label, def)
#define TGG_SETTING_BOOL_(flags, var, key, label, def)                         \
    _Static_assert(sizeof(var) == sizeof(int), "TGG_SETTING_BOOL: " #var " must be an int"); \
    static const tgg_setting TGG_SETTING_DESC_ = {                             \
        TGG_SETTING_KIND_BOOL | (flags), (label), &(var), sizeof(var), (def), 0, 1, 0, 0, 0}; \
    TGG_RECORD_(TGG_KIND_SETTING, key, &TGG_SETTING_DESC_)

/** A number from min to max, in an int. */
#define TGG_SETTING_INT(var, key, label, def, min, max)                        \
    TGG_SETTING_INT_(0, var, key, label, def, min, max)
/** A number that is the player's own (TGG_SETTING_LOCAL). */
#define TGG_SETTING_INT_LOCAL(var, key, label, def, min, max)                  \
    TGG_SETTING_INT_(TGG_SETTING_LOCAL, var, key, label, def, min, max)
#define TGG_SETTING_INT_(flags, var, key, label, def, min, max)                \
    _Static_assert(sizeof(var) == sizeof(int), "TGG_SETTING_INT: " #var " must be an int"); \
    static const tgg_setting TGG_SETTING_DESC_ = {                             \
        TGG_SETTING_KIND_INT | (flags), (label), &(var), sizeof(var), (def), (min), (max), 0, 0, 0}; \
    TGG_RECORD_(TGG_KIND_SETTING, key, &TGG_SETTING_DESC_)

/** One of a list of choices, in an int: the index of the choice, from 0.
 * The choices are strings; settings.json keeps the chosen one's text. */
#define TGG_SETTING_CHOICE(var, key, label, def, ...)                          \
    TGG_SETTING_CHOICE_(0, var, key, label, def, __VA_ARGS__)
/** A choice that is the player's own (TGG_SETTING_LOCAL). */
#define TGG_SETTING_CHOICE_LOCAL(var, key, label, def, ...)                    \
    TGG_SETTING_CHOICE_(TGG_SETTING_LOCAL, var, key, label, def, __VA_ARGS__)
#define TGG_SETTING_CHOICE_(flags, var, key, label, def, ...)                  \
    _Static_assert(sizeof(var) == sizeof(int), "TGG_SETTING_CHOICE: " #var " must be an int"); \
    static const char* const TGG_CAT_(TGG_SETTING_DESC_, _choices)[] = {__VA_ARGS__}; \
    static const tgg_setting TGG_SETTING_DESC_ = {                             \
        TGG_SETTING_KIND_CHOICE | (flags), (label), &(var), sizeof(var), (def), 0, 0, 0, \
        TGG_CAT_(TGG_SETTING_DESC_, _choices),                                 \
        (int) (sizeof(TGG_CAT_(TGG_SETTING_DESC_, _choices)) / sizeof(const char*))}; \
    TGG_RECORD_(TGG_KIND_SETTING, key, &TGG_SETTING_DESC_)

/** A string, such as a folder, in a char array; a longer value is cut. */
#define TGG_SETTING_TEXT(var, key, label, def) TGG_SETTING_TEXT_(0, var, key, label, def)
/** A string that is the player's own (TGG_SETTING_LOCAL). */
#define TGG_SETTING_TEXT_LOCAL(var, key, label, def)                           \
    TGG_SETTING_TEXT_(TGG_SETTING_LOCAL, var, key, label, def)
#define TGG_SETTING_TEXT_(flags, var, key, label, def)                         \
    _Static_assert(sizeof(var) > sizeof(char*), "TGG_SETTING_TEXT: " #var " must be a char array"); \
    static const tgg_setting TGG_SETTING_DESC_ = {                             \
        TGG_SETTING_KIND_TEXT | (flags), (label), (var), sizeof(var), 0, 0, 0, (def), 0, 0}; \
    TGG_RECORD_(TGG_KIND_SETTING, key, &TGG_SETTING_DESC_)

/**
 * Saves a setting the mod changed itself: set the variable, then call this
 * with its address, from presentation code outside a match (a screen, say).
 * The value is checked as the Mods page would (a number kept in range, a
 * choice that exists) and written to settings.json. Returns 0, or -1 when
 * `var` isn't one of the mod's settings or a match is running (the variable
 * then goes back to its saved value).
 */
#define tgg_setting_store(var) tgg_setting_store_(&tgg_self_, (var))
int tgg_setting_store_(const void* self, const void* var);

#ifdef __cplusplus
}
#endif

#endif
