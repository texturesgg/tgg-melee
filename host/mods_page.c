/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * The port's built-in Mods & Settings page (Y on the main menu, or Options > Mods).
 * Lists port Display & Audio preferences, loaded mods, the screens they declare,
 * and their settings (tgg/settings.h), which it changes and saves.
 */
#include <dolphin/vi.h>

#include <stdio.h>
#include <string.h>

#include "host_io.h"
#include "host_ui.h"
#include "tgg_mods.h"
/* The port's own code: the API's declarations, without a mod's records */
#define TGG_RUNTIME 1
#include "tgg/draw.h"
#include "tgg/input.h"
#include "tgg/screen.h"
#include "tgg/settings.h"
#include "ui.h"

typedef enum {
    ROW_SCREEN,
    ROW_MOD,
    ROW_SETTING,
    ROW_PORT_HEADER,
    ROW_PORT_FULLSCREEN,
    ROW_PORT_VOLUME,
} RowKind;

enum {
    MOD_FILTER_ALL = 0,
    MOD_FILTER_GAMEPLAY = 1,
    MOD_FILTER_DISPLAY = 2,
    MOD_FILTER_OFFLINE = 3,
    MOD_FILTER_COUNT = 4,
};

typedef struct Row {
    RowKind kind;
    int index; /* the screen, or the setting */
    int mod;
} Row;

static struct {
    Row rows[256];
    int n;
    int sel;
    int top;
    int filter;
    int counts[MOD_FILTER_COUNT]; /* configurable mods per category */
    int confirm_reset;
    int confirm_yes;
    int confirm_mod;
    int last_nonzero_volume;
    char message[160];
    int message_frames;
} page;

static void page_say(const char* text)
{
    snprintf(page.message, sizeof page.message, "%s", text);
    page.message_frames = 150;
}

static int port_fullscreen_modified(void)
{
    return VIGetWindowFullscreen() || host_prefs_fullscreen();
}

static int port_volume_modified(void)
{
    return host_prefs_volume() != 100;
}

static int port_settings_modified_count(void)
{
    return (port_fullscreen_modified() ? 1 : 0) + (port_volume_modified() ? 1 : 0);
}

static int port_settings_reset_all(void)
{
    int n = 0;
    if (port_fullscreen_modified()) {
        host_prefs_set_fullscreen(0);
        n++;
    }
    if (port_volume_modified()) {
        host_prefs_set_volume(100);
        page.last_nonzero_volume = 100;
        n++;
    }
    return n;
}

static int filter_matches_mod(int filter, int mod)
{
    if (filter == MOD_FILTER_ALL) {
        return 1;
    }
    const int cls = tgg_mods_class(mod);
    if (filter == MOD_FILTER_GAMEPLAY) {
        return cls == TGG_MOD_CLASS_GAMEPLAY;
    }
    if (filter == MOD_FILTER_DISPLAY) {
        return cls == TGG_MOD_CLASS_DISPLAY;
    }
    if (filter == MOD_FILTER_OFFLINE) {
        return cls == TGG_MOD_CLASS_OFFLINE;
    }
    return 1;
}

static void page_build(void)
{
    const int n_screens = host_screens_count();
    page.n = 0;
    for (int f = 0; f < MOD_FILTER_COUNT; f++) {
        page.counts[f] = 0;
    }
    if (page.filter == MOD_FILTER_ALL) {
        page.rows[page.n++] = (Row) { ROW_PORT_HEADER, 0, -1 };
        page.rows[page.n++] = (Row) { ROW_PORT_FULLSCREEN, 0, -1 };
        page.rows[page.n++] = (Row) { ROW_PORT_VOLUME, 0, -1 };
    }
    const int* order;
    const int n_mods = tgg_mods_order(&order);
    for (int i = 0; i < n_mods; i++) {
        const int mod = order[i];
        int has = 0;
        for (int s = 0; s < n_screens; s++) {
            int smod = -1;
            const tgg_screen* scr = host_screens_get(s, &smod);
            has |= smod == mod && scr != NULL && scr->title != NULL;
        }
        for (int k = 0; k < tgg_mods_settings_count(); k++) {
            int m;
            const char* key;
            tgg_mods_setting(k, &m, &key);
            has |= m == mod;
        }
        if (!has) {
            continue;
        }
        page.counts[MOD_FILTER_ALL]++;
        const int cls = tgg_mods_class(mod);
        if (cls == TGG_MOD_CLASS_GAMEPLAY) {
            page.counts[MOD_FILTER_GAMEPLAY]++;
        } else if (cls == TGG_MOD_CLASS_OFFLINE) {
            page.counts[MOD_FILTER_OFFLINE]++;
        } else {
            page.counts[MOD_FILTER_DISPLAY]++;
        }
        if (!filter_matches_mod(page.filter, mod) || page.n >= 250) {
            continue;
        }
        page.rows[page.n++] = (Row) { ROW_MOD, i, mod };
        for (int s = 0; s < n_screens && page.n < 250; s++) {
            int smod = -1;
            const tgg_screen* scr = host_screens_get(s, &smod);
            if (smod == mod && scr != NULL && scr->title != NULL) {
                page.rows[page.n++] = (Row) { ROW_SCREEN, s, mod };
            }
        }
        for (int k = 0; k < tgg_mods_settings_count() && page.n < 250; k++) {
            int m;
            const char* key;
            tgg_mods_setting(k, &m, &key);
            if (m == mod) {
                page.rows[page.n++] = (Row) { ROW_SETTING, k, mod };
            }
        }
    }
}

static int is_header(RowKind kind)
{
    return kind == ROW_MOD || kind == ROW_PORT_HEADER;
}

static int selectable(int i)
{
    return i >= 0 && i < page.n && !is_header(page.rows[i].kind);
}

static void page_clamp_sel(void)
{
    if (page.n == 0) {
        page.sel = 0;
        page.top = 0;
        return;
    }
    if (!selectable(page.sel)) {
        page.sel = 0;
        while (page.sel < page.n && !selectable(page.sel)) {
            page.sel++;
        }
    }
    if (page.top > page.sel) {
        page.top = page.sel;
    }
}

static void page_enter(int from_match)
{
    (void) from_match;
    page.confirm_reset = 0;
    page.confirm_yes = 0;
    page.message_frames = 0;
    if (page.last_nonzero_volume <= 0) {
        const int vol = host_prefs_volume();
        page.last_nonzero_volume = vol > 0 ? vol : 100;
    }
    page_build();
    page_clamp_sel();
}

static void setting_value(const tgg_setting* d, char* out, size_t cap)
{
    switch (d->kind) {
    case TGG_SETTING_KIND_BOOL:
        snprintf(out, cap, "%s", *(const int*) d->var ? "On" : "Off");
        break;
    case TGG_SETTING_KIND_INT:
        snprintf(out, cap, "%d", *(const int*) d->var);
        break;
    case TGG_SETTING_KIND_CHOICE: {
        const int v = *(const int*) d->var;
        snprintf(out, cap, "%s", v >= 0 && v < d->n_choices ? d->choices[v] : "?");
        break;
    }
    default:
        snprintf(out, cap, "%s", ((const char*) d->var)[0] != '\0' ? (const char*) d->var : "(none)");
        break;
    }
}

static int setting_is_modified(int k)
{
    int mod;
    const char* key;
    const tgg_setting* d = tgg_mods_setting(k, &mod, &key);
    if (d == NULL) {
        return 0;
    }
    switch (d->kind) {
    case TGG_SETTING_KIND_BOOL:
        return (*(const int*) d->var != 0) != (d->def != 0);
    case TGG_SETTING_KIND_INT:
    case TGG_SETTING_KIND_CHOICE:
        return *(const int*) d->var != d->def;
    default: {
        const char* def = d->def_text != NULL ? d->def_text : "";
        return strcmp((const char*) d->var, def) != 0;
    }
    }
}

static int setting_reset_one(int k)
{
    int mod;
    const char* key;
    const tgg_setting* d = tgg_mods_setting(k, &mod, &key);
    if (d == NULL || !setting_is_modified(k)) {
        return 0;
    }
    if (d->kind == TGG_SETTING_KIND_TEXT) {
        const char* def = d->def_text != NULL ? d->def_text : "";
        snprintf((char*) d->var, d->size, "%s", def);
    } else {
        *(int*) d->var = d->def;
    }
    tgg_mods_setting_changed(k);
    return 1;
}

static int mod_settings_counts(int mod, int* modified_out)
{
    int total = 0;
    int modified = 0;
    for (int k = 0; k < tgg_mods_settings_count(); k++) {
        int m;
        const char* key;
        tgg_mods_setting(k, &m, &key);
        if (m == mod) {
            total++;
            if (setting_is_modified(k)) {
                modified++;
            }
        }
    }
    if (modified_out != NULL) {
        *modified_out = modified;
    }
    return total;
}

static int mod_reset_all(int mod)
{
    int changed = 0;
    for (int k = 0; k < tgg_mods_settings_count(); k++) {
        int m;
        const char* key;
        tgg_mods_setting(k, &m, &key);
        if (m == mod && setting_reset_one(k)) {
            changed++;
        }
    }
    return changed;
}

/* Left and right step a setting; A steps it forward */
static void setting_step(int k, int dir)
{
    int mod;
    const char* key;
    const tgg_setting* d = tgg_mods_setting(k, &mod, &key);
    if (d == NULL || d->kind == TGG_SETTING_KIND_TEXT) {
        tgg_sound_menu(3);
        return;
    }
    int* v = d->var;
    switch (d->kind) {
    case TGG_SETTING_KIND_BOOL:
        *v = !*v;
        break;
    case TGG_SETTING_KIND_INT:
        *v += dir;
        *v = *v < d->min ? d->max : *v > d->max ? d->min : *v;
        break;
    default:
        if (d->n_choices <= 0) {
            tgg_sound_menu(3);
            return;
        }
        *v = ((*v + dir) % d->n_choices + d->n_choices) % d->n_choices;
        break;
    }
    tgg_mods_setting_changed(k);
    tgg_sound_menu(2);
}

#define ROW_H 36.0f
#define FILTER_Y 66.0f
#define FILTER_H 26.0f
#define LIST_Y 100.0f
#define LIST_ROWS 9

static void page_jump(int by)
{
    if (page.n == 0) {
        return;
    }
    int target = page.sel + by;
    if (target < 0) {
        target = 0;
    }
    if (target >= page.n) {
        target = page.n - 1;
    }
    const int step = by >= 0 ? 1 : -1;
    int i = target;
    while (i >= 0 && i < page.n && !selectable(i)) {
        i += step;
    }
    if (!selectable(i)) {
        i = target;
        while (i >= 0 && i < page.n && !selectable(i)) {
            i -= step;
        }
    }
    if (selectable(i) && i != page.sel) {
        page.sel = i;
        tgg_sound_menu(2);
    }
}

static void page_cycle_filter(void)
{
    for (int step = 1; step <= MOD_FILTER_COUNT; step++) {
        const int next = (page.filter + step) % MOD_FILTER_COUNT;
        if (next == MOD_FILTER_ALL || page.counts[next] > 0) {
            if (next != page.filter) {
                page.filter = next;
                page.sel = 0;
                page.top = 0;
                page_build();
                page_clamp_sel();
                tgg_sound_menu(2);
            }
            return;
        }
    }
}

static void page_frame(void)
{
    if (page.message_frames > 0) {
        page.message_frames--;
    }
    const uint32_t in = tgg_menu_input();

    if (page.confirm_reset) {
        if (in & (TGG_MENU_LEFT | TGG_MENU_RIGHT)) {
            page.confirm_yes = !page.confirm_yes;
            tgg_sound_menu(2);
        } else if (in & TGG_MENU_BACK) {
            page.confirm_reset = 0;
            page.confirm_yes = 0;
            tgg_sound_menu(0);
        } else if (in & (TGG_MENU_ACCEPT | TGG_MENU_START)) {
            if (page.confirm_yes) {
                if (page.confirm_mod < 0) {
                    const int n = port_settings_reset_all();
                    char msg[160];
                    snprintf(msg, sizeof msg, "Reset Display & Audio (%d %s).", n,
                             n == 1 ? "setting" : "settings");
                    page_say(msg);
                } else {
                    const int n = mod_reset_all(page.confirm_mod);
                    char msg[160];
                    snprintf(msg, sizeof msg, "Reset %s (%d %s).", tgg_mods_name(page.confirm_mod),
                             n, n == 1 ? "setting" : "settings");
                    page_say(msg);
                }
                tgg_sound_menu(1);
            } else {
                tgg_sound_menu(0);
            }
            page.confirm_reset = 0;
            page.confirm_yes = 0;
        }
        return;
    }

    if (in & TGG_MENU_BACK) {
        tgg_sound_menu(0);
        tgg_screen_close();
        return;
    }
    if (in & TGG_MENU_Z) {
        page_cycle_filter();
        return;
    }
    if (page.n == 0) {
        return;
    }
    if (in & (TGG_MENU_UP | TGG_MENU_DOWN)) {
        const int dir = in & TGG_MENU_UP ? -1 : 1;
        int i = page.sel;
        do {
            i = (i + dir + page.n) % page.n;
        } while (!selectable(i) && i != page.sel);
        if (i != page.sel) {
            page.sel = i;
            tgg_sound_menu(2);
        }
    }
    if (in & TGG_MENU_L || tgg_key_pressed(TGG_KEY_PAGEUP)) {
        page_jump(-LIST_ROWS);
    }
    if (in & TGG_MENU_R || tgg_key_pressed(TGG_KEY_PAGEDOWN)) {
        page_jump(LIST_ROWS);
    }
    const Row* r = &page.rows[page.sel];
    if (r->kind == ROW_PORT_FULLSCREEN) {
        if (in & (TGG_MENU_LEFT | TGG_MENU_RIGHT | TGG_MENU_ACCEPT)) {
            host_prefs_set_fullscreen(!VIGetWindowFullscreen());
            tgg_sound_menu(2);
        } else if (in & TGG_MENU_X) {
            if (port_fullscreen_modified()) {
                host_prefs_set_fullscreen(0);
                page_say("Reset Fullscreen to default.");
                tgg_sound_menu(2);
            } else {
                page_say("Already at default.");
                tgg_sound_menu(3);
            }
        }
    } else if (r->kind == ROW_PORT_VOLUME) {
        if (in & (TGG_MENU_LEFT | TGG_MENU_RIGHT)) {
            const int cur = host_prefs_volume();
            const int delta = (in & TGG_MENU_LEFT) ? -5 : 5;
            int next = cur + delta;
            if (next < 0) {
                next = 0;
            } else if (next > 100) {
                next = 100;
            }
            if (next != cur) {
                if (next > 0) {
                    page.last_nonzero_volume = next;
                }
                host_prefs_set_volume(next);
                tgg_sound_menu(2);
            } else {
                tgg_sound_menu(3);
            }
        } else if (in & TGG_MENU_ACCEPT) {
            const int cur = host_prefs_volume();
            if (cur > 0) {
                page.last_nonzero_volume = cur;
                host_prefs_set_volume(0);
            } else {
                host_prefs_set_volume(page.last_nonzero_volume > 0 ? page.last_nonzero_volume
                                                                   : 100);
            }
            tgg_sound_menu(2);
        } else if (in & TGG_MENU_X) {
            if (port_volume_modified()) {
                host_prefs_set_volume(100);
                page.last_nonzero_volume = 100;
                page_say("Reset Master volume to 100%.");
                tgg_sound_menu(2);
            } else {
                page_say("Already at default.");
                tgg_sound_menu(3);
            }
        }
    } else if (r->kind == ROW_SETTING && (in & (TGG_MENU_LEFT | TGG_MENU_RIGHT | TGG_MENU_ACCEPT))) {
        setting_step(r->index, in & TGG_MENU_LEFT ? -1 : 1);
    } else if (r->kind == ROW_SCREEN && (in & TGG_MENU_ACCEPT)) {
        tgg_sound_menu(1);
        tgg_screen_open(host_screens_get(r->index, NULL));
    } else if (r->kind == ROW_SETTING && (in & TGG_MENU_X)) {
        int mod;
        const char* key;
        const tgg_setting* d = tgg_mods_setting(r->index, &mod, &key);
        if (setting_reset_one(r->index)) {
            char msg[160];
            snprintf(msg, sizeof msg, "Reset %s to default.",
                     d != NULL && d->label != NULL ? d->label : key);
            page_say(msg);
            tgg_sound_menu(2);
        } else {
            page_say("Already at default.");
            tgg_sound_menu(3);
        }
    }
    if (in & TGG_MENU_Y) {
        if (r->mod < 0) {
            if (port_settings_modified_count() == 0) {
                page_say("Display & Audio is already at defaults.");
                tgg_sound_menu(3);
            } else {
                page.confirm_reset = 1;
                page.confirm_yes = 0;
                page.confirm_mod = -1;
                tgg_sound_menu(1);
            }
        } else {
            int modified = 0;
            const int total = mod_settings_counts(r->mod, &modified);
            if (total == 0) {
                page_say("This mod has no settings to reset.");
                tgg_sound_menu(3);
            } else if (modified == 0) {
                char msg[160];
                snprintf(msg, sizeof msg, "%s is already at defaults.", tgg_mods_name(r->mod));
                page_say(msg);
                tgg_sound_menu(3);
            } else {
                page.confirm_reset = 1;
                page.confirm_yes = 0;
                page.confirm_mod = r->mod;
                tgg_sound_menu(1);
            }
        }
    }
}

static void draw_class_badge(float right_x, float y, int cls)
{
    const char* label = cls == TGG_MOD_CLASS_GAMEPLAY  ? "Gameplay"
                        : cls == TGG_MOD_CLASS_OFFLINE ? "Offline"
                                                       : "Display";
    const tgg_color fill = cls == TGG_MOD_CLASS_GAMEPLAY  ? TGG_RGBA(246, 200, 56, 36)
                           : cls == TGG_MOD_CLASS_OFFLINE ? TGG_RGBA(164, 124, 242, 36)
                                                          : TGG_RGBA(94, 152, 255, 36);
    const tgg_color border = cls == TGG_MOD_CLASS_GAMEPLAY  ? TGG_RGBA(246, 200, 56, 175)
                             : cls == TGG_MOD_CLASS_OFFLINE ? TGG_RGBA(178, 146, 248, 170)
                                                            : TGG_RGBA(126, 178, 255, 165);
    const tgg_color fg = cls == TGG_MOD_CLASS_GAMEPLAY  ? TGG_UI_TEXT_GOLD
                         : cls == TGG_MOD_CLASS_OFFLINE ? TGG_RGBA(210, 190, 255, 255)
                                                        : TGG_RGBA(168, 206, 255, 255);
    const float w = tgg_draw_text_width(13.0f, label) + 14.0f;
    tgg_ui_chip(right_x - w, y, w, 19.0f, fill, border);
    tgg_draw_text(right_x - w * 0.5f, y + 3.0f, 13.0f, fg, TGG_ALIGN_CENTER, label);
}

static void draw_filter_strip(float list_x, float list_w)
{
    static const char* const labels[MOD_FILTER_COUNT] = {
        "All",
        "Gameplay",
        "Display",
        "Offline",
    };
    float x = list_x;
    for (int f = 0; f < MOD_FILTER_COUNT; f++) {
        char pill[40];
        snprintf(pill, sizeof pill, "%s %d", labels[f], page.counts[f]);
        const float w = tgg_draw_text_width(14.0f, pill) + 20.0f;
        const int active = page.filter == f;
        const int empty = f != MOD_FILTER_ALL && page.counts[f] == 0;
        tgg_color bg = active ? TGG_UI_BG_ROW_FOCUS : TGG_UI_BG_CHIP;
        tgg_color border = active ? TGG_UI_BORDER_FOCUS : TGG_UI_BORDER_ROW;
        tgg_color fg = active ? TGG_UI_TEXT_INK
                              : (empty ? TGG_RGBA(126, 138, 174, 150) : TGG_UI_TEXT_MUTED);
        tgg_ui_rounded_rect(x, FILTER_Y, w, FILTER_H, FILTER_H * 0.5f, bg, border,
                            active ? 1.4f : 1.0f);
        tgg_draw_text(x + w * 0.5f, FILTER_Y + 6.0f, 14.0f, fg, TGG_ALIGN_CENTER, pill);
        x += w + 8.0f;
    }

    const tgg_ui_hint z_hint = { TGG_UI_BTN_Z, "Filter" };
    const float hw = tgg_ui_hint_bar_width(&z_hint, 1, 14.0f);
    tgg_ui_hint_bar(&z_hint, 1, list_x + list_w - hw * 0.5f, FILTER_Y + FILTER_H * 0.5f, 14.0f);
}

static void draw_reset_modal(void)
{
    const tgg_rect b = tgg_draw_bounds();
    tgg_draw_rect(b.x, b.y, b.w, b.h, TGG_RGBA(4, 7, 18, 175));
    const float x = 140.0f, y = 152.0f, w = 360.0f, h = 166.0f;
    tgg_ui_modal(x, y, w, h);

    char title[120], fit[120];
    snprintf(title, sizeof title, "Reset %s?",
             page.confirm_mod < 0 ? "Display & Audio" : tgg_mods_name(page.confirm_mod));
    tgg_draw_text_fit(fit, sizeof fit, 22.0f, w - 32.0f, title);
    tgg_draw_text(x + w * 0.5f, y + 20.0f, 22.0f, TGG_UI_TEXT_PRIMARY, TGG_ALIGN_CENTER, fit);

    int modified = 0;
    if (page.confirm_mod < 0) {
        modified = port_settings_modified_count();
    } else {
        mod_settings_counts(page.confirm_mod, &modified);
    }
    char sub[120];
    snprintf(sub, sizeof sub, "Restore %d modified %s to default.", modified,
             modified == 1 ? "setting" : "settings");
    tgg_draw_text(x + w * 0.5f, y + 60.0f, 15.5f, TGG_UI_TEXT_MUTED, TGG_ALIGN_CENTER, sub);

    const float btn_y = y + h - 48.0f;
    const float btn_w = 140.0f;
    const float btn_h = 30.0f;
    const int cancel_on = !page.confirm_yes;
    const int reset_on = page.confirm_yes;

    tgg_ui_rounded_rect(x + 28.0f, btn_y, btn_w, btn_h, btn_h * 0.5f,
                        cancel_on ? TGG_UI_BG_ROW_FOCUS : TGG_UI_BG_CHIP,
                        cancel_on ? TGG_UI_BORDER_FOCUS : TGG_UI_BORDER_ROW,
                        cancel_on ? 1.5f : 1.0f);
    tgg_draw_text(x + 28.0f + btn_w * 0.5f, btn_y + 7.0f, 16.0f,
                  cancel_on ? TGG_UI_TEXT_INK : TGG_UI_TEXT_PRIMARY, TGG_ALIGN_CENTER, "Cancel");

    tgg_ui_rounded_rect(x + w - 28.0f - btn_w, btn_y, btn_w, btn_h, btn_h * 0.5f,
                        reset_on ? TGG_UI_BG_ROW_FOCUS : TGG_UI_BG_CHIP,
                        reset_on ? TGG_UI_BORDER_FOCUS : TGG_UI_BORDER_ROW,
                        reset_on ? 1.5f : 1.0f);
    tgg_draw_text(x + w - 28.0f - btn_w * 0.5f, btn_y + 7.0f, 16.0f,
                  reset_on ? TGG_UI_TEXT_INK : TGG_UI_TEXT_GOLD, TGG_ALIGN_CENTER, "Reset");
}

static void page_draw(void)
{
    int mod_groups = 0;
    for (int i = 0; i < page.n; i++) {
        if (page.rows[i].kind == ROW_MOD) {
            mod_groups++;
        }
    }
    char sub[48] = "";
    if (page.counts[MOD_FILTER_ALL] > 0) {
        if (page.filter == MOD_FILTER_ALL) {
            snprintf(sub, sizeof sub, "%d %s", mod_groups, mod_groups == 1 ? "mod" : "mods");
        } else {
            snprintf(sub, sizeof sub, "%d of %d mods", mod_groups, page.counts[MOD_FILTER_ALL]);
        }
    }
    tgg_ui_header("Mods", sub);

    const float list_x = 56.0f;
    const float list_w = 528.0f;
    if (page.counts[MOD_FILTER_ALL] > 0) {
        draw_filter_strip(list_x, list_w);
    }

    if (page.n == 0) {
        tgg_ui_panel(110.0f, 184.0f, 420.0f, 92.0f);
        tgg_draw_text(320.0f, 217.0f, 21.0f, TGG_UI_TEXT_MUTED, TGG_ALIGN_CENTER,
                      page.counts[MOD_FILTER_ALL] == 0 ? "None of your mods have settings."
                                                       : "No mods in this category.");
    }
    if (page.sel < page.top) {
        page.top = page.sel;
    }
    if (page.sel >= page.top + LIST_ROWS) {
        page.top = page.sel - LIST_ROWS + 1;
    }
    if (page.top > 0 && is_header(page.rows[page.top - 1].kind) &&
        page.sel - (page.top - 1) < LIST_ROWS)
    {
        page.top--;
    }

    for (int i = page.top; i < page.n && i < page.top + LIST_ROWS; i++) {
        const Row* r = &page.rows[i];
        const float y = LIST_Y + ROW_H * (float) (i - page.top);
        const int on = i == page.sel;
        char text[160];
        if (r->kind == ROW_PORT_HEADER) {
            tgg_draw_text(list_x + 4.0f, y + 11.0f, 18.5f, TGG_UI_TEXT_MUTED, TGG_ALIGN_LEFT,
                          "Display & Audio");
            const char* badge = "Port";
            const float bw = tgg_draw_text_width(13.0f, badge) + 14.0f;
            tgg_ui_chip(list_x + list_w - 4.0f - bw, y + 11.0f, bw, 19.0f,
                        TGG_RGBA(120, 210, 165, 34), TGG_RGBA(132, 222, 176, 160));
            tgg_draw_text(list_x + list_w - 4.0f - bw * 0.5f, y + 14.0f, 13.0f,
                          TGG_RGBA(175, 240, 205, 255), TGG_ALIGN_CENTER, badge);
            continue;
        }
        if (r->kind == ROW_MOD) {
            const int cls = tgg_mods_class(r->mod);
            const char* ver = tgg_mods_version(r->mod);
            const float badge_space = 86.0f;
            tgg_draw_text_fit(text, sizeof text, 18.5f, list_w - badge_space - 64.0f,
                              tgg_mods_name(r->mod));
            const float nw =
                tgg_draw_text(list_x + 4.0f, y + 11.0f, 18.5f, TGG_UI_TEXT_MUTED, TGG_ALIGN_LEFT,
                              text);
            if (ver != NULL && ver[0] != '\0') {
                char vtxt[32];
                snprintf(vtxt, sizeof vtxt, "v%s", ver);
                tgg_draw_text(list_x + 4.0f + nw + 8.0f, y + 15.0f, 13.0f,
                              TGG_RGBA(136, 148, 184, 195), TGG_ALIGN_LEFT, vtxt);
            }
            draw_class_badge(list_x + list_w - 4.0f, y + 11.0f, cls);
            continue;
        }
        tgg_ui_row(list_x, y + 2.0f, list_w, ROW_H - 4.0f, on);
        const tgg_color fg = on ? TGG_UI_TEXT_INK : TGG_UI_TEXT_PRIMARY;
        if (r->kind == ROW_PORT_FULLSCREEN) {
            const int fs = VIGetWindowFullscreen() ? 1 : 0;
            const char* val = fs ? "On" : "Off";
            char shown[32];
            snprintf(shown, sizeof shown, on ? "< %s >" : "%s", val);
            const float val_w = tgg_draw_text_width(19.5f, shown);
            const float lw = tgg_draw_text(list_x + 16.0f, y + 8.0f, 19.5f, fg, TGG_ALIGN_LEFT,
                                           "Fullscreen");
            tgg_draw_text(list_x + 16.0f + lw + 10.0f, y + 11.5f, 13.5f,
                          on ? TGG_RGBA(24, 34, 60, 175) : TGG_UI_TEXT_MUTED, TGG_ALIGN_LEFT,
                          "F11 / Alt+Enter");
            if (fs) {
                tgg_draw_circle(list_x + list_w - 16.0f - val_w - 12.0f, y + ROW_H * 0.5f, 3.0f,
                                on ? TGG_UI_TEXT_INK : TGG_UI_TEXT_GOLD);
            }
            tgg_draw_text(list_x + list_w - 16.0f, y + 8.0f, 19.5f,
                          on ? TGG_UI_TEXT_INK : TGG_UI_TEXT_GOLD, TGG_ALIGN_RIGHT, shown);
        } else if (r->kind == ROW_PORT_VOLUME) {
            const int vol = host_prefs_volume();
            char shown[24];
            if (vol == 0) {
                snprintf(shown, sizeof shown, "Muted");
            } else {
                snprintf(shown, sizeof shown, "%d%%", vol);
            }
            tgg_draw_text(list_x + 16.0f, y + 8.0f, 19.5f, fg, TGG_ALIGN_LEFT, "Master volume");
            const float val_right = list_x + list_w - 16.0f;
            tgg_draw_text(val_right, y + 8.0f, 19.5f, on ? TGG_UI_TEXT_INK : TGG_UI_TEXT_GOLD,
                          TGG_ALIGN_RIGHT, shown);
            const float bar_w = 132.0f;
            const float bar_h = 6.0f;
            const float bar_x = val_right - 74.0f - bar_w;
            const float bar_y = y + (ROW_H - bar_h) * 0.5f;
            const tgg_color track_col =
                on ? TGG_RGBA(18, 28, 52, 95) : TGG_RGBA(145, 165, 210, 55);
            const tgg_color fill_col = on ? TGG_UI_TEXT_INK : TGG_UI_TEXT_GOLD;
            tgg_ui_rounded_rect(bar_x, bar_y, bar_w, bar_h, 3.0f, track_col, TGG_RGBA(0, 0, 0, 0),
                                0.0f);
            const float frac = (float) vol / 100.0f;
            const float fill_w = bar_w * frac;
            if (fill_w >= 4.0f) {
                tgg_ui_rounded_rect(bar_x, bar_y, fill_w, bar_h, 3.0f, fill_col,
                                    TGG_RGBA(0, 0, 0, 0), 0.0f);
            }
            const float knob_x = bar_x + fill_w;
            tgg_draw_circle(knob_x, bar_y + bar_h * 0.5f, on ? 6.0f : 5.0f, fill_col);
            if (vol != 100) {
                tgg_draw_circle(bar_x - 14.0f, y + ROW_H * 0.5f, 3.0f,
                                on ? TGG_UI_TEXT_INK : TGG_UI_TEXT_GOLD);
            }
        } else if (r->kind == ROW_SCREEN) {
            const tgg_screen* scr = host_screens_get(r->index, NULL);
            if (scr == NULL || scr->title == NULL) {
                continue;
            }
            tgg_draw_text_fit(text, sizeof text, 20.5f, list_w - 56.0f, scr->title);
            tgg_draw_text(list_x + 16.0f, y + 8.0f, 20.5f, fg, TGG_ALIGN_LEFT, text);
            tgg_draw_text(list_x + list_w - 16.0f, y + 8.0f, 20.5f, fg, TGG_ALIGN_RIGHT, ">");
        } else {
            int mod;
            const char* key;
            const tgg_setting* d = tgg_mods_setting(r->index, &mod, &key);
            if (d == NULL) {
                continue;
            }
            char value[512], shown[540], fit[160];
            setting_value(d, value, sizeof value);
            if (on && d->kind != TGG_SETTING_KIND_TEXT) {
                snprintf(shown, sizeof shown, "< %s >", value);
            } else {
                snprintf(shown, sizeof shown, "%s", value);
            }
            tgg_draw_text_fit(fit, sizeof fit, 19.5f, 232.0f, shown);
            const float val_w = tgg_draw_text_width(19.5f, fit);
            const int mod_diff = setting_is_modified(r->index);
            const float dot_space = mod_diff ? 18.0f : 0.0f;
            const float label_max = list_w - 48.0f - val_w - dot_space;
            tgg_draw_text_fit(text, sizeof text, 19.5f, label_max > 180.0f ? label_max : 180.0f,
                              d->label != NULL ? d->label : key);
            tgg_draw_text(list_x + 16.0f, y + 8.0f, 19.5f, fg, TGG_ALIGN_LEFT, text);
            if (mod_diff) {
                tgg_draw_circle(list_x + list_w - 16.0f - val_w - 12.0f, y + ROW_H * 0.5f, 3.0f,
                                on ? TGG_UI_TEXT_INK : TGG_UI_TEXT_GOLD);
            }
            tgg_draw_text(list_x + list_w - 16.0f, y + 8.0f, 19.5f,
                          on ? TGG_UI_TEXT_INK : TGG_UI_TEXT_GOLD, TGG_ALIGN_RIGHT, fit);
        }
    }
    tgg_ui_scrollbar(list_x + list_w + 8.0f, LIST_Y + 2.0f, ROW_H * LIST_ROWS - 4.0f, page.top,
                     LIST_ROWS, page.n);

    if (page.confirm_reset) {
        draw_reset_modal();
        const tgg_ui_hint hints[] = {
            { TGG_UI_BTN_LR, "Choose" },
            { TGG_UI_BTN_A, "Confirm" },
            { TGG_UI_BTN_B, "Cancel" },
        };
        tgg_ui_footer_hints(hints, 3);
    } else if (page.message_frames > 0) {
        char fit[160];
        tgg_ui_footer_band();
        tgg_draw_text_fit(fit, sizeof fit, 18.5f, 600.0f, page.message);
        tgg_draw_text(320.0f, 450.0f, 18.5f, TGG_UI_TEXT_GOLD, TGG_ALIGN_CENTER, fit);
    } else if (page.n > 0 && page.rows[page.sel].kind == ROW_SCREEN) {
        const tgg_ui_hint hints[] = {
            { TGG_UI_BTN_A, "Open" },
            { TGG_UI_BTN_L, "" },
            { TGG_UI_BTN_R, "Page" },
            { TGG_UI_BTN_Z, "Filter" },
            { TGG_UI_BTN_B, "Back" },
        };
        tgg_ui_footer_band();
        tgg_ui_hint_bar(hints, 5, 320.0f, TGG_UI_FOOTER_Y + TGG_UI_FOOTER_H * 0.5f, 16.0f);
    } else if (page.n > 0 && page.rows[page.sel].kind == ROW_PORT_VOLUME) {
        const tgg_ui_hint hints[] = {
            { TGG_UI_BTN_LR, "Volume" },
            { TGG_UI_BTN_A, "Mute" },
            { TGG_UI_BTN_X, "Reset" },
            { TGG_UI_BTN_B, "Back" },
        };
        tgg_ui_footer_band();
        tgg_ui_hint_bar(hints, 4, 320.0f, TGG_UI_FOOTER_Y + TGG_UI_FOOTER_H * 0.5f, 16.0f);
    } else if (page.n > 0 && page.rows[page.sel].kind == ROW_PORT_FULLSCREEN) {
        const tgg_ui_hint hints[] = {
            { TGG_UI_BTN_A, "Toggle" },
            { TGG_UI_BTN_X, "Reset" },
            { TGG_UI_BTN_B, "Back" },
        };
        tgg_ui_footer_band();
        tgg_ui_hint_bar(hints, 3, 320.0f, TGG_UI_FOOTER_Y + TGG_UI_FOOTER_H * 0.5f, 16.0f);
    } else if (page.n > 0 && page.rows[page.sel].kind == ROW_SETTING) {
        const tgg_ui_hint hints[] = {
            { TGG_UI_BTN_LR, "Change" },
            { TGG_UI_BTN_L, "" },
            { TGG_UI_BTN_R, "Page" },
            { TGG_UI_BTN_X, "Reset" },
            { TGG_UI_BTN_Y, "Reset mod" },
            { TGG_UI_BTN_B, "Back" },
        };
        tgg_ui_footer_band();
        tgg_ui_hint_bar(hints, 6, 320.0f, TGG_UI_FOOTER_Y + TGG_UI_FOOTER_H * 0.5f, 15.0f);
    } else {
        const tgg_ui_hint hints[] = {
            { TGG_UI_BTN_B, "Back" },
        };
        tgg_ui_footer_hints(hints, 1);
    }
}

static const tgg_screen mods_page = {
    .enter = page_enter,
    .frame = page_frame,
    .draw = page_draw,
};

const tgg_screen* host_mods_screen(void)
{
    return &mods_page;
}
