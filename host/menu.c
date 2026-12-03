/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * The game's menus as mods change them (tgg/menu.h): the main menu, 1-P, VS
 * Mode, Trophies, Options and Data (mnmain.c).
 *
 * The game numbers each menu's entries (its "selections") and lays out the
 * ones that show in that order. Here each menu gets a list of rows: the
 * game's selections, then the mods' changes (hidden, moved) and their added
 * entries, which take selection numbers from HOST_MENU_MOD on. mnmain.c asks
 * through the functions below which entries show and in what order, what A
 * does, and the label, picture and description of a mod's entry. A menu no
 * mod touches answers exactly as the game does.
 *
 * A mod entry's label is drawn here in the game's font (the SIS glyphs
 * host/draw.c uses) into a texture shaped like the game's labels, 176 by 30
 * IA4, which takes the place of the label the cursor model's animation
 * picked.
 */
#include <melee/gm/gm_1A3F.h>
#include <melee/lb/lbaudio_ax.h>
#include <melee/mn/forward.h>
#include <melee/mn/inlines.h>
#include <melee/mn/mnmain.h>
#include <melee/mn/types.h>
#include <sysdolphin/baselib/dobj.h>
#include <sysdolphin/baselib/jobj.h>
#include <sysdolphin/baselib/mobj.h>
#include <sysdolphin/baselib/sislib.h>
#include <sysdolphin/baselib/sislib_font.h>
#include <sysdolphin/baselib/tobj.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "host.h"
#include "tgg_mods.h"
/* The port's own code: the API's declarations, without a mod's records */
#define TGG_RUNTIME 1
#include "tgg/menu.h"
#include "tgg/screen.h"

extern TextGlyphTexture HSD_SisLib_FontAtlas[287];
extern MenuKindData mn_803EB6B0[];
/* mnmain.c: shows menu `kind` with `hovered` selected, entering it or going back */
void mn_tgg_goto_menu(u8 kind, u16 hovered, int entering);

#define tgg_log_from(mod, fmt, ...) \
    printf("%s: " fmt "\n", (mod) >= 0 ? tgg_mods_id(mod) : "tgg", __VA_ARGS__)

#define MENUS 6 /* main, 1p, vs, trophies, options, data: MenuKind 0 to 5 */
#define ROWS 10 /* the most entries a menu lays out (mnmain.c's slots) */
/* Mods' own submenus, after the game's menus; each runs as VS Mode, with
 * only its own entries */
#define SUBS 8
#define SUB_KIND MENU_KIND_VS

static const char* const menu_names[MENUS] = { "main", "1p", "vs", "trophies", "options",
                                               "data" };

/* The game's entries, by selection; NULL for the ones it never shows */
static const char* const entry_names[MENUS][6] = {
    { "1p", "vs", "trophies", "options", "data" },
    { "regular", "event", NULL, "stadium", "training" },
    { "melee", "tournament", "special", "rules", "name" },
    { "gallery", "lottery", NULL, "collection" },
    { "rumble", "sound", "screen", NULL, "language", "erase" },
    { "snapshots", "archives", "sound-test", "records", "special" },
};

typedef struct Entry {
    int mod;
    const tgg_menu_entry* e; /* the mod's entry or change, NULL: the game's as it is */
    int sel;                 /* the game's selection, or HOST_MENU_MOD + n */
    char id[64];             /* "main/vs" */
    uint8_t* label;          /* a label of the mod's: 176x32 IA4 */
    HSD_ImageDesc label_desc;
} Entry;

typedef struct Rows {
    int on; /* a mod changed it */
    Entry rows[ROWS];
    int n;
} Rows;

static Rows g_menus[MENUS + SUBS];
static char g_sub_names[SUBS][32];
static int g_n_subs;
/* The submenu shown (an index into g_menus), or -1; the entry it opened from */
static int g_active = -1;
/* The description is made again on the next settled frame */
static int g_redo_line;
static struct {
    int kind, sel;
    const char* title;
    void (*leave)(void);
} g_parent;
/* tgg_menu_back was called: done on the menu's next input */
static int g_back;
/* An entry's action, to run on the next displayed frame */
static void (*g_action)(void);
static int g_ready;
/* The entry a mod's screen was opened from, to come back to */
static struct {
    int set, kind, sel;
} g_return;

static int menu_find(const char* id, const char** name)
{
    if (id == NULL) {
        return -1;
    }
    const char* slash = strchr(id, '/');
    if (slash == NULL) {
        return -1;
    }
    const size_t len = (size_t) (slash - id);
    for (int m = 0; m < MENUS; m++) {
        if (strlen(menu_names[m]) == len && strncmp(id, menu_names[m], len) == 0) {
            *name = slash + 1;
            return m;
        }
    }
    /* A mod's submenu */
    for (int s = 0; s < g_n_subs; s++) {
        if (strlen(g_sub_names[s]) == len && strncmp(id, g_sub_names[s], len) == 0) {
            *name = slash + 1;
            return MENUS + s;
        }
    }
    return -1;
}

static int menu_get_or_create(const char* id, const char** name)
{
    const int found = menu_find(id, name);
    if (found >= 0 || id == NULL) {
        return found;
    }
    const char* slash = strchr(id, '/');
    if (slash == NULL) {
        return -1;
    }
    const size_t len = (size_t) (slash - id);
    if (len == 0 || g_n_subs == SUBS || len >= sizeof g_sub_names[0]) {
        return -1;
    }
    memcpy(g_sub_names[g_n_subs], id, len);
    g_sub_names[g_n_subs][len] = '\0';
    *name = slash + 1;
    return MENUS + g_n_subs++;
}

static int row_of(const Rows* menu, const char* id)
{
    for (int r = 0; r < menu->n; r++) {
        if (strcmp(menu->rows[r].id, id) == 0) {
            return r;
        }
    }
    return -1;
}

/* Moves row `r` to just after the row with id `after` (or keeps it) */
static void place(Rows* menu, int r, const char* after)
{
    if (after == NULL) {
        return;
    }
    const int a = row_of(menu, after);
    if (a < 0 || a == r) {
        return;
    }
    const Entry e = menu->rows[r];
    memmove(&menu->rows[r], &menu->rows[r + 1], (size_t) (menu->n - r - 1) * sizeof e);
    menu->n--;
    const int at = row_of(menu, after) + 1;
    memmove(&menu->rows[at + 1], &menu->rows[at], (size_t) (menu->n - at) * sizeof e);
    menu->rows[at] = e;
    menu->n++;
}

static void collect(int mod, const char* symbol, const void* ptr, void* user)
{
    (void) user;
    const int add = strncmp(symbol, "menu-add:", 9) == 0;
    const int change = strncmp(symbol, "menu-change:", 12) == 0;
    if (!add && !change) {
        return;
    }
    const char* id = symbol + (add ? 9 : 12);
    const char* name;
    const int m = add ? menu_get_or_create(id, &name) : menu_find(id, &name);
    if (m < 0) {
        tgg_log_from(mod, "menus: %s isn't a menu entry. Entries look like \"main/vs\".", id);
        return;
    }
    Rows* menu = &g_menus[m];
    const tgg_menu_entry* e = ptr;
    int r = row_of(menu, id);
    if (change) {
        if (r < 0) {
            tgg_log_from(mod, "menus: there's no entry %s to change", id);
            return;
        }
        menu->rows[r].mod = mod;
        menu->rows[r].e = e;
    } else {
        if (r >= 0) {
            tgg_log_from(mod, "menus: %s is there already", id);
            return;
        }
        if (menu->n == ROWS) {
            tgg_log_from(mod, "menus: no room for %s. A menu has ten entries at most.", id);
            return;
        }
        r = menu->n++;
        Entry* row = &menu->rows[r];
        memset(row, 0, sizeof *row);
        row->mod = mod;
        row->e = e;
        static int next_sel[MENUS + SUBS];
        row->sel = HOST_MENU_MOD + next_sel[m]++;
        snprintf(row->id, sizeof row->id, "%s", id);
        if (e->after == NULL) {
            /* A mod's records come last-declared first: its entries with no
             * place of their own go before the ones already in, so they show in
             * the order it declares them */
            int at = r;
            while (at > 0 && menu->rows[at - 1].mod == mod && menu->rows[at - 1].e != NULL &&
                   menu->rows[at - 1].sel >= HOST_MENU_MOD && menu->rows[at - 1].e->after == NULL)
            {
                at--;
            }
            const Entry moved = *row;
            memmove(&menu->rows[at + 1], &menu->rows[at], (size_t) (r - at) * sizeof moved);
            menu->rows[at] = moved;
            r = at;
        }
    }
    menu->on = 1;
    place(menu, r, e->after);
}

static void menus_init(void)
{
    if (g_ready) {
        return;
    }
    g_ready = 1;
    for (int m = 0; m < MENUS; m++) {
        Rows* menu = &g_menus[m];
        const int count = mn_803EB6B0[m].selection_count & 0xFF;
        for (int s = 0; s < count && menu->n < ROWS; s++) {
            Entry* row = &menu->rows[menu->n++];
            memset(row, 0, sizeof *row);
            row->mod = -1;
            row->sel = s;
            snprintf(row->id, sizeof row->id, "%s/%s", menu_names[m],
                     entry_names[m][s] != NULL ? entry_names[m][s] : "-");
        }
    }
    tgg_mods_each_record(TGG_KIND_CONTENT, collect, NULL);
    /* Native Options > Mods entry whenever at least one mod is loaded;
     * 0-mod launches stay vanilla 1.02, and Y still opens Mods from the main menu. */
    const int* mod_order = NULL;
    if (tgg_mods_order(&mod_order) > 0 && row_of(&g_menus[MENU_KIND_SETTINGS], "options/mods") < 0) {
        static tgg_menu_entry mods_entry;
        mods_entry = (tgg_menu_entry) {
            .label = "Mods",
            .description = "Mod settings and screens.",
            .after = "options/erase",
            .screen = host_mods_screen(),
        };
        collect(-1, "menu-add:options/mods", &mods_entry, NULL);
    }
}

static Rows* menu_get(int kind)
{
    menus_init();
    if (kind == SUB_KIND && g_active >= 0) {
        return &g_menus[g_active]; /* a mod's submenu, as VS Mode */
    }
    if (kind == MENU_KIND_MAIN && host_online_menu()) {
        return &g_menus[kind]; /* the host's main menu online */
    }
    return kind >= 0 && kind < MENUS && g_menus[kind].on ? &g_menus[kind] : NULL;
}

static Entry* entry_get(int kind, int sel)
{
    Rows* menu = menu_get(kind);
    for (int r = 0; menu != NULL && r < menu->n; r++) {
        if (menu->rows[r].sel == sel) {
            return &menu->rows[r];
        }
    }
    return NULL;
}

/* ---- What mnmain.c asks ----------------------------------------------------- */

int host_menu_rows(int kind)
{
    const Rows* menu = menu_get(kind);
    return menu != NULL ? menu->n : mn_803EB6B0[kind].selection_count & 0xFF;
}

int host_menu_sel(int kind, int row)
{
    const Rows* menu = menu_get(kind);
    return menu != NULL && row >= 0 && row < menu->n ? menu->rows[row].sel : row;
}

/* An entry is hidden as its mod says, and while its mod is off (an offline
 * mod, during a netplay session) */
static int entry_hidden(const Entry* e)
{
    return e != NULL && e->e != NULL &&
           (e->e->hidden || (e->mod >= 0 && tgg_mods_is_off(e->mod)));
}

int host_menu_hidden(int kind, int sel)
{
    const Entry* e = entry_get(kind, sel);
    if (kind == MENU_KIND_MAIN && host_online_menu()) {
        /* Online, the host plays VS Mode or a mod's shared entry */
        const int shared = e != NULL && e->e != NULL && (e->e->shared || e->e->online) &&
                           !entry_hidden(e);
        return sel == SEL_MAIN_VS ? 0 : !shared;
    }
    return entry_hidden(e);
}

int host_menu_on(int kind)
{
    return menu_get(kind) != NULL;
}

int host_menu_position(int kind, int sel)
{
    const Rows* menu = menu_get(kind);
    int at = 0;
    for (int r = 0; menu != NULL && r < menu->n && menu->rows[r].sel != sel; r++) {
        at += mn_80229938(kind, menu->rows[r].sel) != 0;
    }
    return at;
}

void host_menu_layout_rows(HSD_JObj** slots, int count)
{
    if (count <= 6 || slots == NULL || slots[0] == NULL || slots[5] == NULL) {
        return;
    }
    /* MenMainConTop's joint animation only authors keyframes for 1..6 visible rows.
     * Beyond 6 rows, slot 6+ collides with slot 5; distribute all rows cleanly along
     * the 6-row arc and tighten Y scale slightly so every bar stays distinct inside
     * the frame above the description box. */
    HSD_JObjReqAnim(slots[0], 6.0f);
    HSD_JObjAnim(slots[0]);
    HSD_JObjReqAnim(slots[5], 6.0f);
    HSD_JObjAnim(slots[5]);
    Vec3 p0, p5;
    HSD_JObjGetTranslation(slots[0], &p0);
    HSD_JObjGetTranslation(slots[5], &p5);
    const float top_y = p0.y + 0.65f;
    const float bot_y = p5.y - 0.15f;
    const float scale_y = 6.0f / (float) count;
    for (int k = 0; k < count; k++) {
        if (slots[k] == NULL) {
            continue;
        }
        const float t = (float) k / (float) (count - 1);
        Vec3 p = {
            p0.x + (p5.x - p0.x) * t,
            top_y + (bot_y - top_y) * t,
            p0.z + (p5.z - p0.z) * t,
        };
        HSD_JObjSetTranslate(slots[k], &p);
        Vec3 s;
        HSD_JObjGetScale(slots[k], &s);
        s.y *= scale_y;
        HSD_JObjSetScale(slots[k], &s);
    }
}

/* The picture beside the menu: a mod's entry with none of its own shows none.
 * It shrinks to nothing rather than hiding, so the game's own hidden parts
 * of it stay as they are, and gets its size back after. */
void host_menu_picture_shown(HSD_JObj* picture, int kind, int sel)
{
    static HSD_JObj* shrunk;
    static Vec3 scale;
    const Entry* e = sel >= HOST_MENU_MOD ? entry_get(kind, sel) : NULL;
    const int none = e != NULL && e->e->picture == NULL;
    if (none) {
        if (shrunk != picture) {
            HSD_JObjGetScale(picture, &scale);
            shrunk = picture;
        }
        const Vec3 zero = { 0, 0, 0 };
        HSD_JObjSetScale(picture, &zero);
    } else if (shrunk == picture) {
        HSD_JObjSetScale(picture, &scale);
        shrunk = NULL;
    }
}

int host_menu_picture_sel(int kind, int sel)
{
    if (sel < HOST_MENU_MOD) {
        return sel;
    }
    const Entry* e = entry_get(kind, sel);
    const char* name;
    if (e != NULL && e->e != NULL && e->e->picture != NULL &&
        menu_find(e->e->picture, &name) == kind)
    {
        for (int s = 0; s < 6; s++) {
            if (entry_names[kind][s] != NULL && strcmp(entry_names[kind][s], name) == 0) {
                return s;
            }
        }
    }
    return 0;
}

/* The next entry that shows, up (-1) or down (1), round the ends */
static int step(Rows* menu, int kind, int sel, int dir)
{
    int r = 0;
    while (r < menu->n && menu->rows[r].sel != sel) {
        r++;
    }
    for (int i = 0; i < menu->n; i++) {
        r = (r + dir + menu->n) % menu->n;
        if (mn_80229938(kind, menu->rows[r].sel)) {
            return menu->rows[r].sel;
        }
    }
    return sel;
}

/* Opens the submenu entry `e` names, sliding in as the game's submenus do */
static int open_submenu(const Entry* e)
{
    char id[48];
    snprintf(id, sizeof id, "%s/x", e->e->submenu);
    const char* name;
    const int m = menu_find(id, &name);
    if (m < MENUS || g_menus[m].n == 0) {
        tgg_log_from(e->mod, "menus: %s opens %s, which has no entries", e->id, e->e->submenu);
        return 1;
    }
    int first = -1;
    for (int r = 0; r < g_menus[m].n && first < 0; r++) {
        if (!entry_hidden(&g_menus[m].rows[r])) {
            first = g_menus[m].rows[r].sel;
        }
    }
    if (first < 0) {
        return 1;
    }
    lbAudioAx_80024030(1);
    g_parent.kind = (int) mn_804A04F0.cur_menu;
    g_parent.sel = (int) mn_804A04F0.hovered_selection;
    g_parent.title = e->e->label;
    g_parent.leave = e->e->leave;
    g_redo_line = 1;
    g_active = m;
    mn_tgg_goto_menu(SUB_KIND, (u16) first, 1);
    return 1;
}

/* Does what a mod says the entry does */
static int activate(const Entry* e)
{
    if (e == NULL || e->e == NULL ||
        (e->e->screen == NULL && e->e->action == NULL && e->e->submenu == NULL))
    {
        return 0;
    }
    if (e->e->submenu != NULL) {
        return open_submenu(e);
    }
    lbAudioAx_80024030(1);
    mn_804D6BC8.cooldown = 5;
    if (e->e->screen != NULL) {
        g_return.set = 1;
        g_return.kind = (int) mn_804A04F0.cur_menu;
        g_return.sel = (int) mn_804A04F0.hovered_selection;
        if (tgg_screen_open(e->e->screen) != 0) {
            tgg_log_from(e->mod, "menus: can't open %s's screen", e->id);
        }
    } else {
        /* Menus run in simulation code; the action is presentation code, on the
         * next displayed frame */
        g_action = e->e->action;
    }
    return 1;
}

static void keyboard_frame(void);
static int keyboard_open(void);

void host_menu_frame(void)
{
    keyboard_frame();
    void (*action)(void) = g_action;
    g_action = NULL;
    if (action != NULL) {
        action();
    }
}

int host_menu_input(int kind, uint32_t buttons)
{
    Rows* menu = menu_get(kind);
    if (menu == NULL) {
        return 0;
    }
    if (kind == SUB_KIND && g_active >= 0 && keyboard_open()) {
        return 1;
    }
    if (g_back && kind == SUB_KIND && g_active >= 0) {
        g_back = 0;
        lbAudioAx_80024030(0);
        g_active = -1;
        mn_tgg_goto_menu((u8) g_parent.kind, (u16) g_parent.sel, 0);
        return 1;
    }
    g_back = 0;
    MenuFlow* mf = &mn_804A04F0;
    if (buttons & MenuInput_Confirm) {
        if (kind == MENU_KIND_MAIN && host_online_menu() && mf->hovered_selection == SEL_MAIN_VS) {
            /* Every game to VS mode's character select */
            lbAudioAx_80024030(1);
            mn_804D6BC8.cooldown = 5;
            host_online_go_vs();
            mn_80229860(GM_VS);
            return 1;
        }
        return activate(entry_get(kind, mf->hovered_selection));
    }
    if (buttons & MenuInput_Back) {
        if (kind == SUB_KIND && g_active >= 0) {
            /* Back to the entry the submenu opened from */
            lbAudioAx_80024030(0);
            if (g_parent.leave != NULL) {
                g_parent.leave();
            }
            g_active = -1;
            mn_tgg_goto_menu((u8) g_parent.kind, (u16) g_parent.sel, 0);
            return 1;
        }
        return 0;
    }
    if (buttons & (MenuInput_Up | MenuInput_Down)) {
        lbAudioAx_80024030(2);
        mf->hovered_selection =
            (u16) step(menu, kind, mf->hovered_selection, (buttons & MenuInput_Up) ? -1 : 1);
        return 1;
    }
    return 0;
}

/* ---- Labels and descriptions --------------------------------------------- */

#define LABEL_W 176
#define LABEL_H 30
#define LABEL_ROWS 32 /* IA4 tiles are 8x4 */
#define TITLE_W 168
#define TITLE_H 28
#define TITLE_ROWS 32 /* I4 tiles are 8x8 */
#define TEXT_TEX_MAX_W 176
#define TEXT_TEX_MAX_ROWS 32

typedef struct TextTexStyle {
    int width;
    int height;
    int rows;
    float base_scale;
    float h_margin;
    int centered;
    float left_pad;
    float italic_slope;
    int bold_passes;
    int additive;
    int ia4; /* 1: GX_TF_IA4 (8x4 tiles), 0: GX_TF_I4 (8x8 tiles) */
} TextTexStyle;

/* A glyph texel, 0 to 15: the SIS atlas is 32x32 I4 in 8x8 tiles */
static int glyph_texel(int g, int x, int y)
{
    if (x < 0 || y < 0 || x >= 32 || y >= 32) {
        return 0;
    }
    const u8* t = HSD_SisLib_FontAtlas[g].data + ((y / 8) * 4 + x / 8) * 32;
    const u8 b = t[(y % 8) * 4 + (x % 8) / 2];
    return (x & 1) ? b & 0xF : b >> 4;
}

/* Rasterize `text` in the game's SIS font into a tiled GX IA4 or I4 texture. */
static uint8_t* render_text_tex(const char* text, const TextTexStyle* st)
{
    float width = 0;
    for (const char* p = text; *p != '\0'; p++) {
        float left, advance;
        host_glyph((u8) *p, &left, &advance);
        width += advance;
    }
    float scale = st->base_scale;
    if (width * scale > (float) st->width - st->h_margin) {
        scale = ((float) st->width - st->h_margin) / (width > 0 ? width : 1);
    }
    static float cover[TEXT_TEX_MAX_ROWS][TEXT_TEX_MAX_W];
    memset(cover, 0, sizeof cover);
    float pen = st->centered ? ((float) st->width - width * scale) / 2 : st->left_pad;
    const float top = ((float) st->height - 32 * scale) / 2;
    for (const char* p = text; *p != '\0'; p++) {
        float left, advance;
        const int g = host_glyph((u8) *p, &left, &advance);
        if (g >= 0) {
            const float gx = pen - left * scale;
            for (int y = 0; y < st->height; y++) {
                const float slant = (st->height - y) * st->italic_slope;
                for (int x = 0; x < st->width; x++) {
                    for (int bold = 0; bold < st->bold_passes; bold++) {
                        /* Bilinear, from the glyph's 32x32 */
                        const float u = (x + 0.5f - gx - slant - bold) / scale - 0.5f;
                        const float v = (y + 0.5f - top) / scale - 0.5f;
                        if (u < -1 || v < -1 || u > 32 || v > 32) {
                            continue;
                        }
                        const int u0 = (int) (u < 0 ? u - 1 : u), v0 = (int) (v < 0 ? v - 1 : v);
                        const float fu = u - u0, fv = v - v0;
                        const float a = glyph_texel(g, u0, v0) * (1 - fu) * (1 - fv) +
                                        glyph_texel(g, u0 + 1, v0) * fu * (1 - fv) +
                                        glyph_texel(g, u0, v0 + 1) * (1 - fu) * fv +
                                        glyph_texel(g, u0 + 1, v0 + 1) * fu * fv;
                        const float alpha = a / 15.0f;
                        if (st->additive) {
                            cover[y][x] += alpha;
                        } else if (alpha > cover[y][x]) {
                            cover[y][x] = alpha;
                        }
                    }
                }
            }
        }
        pen += advance * scale;
    }
    const size_t bytes = st->ia4 ? (size_t) st->width * (size_t) st->rows
                                 : (size_t) st->width * (size_t) st->rows / 2;
    uint8_t* out = calloc(bytes, 1);
    if (out == NULL) {
        abort();
    }
    for (int y = 0; y < st->rows; y++) {
        for (int x = 0; x < st->width; x++) {
            const float c = cover[y][x] > 1 ? 1 : cover[y][x];
            const int v = (int) (c * 15 + 0.5f);
            if (st->ia4) {
                /* IA4: a byte per texel, alpha in the high nibble, in 8x4 tiles */
                const int tile = (y / 4) * (st->width / 8) + x / 8;
                out[tile * 32 + (y % 4) * 8 + x % 8] = (uint8_t) (v << 4 | 0xF);
            } else {
                /* I4: 4 bits per texel, in 8x8 tiles */
                uint8_t* b = &out[((y / 8) * (st->width / 8) + x / 8) * 32 + (y % 8) * 4 +
                                  (x % 8) / 2];
                *b |= (x & 1) ? (uint8_t) v : (uint8_t) (v << 4);
            }
        }
    }
    return out;
}

/* `text` in the game's font, white, centered in a label's texture */
static uint8_t* render_label(const char* text)
{
    /* Glyphs are 32 units; the game's labels are about 26 pixels tall */
    static const TextTexStyle style = {
        .width = LABEL_W,
        .height = LABEL_H,
        .rows = LABEL_ROWS,
        .base_scale = 0.8f,
        .h_margin = 8.0f,
        .centered = 1,
        .left_pad = 0.0f,
        .italic_slope = 0.0f,
        .bold_passes = 1,
        .additive = 1,
        .ia4 = 1,
    };
    return render_text_tex(text, &style);
}

/* The label tobj of a cursor model: the one shaped like the game's labels */
static HSD_TObj* find_label(HSD_JObj* j)
{
    for (; j != NULL; j = j->next) {
        if (!(j->flags & (JOBJ_INSTANCE | JOBJ_PTCL | JOBJ_SPLINE))) {
            for (HSD_DObj* d = HSD_JObjGetDObj(j); d != NULL; d = d->next) {
                for (HSD_TObj* t = d->mobj != NULL ? d->mobj->tobj : NULL; t != NULL;
                     t = t->next)
                {
                    if (t->imagedesc != NULL && t->imagedesc->width == LABEL_W &&
                        t->imagedesc->height == LABEL_H && t->imagetbl != NULL)
                    {
                        return t;
                    }
                }
            }
        }
        if (!(j->flags & JOBJ_INSTANCE)) {
            HSD_TObj* t = find_label(j->child);
            if (t != NULL) {
                return t;
            }
        }
    }
    return NULL;
}

void host_menu_label(HSD_JObj* cursor, int kind, int sel)
{
    Entry* e = entry_get(kind, sel);
    if (e == NULL || e->e == NULL || e->e->label == NULL) {
        return;
    }
    HSD_TObj* t = find_label(cursor);
    if (t == NULL) {
        return;
    }
    if (e->label == NULL) {
        e->label = render_label(e->e->label);
        e->label_desc = *t->imagedesc;
        e->label_desc.image_ptr = (void*) e->label;
    }
    t->imagedesc = &e->label_desc;
}

/* An entry's description: its describe function's, else its own */
static const char* entry_line(const Entry* e)
{
    if (e->e->describe != NULL) {
        const char* line = e->e->describe();
        if (line != NULL) {
            return line;
        }
    }
    return e->e->description;
}

int host_menu_describe_changed(int kind, int sel)
{
    static char last[256];
    static int last_kind = -1, last_sel = -1;
    const Entry* e = entry_get(kind, sel);
    if (g_redo_line) {
        /* A submenu just opened: its first entry's line, once it has settled */
        g_redo_line = 0;
        last_kind = -1;
        return 1;
    }
    if (e == NULL || e->e == NULL || e->e->describe == NULL) {
        last_kind = -1;
        return 0;
    }
    const char* line = entry_line(e);
    if (line == NULL) {
        line = "";
    }
    const int changed = kind != last_kind || sel != last_sel || strncmp(line, last, sizeof last - 1) != 0;
    snprintf(last, sizeof last, "%s", line);
    last_kind = kind;
    last_sel = sel;
    return changed;
}

int host_menu_description(int kind, int sel, HSD_Text* text)
{
    const Entry* e = entry_get(kind, sel);
    const char* line = e != NULL && e->e != NULL ? entry_line(e) : NULL;
    if (line == NULL) {
        return 0;
    }
    /* As the game's descriptions are written: kerned, centered, gray, at 0.7,
     * then fitted */
    static const u8 head[] = { 0x16, 0x10, 0x0C, 0xAA, 0xAA, 0xAA, 0x0E, 0x00, 0xB3,
                               0x00, 0xB3, 0x06, 0x00, 0x00, 0x00, 0x00, 0x18 };
    static const u8 tail[] = { 0x0F, 0x0D, 0x00 };
    u8 ascii[256], glyphs[512];
    snprintf((char*) ascii, sizeof ascii, "%s", line);
    /* Each character as its glyph code, 0x2000 plus its atlas index (the
     * game's encoder puts digits and spaces in a fixed-width run, which a
     * description's codes don't expect) */
    s32 n = 0;
    for (const u8* p = ascii; *p != '\0' && n + 2 < (s32) sizeof glyphs; p++) {
        float left, advance;
        const int g = host_glyph(*p, &left, &advance);
        if (g >= 0) {
            glyphs[n++] = (u8) (0x20 + (g >> 8));
            glyphs[n++] = (u8) (g & 0xFF);
        }
    }
    if (text == NULL) {
        return 0;
    }
    SisBuffer* alloc = text->alloc_data;
    if (alloc == NULL) {
        alloc = HSD_SisLib_Alloc(sizeof(SisBuffer));
        if (alloc == NULL) {
            return 0;
        }
        alloc->data = NULL;
        text->alloc_data = alloc;
    }
    if (alloc->data != NULL) {
        HSD_SisLib_Free(alloc->data);
        alloc->data = NULL;
        alloc->end = NULL;
        alloc->size = 0;
        text->sis_buffer = NULL;
    }
    const u32 size = (u32) (sizeof head + n + sizeof tail);
    alloc->data = HSD_SisLib_Alloc((s32) size);
    if (alloc->data == NULL) {
        return 0;
    }
    alloc->size = size;
    memcpy(alloc->data, head, sizeof head);
    memcpy(alloc->data + sizeof head, glyphs, (size_t) n);
    memcpy(alloc->data + sizeof head + n, tail, sizeof tail);
    alloc->end = alloc->data + alloc->size - 1;
    alloc->count = 1;
    text->sis_buffer = alloc->data;
    return 1;
}

int host_menu_return(int* kind, int* sel)
{
    if (g_return.set) {
        /* Back to the entry a screen opened from, in its submenu if it's in one */
        g_return.set = 0;
        if (g_return.kind != SUB_KIND) {
            g_active = -1;
        }
        *kind = g_return.kind;
        *sel = g_return.sel;
        return 1;
    }
    g_active = -1;
    if (host_online_menu()) {
        /* The host's main menu online starts on VS Mode */
        *kind = MENU_KIND_MAIN;
        *sel = SEL_MAIN_VS;
        return 1;
    }
    return 0;
}

/* Darkens every material under `jobj`: a stage icon a mod turned off */
static void dim(HSD_JObj* j, int siblings)
{
    for (; j != NULL; j = siblings ? j->next : NULL) {
        if (!(j->flags & (JOBJ_INSTANCE | JOBJ_PTCL | JOBJ_SPLINE))) {
            for (HSD_DObj* d = HSD_JObjGetDObj(j); d != NULL; d = d->next) {
                if (d->mobj != NULL && d->mobj->mat != NULL) {
                    GXColor* c = &d->mobj->mat->diffuse;
                    c->r = (u8) (c->r * 35 / 100);
                    c->g = (u8) (c->g * 35 / 100);
                    c->b = (u8) (c->b * 35 / 100);
                    d->mobj->mat->alpha = 0.3f;
                }
            }
        }
        if (!(j->flags & JOBJ_INSTANCE)) {
            dim(j->child, 1);
        }
    }
}

void host_jobj_dim(HSD_JObj* jobj)
{
    dim(jobj, 0);
}

static void mark_art(HSD_JObj* j, int siblings, int art)
{
    for (; j != NULL; j = siblings ? j->next : NULL) {
        if (!(j->flags & (JOBJ_INSTANCE | JOBJ_PTCL | JOBJ_SPLINE))) {
            for (HSD_DObj* d = HSD_JObjGetDObj(j); d != NULL; d = d->next) {
                for (HSD_TObj* t = d->mobj != NULL ? d->mobj->tobj : NULL; t != NULL; t = t->next) {
                    if (t->aobj != NULL) {
                        t->tgg_art = (u16) art;
                    }
                }
            }
        }
        if (!(j->flags & JOBJ_INSTANCE)) {
            mark_art(j->child, 1, art);
        }
    }
}

void host_jobj_art(HSD_JObj* jobj, int art)
{
    mark_art(jobj, 0, art);
}


/* ---- A submenu's title ------------------------------------------------------ */

/* `text` in the game's font, white and slanted like the menus' titles, left
 * aligned in a title's texture: 168x32 I4 in 8x8 tiles */
static uint8_t* render_title(const char* text)
{
    static const TextTexStyle style = {
        .width = TITLE_W,
        .height = TITLE_H,
        .rows = TITLE_ROWS,
        .base_scale = 0.95f,
        .h_margin = 12.0f,
        .centered = 0,
        .left_pad = 4.0f,
        .italic_slope = 0.22f,
        .bold_passes = 2,
        .additive = 0,
        .ia4 = 0,
    };
    return render_text_tex(text, &style);
}

/* The title tobj that shows the main menu's entries' titles: five 168x28
 * frames, 1-P Mode to Data; VS Mode is the second */
static void swap_title(HSD_JObj* j, HSD_ImageDesc* title, int siblings)
{
    for (; j != NULL; j = siblings ? j->next : NULL) {
        if (!(j->flags & (JOBJ_INSTANCE | JOBJ_PTCL | JOBJ_SPLINE))) {
            for (HSD_DObj* d = HSD_JObjGetDObj(j); d != NULL; d = d->next) {
                for (HSD_TObj* t = d->mobj != NULL ? d->mobj->tobj : NULL; t != NULL;
                     t = t->next)
                {
                    HSD_ImageDesc** tbl = t->imagetbl;
                    if (tbl == NULL) {
                        continue;
                    }
                    int n = 0;
                    while (n < 6 && tbl[n] != NULL && tbl[n]->width == TITLE_W &&
                           tbl[n]->height == TITLE_H)
                    {
                        n++;
                    }
                    if (n == 5 && tbl[5] == NULL && t->imagedesc == tbl[1]) {
                        t->imagedesc = title;
                    }
                }
            }
        }
        if (!(j->flags & JOBJ_INSTANCE)) {
            swap_title(j->child, title, 1);
        }
    }
}

void host_menu_panel(HSD_JObj* panel)
{
    static HSD_ImageDesc desc[SUBS];
    static uint8_t* image[SUBS];
    if (g_active < MENUS || g_parent.title == NULL) {
        return;
    }
    const int s = g_active - MENUS;
    if (image[s] == NULL) {
        image[s] = render_title(g_parent.title);
        memset(&desc[s], 0, sizeof desc[s]);
        desc[s].image_ptr = (void*) image[s];
        desc[s].width = TITLE_W;
        desc[s].height = TITLE_H;
        desc[s].format = GX_TF_I4;
    }
    swap_title(panel, &desc[s], 0);
}

void tgg_menu_back(void)
{
    g_back = g_active >= 0;
}

/* ---- The game's Name Entry keyboard, for a mod's entry -------------------- */

static struct {
    void (*done)(const char* text);
    int pending; /* open it on the menu's next input */
    int open;    /* it's shown */
    int kind, sel;
    int have;    /* typed, or backed out: done gets it on the next frame */
    char text[16];
    int cancelled;
} g_kb;

/* mnname.c: opens the game's Name Entry keyboard from a menu's think */
void mn_tgg_open_keyboard(void);

int tgg_menu_keyboard(void (*done)(const char* text))
{
    if (g_active < 0 || done == NULL || g_kb.open || g_kb.pending) {
        return -1;
    }
    g_kb.done = done;
    g_kb.pending = 1;
    return 0;
}

/* From the submenu's think: the keyboard opens */
static int keyboard_open(void)
{
    if (!g_kb.pending) {
        return 0;
    }
    g_kb.pending = 0;
    g_kb.open = 1;
    g_kb.kind = (int) mn_804A04F0.cur_menu;
    g_kb.sel = (int) mn_804A04F0.hovered_selection;
    lbAudioAx_80024030(1);
    mn_tgg_open_keyboard();
    return 1;
}

int host_menu_keyboard_open(void)
{
    return g_kb.open;
}

void host_menu_keyboard_closed(const char* text)
{
    g_kb.open = 0;
    g_kb.have = 1;
    g_kb.cancelled = text == NULL;
    snprintf(g_kb.text, sizeof g_kb.text, "%s", text != NULL ? text : "");
}

void host_menu_keyboard_return(int* kind, int* sel)
{
    *kind = g_kb.kind;
    *sel = g_kb.sel;
    g_redo_line = 1; /* the rebuilt panel starts without the entry's line */
}

/* On the displayed frame after: the mod gets what was typed */
static void keyboard_frame(void)
{
    if (!g_kb.have) {
        return;
    }
    g_kb.have = 0;
    if (g_kb.done != NULL) {
        g_kb.done(g_kb.cancelled ? NULL : g_kb.text);
    }
}

/* ---- Shared entries, for a match maker ------------------------------------- */

/* The main menu's shared entry `id`, or NULL */
static const Entry* shared_entry(int index, const char* id)
{
    menus_init();
    const Rows* menu = &g_menus[MENU_KIND_MAIN];
    int n = 0;
    for (int r = 0; r < menu->n; r++) {
        const Entry* e = &menu->rows[r];
        if (e->e == NULL || !e->e->shared || e->e->screen == NULL || entry_hidden(e)) {
            continue;
        }
        if (id != NULL ? strcmp(e->id, id) == 0 : n == index) {
            return e;
        }
        n++;
    }
    return NULL;
}

const char* tgg_menu_shared(int i)
{
    const Entry* e = i >= 0 ? shared_entry(i, NULL) : NULL;
    return e != NULL ? e->id : NULL;
}

const char* tgg_menu_label(const char* id)
{
    menus_init();
    for (int m = 0; id != NULL && m < MENUS + g_n_subs; m++) {
        for (int r = 0; r < g_menus[m].n; r++) {
            const Entry* e = &g_menus[m].rows[r];
            if (strcmp(e->id, id) == 0) {
                return e->e != NULL && e->e->label != NULL ? e->e->label : e->id;
            }
        }
    }
    return NULL;
}

int tgg_menu_pick(const char* id)
{
    const Entry* e = id != NULL ? shared_entry(0, id) : NULL;
    if (e == NULL) {
        return -1;
    }
    tgg_log_from(e->mod, "menus: %s picked by a mod", e->id);
    return tgg_screen_open(e->e->screen);
}
