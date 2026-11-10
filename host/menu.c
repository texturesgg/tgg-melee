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

#define tgg_log_from(mod, fmt, ...) \
    printf("%s: " fmt "\n", tgg_mods_id(mod), __VA_ARGS__)

#define MENUS 6 /* main, 1p, vs, trophies, options, data: MenuKind 0 to 5 */
#define ROWS 10 /* the most entries a menu lays out (mnmain.c's slots) */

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

static Rows g_menus[MENUS];
static int g_ready;
/* The entry a mod's screen was opened from, to come back to */
static struct {
    int set, kind, sel;
} g_return;

static int menu_of(const char* id, const char** name)
{
    const char* slash = strchr(id, '/');
    if (slash == NULL) {
        return -1;
    }
    for (int m = 0; m < MENUS; m++) {
        if (strlen(menu_names[m]) == (size_t) (slash - id) &&
            strncmp(id, menu_names[m], (size_t) (slash - id)) == 0)
        {
            *name = slash + 1;
            return m;
        }
    }
    return -1;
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
    const int m = menu_of(id, &name);
    if (m < 0) {
        tgg_log_from(mod, "menus: %s isn't a menu entry (\"main/vs\", say)", id);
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
            tgg_log_from(mod, "menus: %s has no room for %s (ten entries at most)",
                         menu_names[m], id);
            return;
        }
        r = menu->n++;
        Entry* row = &menu->rows[r];
        memset(row, 0, sizeof *row);
        row->mod = mod;
        row->e = e;
        static int next_sel[MENUS];
        row->sel = HOST_MENU_MOD + next_sel[m]++;
        snprintf(row->id, sizeof row->id, "%s", id);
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
}

static Rows* menu_get(int kind)
{
    menus_init();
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

int host_menu_hidden(int kind, int sel)
{
    const Entry* e = entry_get(kind, sel);
    if (kind == MENU_KIND_MAIN && host_online_menu()) {
        /* Online, the host plays VS Mode or a mod's shared entry */
        const int shared = e != NULL && e->e != NULL && (e->e->shared || e->e->online) &&
                           !e->e->hidden;
        return sel == SEL_MAIN_VS ? 0 : !shared;
    }
    return e != NULL && e->e != NULL && e->e->hidden;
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
    if (e != NULL && e->e->picture != NULL && menu_of(e->e->picture, &name) == kind) {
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

/* Does what a mod says the entry does */
static int activate(const Entry* e)
{
    if (e == NULL || e->e == NULL || (e->e->screen == NULL && e->e->action == NULL)) {
        return 0;
    }
    lbAudioAx_80024030(1);
    mn_804D6BC8.cooldown = 5;
    if (e->e->shared && e->e->screen != NULL && host_online_menu()) {
        /* Online, a shared entry opens on every game */
        host_online_open(e->id);
    }
    if (e->e->screen != NULL) {
        g_return.set = 1;
        g_return.kind = (int) mn_804A04F0.cur_menu;
        g_return.sel = (int) mn_804A04F0.hovered_selection;
        if (tgg_screen_open(e->e->screen) != 0) {
            tgg_log_from(e->mod, "menus: can't open %s's screen", e->id);
        }
    } else {
        e->e->action();
    }
    return 1;
}

int host_menu_input(int kind, uint32_t buttons)
{
    Rows* menu = menu_get(kind);
    if (menu == NULL) {
        return 0;
    }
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

/* `text` in the game's font, white, centered in a label's texture */
static uint8_t* render_label(const char* text)
{
    float width = 0;
    for (const char* p = text; *p != '\0'; p++) {
        float left, advance;
        host_glyph((u8) *p, &left, &advance);
        width += advance;
    }
    /* Glyphs are 32 units; the game's labels are about 26 pixels tall */
    float scale = 0.8f;
    if (width * scale > LABEL_W - 8) {
        scale = (LABEL_W - 8) / (width > 0 ? width : 1);
    }
    static float cover[LABEL_ROWS][LABEL_W];
    memset(cover, 0, sizeof cover);
    float pen = (LABEL_W - width * scale) / 2;
    const float top = (LABEL_H - 32 * scale) / 2;
    for (const char* p = text; *p != '\0'; p++) {
        float left, advance;
        const int g = host_glyph((u8) *p, &left, &advance);
        if (g >= 0) {
            const float gx = pen - left * scale;
            for (int y = 0; y < LABEL_H; y++) {
                for (int x = 0; x < LABEL_W; x++) {
                    /* Bilinear, from the glyph's 32x32 */
                    const float u = (x + 0.5f - gx) / scale - 0.5f;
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
                    cover[y][x] += a / 15.0f;
                }
            }
        }
        pen += advance * scale;
    }
    /* IA4: a byte per texel, alpha in the high nibble, in 8x4 tiles */
    uint8_t* out = calloc(LABEL_W * LABEL_ROWS, 1);
    if (out == NULL) {
        abort();
    }
    for (int y = 0; y < LABEL_ROWS; y++) {
        for (int x = 0; x < LABEL_W; x++) {
            const float c = cover[y][x] > 1 ? 1 : cover[y][x];
            const int a = (int) (c * 15 + 0.5f);
            const int tile = (y / 4) * (LABEL_W / 8) + x / 8;
            out[tile * 32 + (y % 4) * 8 + x % 8] = (uint8_t) (a << 4 | 0xF);
        }
    }
    return out;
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

int host_menu_description(int kind, int sel, HSD_Text* text)
{
    const Entry* e = entry_get(kind, sel);
    if (e == NULL || e->e == NULL || e->e->description == NULL) {
        return 0;
    }
    /* As the game's descriptions are written: kerned, centered, gray, at 0.7,
     * then fitted */
    static const u8 head[] = { 0x16, 0x10, 0x0C, 0xAA, 0xAA, 0xAA, 0x0E, 0x00, 0xB3,
                               0x00, 0xB3, 0x06, 0x00, 0x00, 0x00, 0x00, 0x18 };
    static const u8 tail[] = { 0x0F, 0x0D, 0x00 };
    u8 ascii[256], glyphs[512];
    snprintf((char*) ascii, sizeof ascii, "%s", e->e->description);
    const s32 n = HSD_SisLib_803A67EC(glyphs, ascii);
    SisBuffer* alloc = text->alloc_data;
    if (alloc == NULL) {
        alloc = HSD_SisLib_Alloc(sizeof(SisBuffer));
        alloc->data = NULL;
        text->alloc_data = alloc;
    }
    if (alloc->data != NULL) {
        HSD_SisLib_Free(alloc->data);
    }
    alloc->size = (u32) (sizeof head + n + sizeof tail);
    alloc->data = HSD_SisLib_Alloc((s32) alloc->size);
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
    if (host_online_menu()) {
        /* The host's main menu online starts on VS Mode */
        g_return.set = 0;
        *kind = MENU_KIND_MAIN;
        *sel = SEL_MAIN_VS;
        return 1;
    }
    if (!g_return.set) {
        return 0;
    }
    g_return.set = 0;
    *kind = g_return.kind;
    *sel = g_return.sel;
    return 1;
}

const tgg_screen* host_menu_shared_screen(const char* id)
{
    const char* name;
    const int kind = menu_of(id, &name);
    menus_init();
    const Rows* menu = kind >= 0 ? &g_menus[kind] : NULL;
    for (int r = 0; menu != NULL && r < menu->n; r++) {
        const Entry* e = &menu->rows[r];
        if (strcmp(e->id, id) == 0 && e->e != NULL && e->e->shared) {
            return e->e->screen;
        }
    }
    return NULL;
}
