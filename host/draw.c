/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * Drawing over the game (tgg/draw.h): the hud_draw event, and rectangles,
 * text and images drawn straight with GX on top of the scene.
 *
 * The scene loop (gmscene.c) calls host_hud_draw after every camera has
 * drawn and before the frame is copied out. It sets its own GX state for a
 * flat screen in the game's 640x480 coordinates, widened on both sides when
 * the window is wider than 4:3, runs the port's own screens and then the
 * hud_draw subscribers, and puts HSD's state cache back, so the game never
 * sees what was drawn here. Nothing here writes the game's memory.
 *
 * Text is the game's SIS font: the 32x32 I4 glyphs the port copies from the
 * disc's executable (host/dol.c), their margins for spacing, and the same
 * ASCII-to-glyph mapping the game's text code uses. Images are textures from
 * the game's archives, read from the disc into memory the port keeps
 * (host_archive_private), picked from a texture animation's frames as the
 * game picks them.
 */
#include <dolphin/gx.h>
#include <dolphin/mtx.h>

#include <melee/cm/camera.h>
#include <melee/ft/forward.h>
#include <melee/lb/lbvector.h>
#include <melee/gm/gm_1601.h>
#include <melee/kind_table.h>
#include <melee/mn/mnstagesel.h>
#include <melee/sc/types.h>
#include <sysdolphin/baselib/aobj.h>
#include <sysdolphin/baselib/archive.h>
#include <sysdolphin/baselib/fobj.h>
#include <sysdolphin/baselib/mobj.h>
#include <sysdolphin/baselib/sislib_font.h>
#include <sysdolphin/baselib/state.h>
#include <sysdolphin/baselib/tobj.h>

#include <aurora/aurora.h>

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "host.h"
#include "tgg_mods.h"
/* The port's own code: the API's declarations, without a mod's records */
#define TGG_RUNTIME 1
#include "tgg/content.h"
#include "tgg/draw.h"
#include "tgg/internal/emit.h"

extern TextGlyphTexture HSD_SisLib_FontAtlas[287];

static struct {
    int active;      /* inside hud_draw: draw calls work */
    int warned;      /* a draw call outside it was logged */
    float left, right;
} hud;

/* ---- Glyphs --------------------------------------------------------------- */

/* The atlas index of each ASCII character, or -1 */
static short glyph_of[128];

static int glyph_index(u8 hi, u8 lo)
{
    for (int i = 0; i < (int) (sizeof lbl_8040C8C0 / sizeof *lbl_8040C8C0); i++) {
        if (lbl_8040C8C0[i].lead == hi && lbl_8040C8C0[i].trail == lo) {
            const int code = HSD_SisLib_8040C680[i].hi << 8 | HSD_SisLib_8040C680[i].lo;
            const int at = code - 0x2000;
            return at >= 0 && at < 287 ? at : -1;
        }
    }
    return -1;
}

/* The Shift-JIS character the game's text code (HSD_SisLib_803A67EC) uses
 * for each ASCII one, and full-width forms for the punctuation it leaves out */
static void glyphs_init(void)
{
    static int done;
    if (done) {
        return;
    }
    done = 1;
    static const struct {
        char c;
        u8 lo;
    } punct[] = {
        { ' ', 0x40 }, { ',', 0x43 }, { '.', 0x44 }, { ':', 0x46 }, { ';', 0x47 },
        { '?', 0x48 }, { '!', 0x49 }, { '_', 0x51 }, { '/', 0x5E }, { '~', 0x60 },
        { '|', 0x62 }, { '\'', 0x66 }, { '"', 0x68 }, { '(', 0x69 }, { ')', 0x6A },
        { '[', 0x6D }, { ']', 0x6E }, { '{', 0x6F }, { '}', 0x70 }, { '+', 0x7B },
        { '-', 0x7C }, { '=', 0x81 }, { '<', 0x83 }, { '>', 0x84 }, { '\\', 0x8F },
        { '$', 0x90 }, { '%', 0x93 }, { '#', 0x94 }, { '&', 0x95 }, { '*', 0x96 },
        { '@', 0x97 },
    };
    for (int c = 0; c < 128; c++) {
        glyph_of[c] = -1;
    }
    for (size_t i = 0; i < sizeof punct / sizeof *punct; i++) {
        glyph_of[(u8) punct[i].c] = (short) glyph_index(0x81, punct[i].lo);
    }
    for (int c = '0'; c <= '9'; c++) {
        glyph_of[c] = (short) glyph_index(0x82, (u8) (c + 0x1F));
    }
    for (int c = 'A'; c <= 'Z'; c++) {
        glyph_of[c] = (short) glyph_index(0x82, (u8) (c + 0x1F));
    }
    for (int c = 'a'; c <= 'z'; c++) {
        glyph_of[c] = (short) glyph_index(0x82, (u8) (c + 0x20));
    }
}

/* A glyph's place on a line, in 32-unit cells: drawn from `left` before the
 * pen, and moves the pen by `advance` (SIS's kerned layout, hsd_3A76.c) */
static int glyph_metrics(int c, float* left, float* advance)
{
    glyphs_init();
    const int g = c >= 0 && c < 128 ? glyph_of[c] : -1;
    if (g < 0) {
        *left = 0;
        *advance = 0;
        return -1;
    }
    const TextGlyphMetrics* m = &HSD_SisLib_8040CB00[g];
    *left = (float) (m->left - 1);
    *advance = 32.0f - (float) (m->left + m->right - 2);
    if (c == ' ') {
        /* The full-width space is as wide as a full-width letter */
        *advance = 12.0f;
    }
    return g;
}

int host_glyph(int c, float* left, float* advance)
{
    return glyph_metrics(c, left, advance);
}

float tgg_draw_text_width(float size, const char* text)
{
    const float s = size / 32.0f;
    float w = 0;
    for (const u8* p = (const u8*) text; p != NULL && *p != '\0'; p++) {
        float left, advance;
        glyph_metrics(*p, &left, &advance);
        w += advance * s;
    }
    return w;
}

void tgg_draw_text_fit(char* out, int cap, float size, float width, const char* text)
{
    if (cap <= 0) {
        return;
    }
    snprintf(out, (size_t) cap, "%s", text != NULL ? text : "");
    if (tgg_draw_text_width(size, out) <= width) {
        return;
    }
    const float dots = tgg_draw_text_width(size, "...");
    int n = (int) strlen(out);
    while (n > 0) {
        out[--n] = '\0';
        if (tgg_draw_text_width(size, out) + dots <= width) {
            break;
        }
    }
    if (n + 4 <= cap) {
        strcat(out, "...");
    }
}


void tgg_draw_text_fit_end(char* out, int cap, float size, float width, const char* text)
{
    if (cap <= 0) {
        return;
    }
    text = text != NULL ? text : "";
    if (tgg_draw_text_width(size, text) <= width) {
        snprintf(out, (size_t) cap, "%s", text);
        return;
    }
    const float dots = tgg_draw_text_width(size, "...");
    const char* start = text;
    while (*start != '\0' && tgg_draw_text_width(size, start) + dots > width) {
        start++;
    }
    snprintf(out, (size_t) cap, "...%s", start);
}
/* ---- GX state --------------------------------------------------------------- */

enum { MODE_NONE, MODE_COLOR, MODE_GLYPH, MODE_IMAGE };
static int g_mode;

/* TGG_DRAW_TRACE=<file>: every draw call in hud_draw, a line each, floats exact
 * (%a), each shown frame's after a "--": for checking that two versions of a mod
 * draw the same (a C mod and its script) */
static FILE* trace_file(void)
{
    static int opened;
    static FILE* f;
    if (!opened) {
        opened = 1;
        const char* path = getenv("TGG_DRAW_TRACE");
        f = path != NULL && path[0] != '\0' ? fopen(path, "w") : NULL;
    }
    return f;
}

static void trace_color(FILE* f, tgg_color c)
{
    fprintf(f, " %u,%u,%u,%u", c.r, c.g, c.b, c.a);
}

static int outside(const char* what)
{
    if (hud.active) {
        return 0;
    }
    if (!hud.warned) {
        hud.warned = 1;
        fprintf(stderr, "draw: %s outside hud_draw does nothing (see %s/drawing)\n", what,
                "https://textures.gg/docs/mods/latest");
    }
    return 1;
}

static void set_mode(int mode)
{
    if (g_mode == mode) {
        return;
    }
    g_mode = mode;
    GXClearVtxDesc();
    GXSetVtxAttrFmt(GX_VTXFMT0, GX_VA_POS, GX_POS_XYZ, GX_F32, 0);
    GXSetVtxDesc(GX_VA_POS, GX_DIRECT);
    if (mode == MODE_COLOR) {
        GXSetNumTexGens(0);
        GXSetTevOrder(GX_TEVSTAGE0, GX_TEXCOORD_NULL, GX_TEXMAP_NULL, GX_COLOR_NULL);
        GXSetTevColorIn(GX_TEVSTAGE0, GX_CC_ZERO, GX_CC_ZERO, GX_CC_ZERO, GX_CC_C0);
        GXSetTevAlphaIn(GX_TEVSTAGE0, GX_CA_ZERO, GX_CA_ZERO, GX_CA_ZERO, GX_CA_A0);
    } else {
        GXSetVtxAttrFmt(GX_VTXFMT0, GX_VA_TEX0, GX_TEX_ST, GX_F32, 0);
        GXSetVtxDesc(GX_VA_TEX0, GX_DIRECT);
        GXSetNumTexGens(1);
        GXSetTexCoordGen2(GX_TEXCOORD0, GX_TG_MTX2x4, GX_TG_TEX0, GX_IDENTITY, GX_DISABLE,
                          GX_PTIDENTITY);
        GXSetTevOrder(GX_TEVSTAGE0, GX_TEXCOORD0, GX_TEXMAP0, GX_COLOR_NULL);
        if (mode == MODE_GLYPH) {
            /* The glyph's intensity is its coverage, as SIS draws it */
            GXSetTevColorIn(GX_TEVSTAGE0, GX_CC_ZERO, GX_CC_ZERO, GX_CC_ZERO, GX_CC_C0);
        } else {
            GXSetTevColorIn(GX_TEVSTAGE0, GX_CC_ZERO, GX_CC_TEXC, GX_CC_C0, GX_CC_ZERO);
        }
        GXSetTevAlphaIn(GX_TEVSTAGE0, GX_CA_ZERO, GX_CA_TEXA, GX_CA_A0, GX_CA_ZERO);
    }
    GXSetTevColorOp(GX_TEVSTAGE0, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVPREV);
    GXSetTevAlphaOp(GX_TEVSTAGE0, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVPREV);
}

static void quad(float x0, float y0, float x1, float y1, float u0, float v0, float u1, float v1,
                 int textured)
{
    GXBegin(GX_QUADS, GX_VTXFMT0, 4);
    GXPosition3f32(x0, y0, 0.0f);
    if (textured) {
        GXTexCoord2f32(u0, v0);
    }
    GXPosition3f32(x1, y0, 0.0f);
    if (textured) {
        GXTexCoord2f32(u1, v0);
    }
    GXPosition3f32(x1, y1, 0.0f);
    if (textured) {
        GXTexCoord2f32(u1, v1);
    }
    GXPosition3f32(x0, y1, 0.0f);
    if (textured) {
        GXTexCoord2f32(u0, v1);
    }
    GXEnd();
}

tgg_rect tgg_draw_bounds(void)
{
    if (!hud.active) {
        /* Outside hud_draw: the window as it is now */
        const AuroraWindowSize size = aurora_get_window_size();
        float aspect = size.fb_height != 0 ? (float) size.fb_width / (float) size.fb_height : 0;
        if (!(aspect > 4.0f / 3.0f)) {
            aspect = 4.0f / 3.0f;
        }
        const float half = 240.0f * aspect;
        return (tgg_rect) { 320.0f - half, 0, 2 * half, 480 };
    }
    return (tgg_rect) { hud.left, 0, hud.right - hud.left, 480 };
}

void tgg_draw_clip(const tgg_rect* r)
{
    if (outside("tgg_draw_clip")) {
        return;
    }
    const float width = hud.right - hud.left;
    if (r == NULL) {
        GXSetScissor(0, 0, 640, 480);
        return;
    }
    /* The scissor is in the 640x480 viewport the projection fills */
    float x0 = (r->x - hud.left) * 640.0f / width;
    float x1 = (r->x + r->w - hud.left) * 640.0f / width;
    float y0 = r->y, y1 = r->y + r->h;
    x0 = x0 < 0 ? 0 : x0;
    y0 = y0 < 0 ? 0 : y0;
    x1 = x1 > 640 ? 640 : x1;
    y1 = y1 > 480 ? 480 : y1;
    if (x1 <= x0 || y1 <= y0) {
        x0 = y0 = 0;
        x1 = y1 = 1;
    }
    GXSetScissor((u32) x0, (u32) y0, (u32) (x1 - x0 + 0.5f), (u32) (y1 - y0 + 0.5f));
}

int tgg_draw_world_to_screen(float x, float y, float* sx, float* sy)
{
    float px = 0, py = 0;
    int in_view = 0;
    /* The game's projection refuses points past 50000 */
    if (tgg_in_match() && x > -50000.0f && x < 50000.0f && y > -50000.0f && y < 50000.0f) {
        HSD_GObj* camera = Camera_80030A50();
        HSD_CObj* cobj = camera != NULL ? GET_COBJ(camera) : NULL;
        const Vec3 world = { x, y, 0 };
        Vec3 screen;
        if (cobj != NULL && lbVector_WorldToScreen(cobj, &world, &screen, 1) != NULL &&
            screen.x == screen.x && screen.y == screen.y)
        {
            in_view = screen.x >= 0 && screen.x < 640 && screen.y >= 0 && screen.y < 480;
            /* The game's 640 columns fill the window, which drawing widens
             * past 640 when it's wider than 4:3 */
            const tgg_rect b = tgg_draw_bounds();
            px = host_clamp(b.x + screen.x * b.w / 640.0f, 100000.0f);
            py = host_clamp(screen.y, 100000.0f);
        }
    }
    if (sx != NULL) {
        *sx = px;
    }
    if (sy != NULL) {
        *sy = py;
    }
    return in_view;
}

void tgg_draw_rect(float x, float y, float w, float h, tgg_color color)
{
    if (outside("tgg_draw_rect") || w <= 0 || h <= 0) {
        return;
    }
    FILE* trace = trace_file();
    if (trace != NULL) {
        fprintf(trace, "rect %a %a %a %a", x, y, w, h);
        trace_color(trace, color);
        fputc('\n', trace);
    }
    set_mode(MODE_COLOR);
    GXSetTevColor(GX_TEVREG0, (GXColor) { color.r, color.g, color.b, color.a });
    quad(x, y, x + w, y + h, 0, 0, 0, 0, 0);
}

float tgg_draw_text(float x, float y, float size, tgg_color color, int align, const char* text)
{
    if (text == NULL) {
        return 0;
    }
    const float width = tgg_draw_text_width(size, text);
    FILE* trace = hud.active ? trace_file() : NULL;
    if (trace != NULL) {
        fprintf(trace, "text %a %a %a %d", x, y, size, align);
        trace_color(trace, color);
        fprintf(trace, " %s\n", text);
    }
    if (outside("tgg_draw_text")) {
        return width;
    }
    const float s = size / 32.0f;
    float pen = x;
    if (align == TGG_ALIGN_CENTER) {
        pen -= width / 2;
    } else if (align == TGG_ALIGN_RIGHT) {
        pen -= width;
    }
    set_mode(MODE_GLYPH);
    GXSetTevColor(GX_TEVREG0, (GXColor) { color.r, color.g, color.b, color.a });
    for (const u8* p = (const u8*) text; *p != '\0'; p++) {
        float left, advance;
        const int g = glyph_metrics(*p, &left, &advance);
        if (g >= 0 && *p != ' ') {
            GXTexObj tex;
            GXInitTexObj(&tex, HSD_SisLib_FontAtlas[g].data, 32, 32, GX_TF_I4, GX_CLAMP,
                         GX_CLAMP, GX_FALSE);
            GXInitTexObjLOD(&tex, GX_LINEAR, GX_LINEAR, 0, 0, 0, GX_FALSE, GX_FALSE,
                            GX_ANISO_1);
            GXLoadTexObj(&tex, GX_TEXMAP0);
            const float gx = pen - left * s;
            quad(gx, y, gx + 32 * s, y + 32 * s, 0, 0, 1, 1, 1);
        }
        pen += advance * s;
    }
    return width;
}

/* ---- Images ------------------------------------------------------------------ */

struct tgg_image {
    const HSD_ImageDesc* image;
    const HSD_TlutDesc* tlut;
};

/* The value of an animation track at `frame`: the last key at or before it.
 * Image and palette tracks hold indexes, which only change at keys. The
 * encoding is the game's (sysdolphin/baselib/fobj.c). */
static float parse_float(const u8** p, u8 frac)
{
    if (frac == HSD_A_FRAC_FLOAT) {
        u32 d = (u32) (*p)[0] | (u32) (*p)[1] << 8 | (u32) (*p)[2] << 16 | (u32) (*p)[3] << 24;
        *p += 4;
        float f;
        memcpy(&f, &d, sizeof f);
        return f;
    }
    const float denom = (float) (1 << (frac & 0x1F));
    float numer;
    switch (frac & 0xE0) {
    case HSD_A_FRAC_S8:
        numer = (s8) (*p)[0];
        *p += 1;
        break;
    case HSD_A_FRAC_U8:
        numer = (*p)[0];
        *p += 1;
        break;
    case HSD_A_FRAC_S16:
        numer = (s16) ((*p)[1] << 8 | (*p)[0]);
        *p += 2;
        break;
    case HSD_A_FRAC_U16:
        numer = (u16) ((*p)[1] << 8 | (*p)[0]);
        *p += 2;
        break;
    default:
        return 0;
    }
    return numer / denom;
}

static u32 parse_count(const u8** p)
{
    u8 d = *(*p)++;
    u32 n = ((d >> 4) & 7) + 1;
    int shift = 3;
    while (d & 0x80) {
        d = *(*p)++;
        n += (u32) (d & 0x7F) << shift;
        shift += 7;
    }
    return n;
}

static u32 parse_wait(const u8** p)
{
    u32 wait = 0;
    int shift = 0;
    u8 d;
    do {
        d = *(*p)++;
        wait |= (u32) (d & 0x7F) << shift;
        shift += 7;
    } while (d & 0x80);
    return wait;
}

static int track_at(const HSD_FObjDesc* desc, float frame, float* value)
{
    if (desc == NULL || desc->ad == NULL) {
        return 0;
    }
    const u8* p = (const u8*) desc->ad;
    const u8* end = p + desc->length;
    float t = -desc->startframe;
    float v = 0;
    int have = 0;
    while (p < end) {
        const int op = *p & 0xF;
        u32 n = parse_count(&p);
        while (n-- > 0 && p < end) {
            float key;
            switch (op) {
            case HSD_A_OP_SLP:
                parse_float(&p, desc->frac_slope);
                continue;
            case HSD_A_OP_SPL:
                key = parse_float(&p, desc->frac_value);
                parse_float(&p, desc->frac_slope);
                break;
            case HSD_A_OP_CON:
            case HSD_A_OP_LIN:
            case HSD_A_OP_SPL0:
            case HSD_A_OP_KEY:
                key = parse_float(&p, desc->frac_value);
                break;
            default:
                *value = v;
                return have;
            }
            if (have && t > frame) {
                *value = v;
                return 1;
            }
            v = key;
            have = 1;
            t += (float) parse_wait(&p);
        }
    }
    *value = v;
    return have;
}

/* The first texture animation under a material animation tree with at least
 * `min_images` images */
static const HSD_TexAnim* find_texanim(const HSD_MatAnimJoint* j, int min_images)
{
    for (; j != NULL; j = j->next) {
        for (const HSD_MatAnim* m = j->matanim; m != NULL; m = m->next) {
            for (const HSD_TexAnim* t = m->texanim; t != NULL; t = t->next) {
                if (t->n_imagetbl >= min_images) {
                    return t;
                }
            }
        }
        const HSD_TexAnim* found = find_texanim(j->child, min_images);
        if (found != NULL) {
            return found;
        }
    }
    return NULL;
}

/* The image and palette a texture animation shows at `frame` */
static int texanim_at(const HSD_TexAnim* t, float frame, tgg_image* out)
{
    if (t == NULL || t->aobjdesc == NULL) {
        return 0;
    }
    float image = -1, tlut = -1;
    for (const HSD_FObjDesc* f = t->aobjdesc->fobjdesc; f != NULL; f = f->next) {
        float v;
        if (f->type == HSD_A_T_TIMG && track_at(f, frame, &v)) {
            image = v;
        } else if (f->type == HSD_A_T_TCLT && track_at(f, frame, &v)) {
            tlut = v;
        }
    }
    const int i = (int) image;
    if (i < 0 || i >= t->n_imagetbl || t->imagetbl[i] == NULL) {
        return 0;
    }
    out->image = t->imagetbl[i];
    const int k = (int) tlut;
    out->tlut = k >= 0 && k < t->n_tluttbl ? t->tluttbl[k] : NULL;
    return 1;
}

/* The stock icons (IfAll's Stc_scemdls) and the stage select's models */
static struct {
    int tried;
    const HSD_TexAnim* stock;
} ifall;
static struct {
    int tried;
    const HSD_TexAnim* stacked[2];
    const HSD_TexAnim* large;
    const HSD_TexAnim* special;
    const HSD_TexAnim* name;
} sss;

static HSD_Archive* open_lang(const char* base)
{
    char path[64];
    snprintf(path, sizeof path, "%s.usd", base);
    HSD_Archive* a = host_archive_private(path);
    if (a == NULL) {
        snprintf(path, sizeof path, "%s.dat", base);
        a = host_archive_private(path);
    }
    return a;
}

const tgg_image* tgg_image_stock_icon(const char* character, int costume)
{
    int ckind = character != NULL ? tgg_content_character_number(character) : -1;
    if (!ifall.tried) {
        ifall.tried = 1;
        HSD_Archive* a = open_lang("IfAll");
        DynamicModelDesc** models =
            a != NULL ? HSD_ArchiveGetPublicAddress(a, "Stc_scemdls") : NULL;
        for (int m = 0; models != NULL && models[m] != NULL && ifall.stock == NULL; m++) {
            for (int k = 0; models[m]->matanims != NULL && models[m]->matanims[k] != NULL &&
                            ifall.stock == NULL;
                 k++)
            {
                ifall.stock = find_texanim(models[m]->matanims[k], 60);
            }
        }
        if (ifall.stock == NULL) {
            fprintf(stderr, "draw: no stock icons in IfAll\n");
        }
    }
    /* An added character: its own art, or its base's icon */
    if (CH_ADDED(ckind) && ckind < 128) {
        static tgg_image art[128];
        art[ckind].image = host_art_image(host_art_id(CH_ART_STOCK, ckind));
        if (art[ckind].image != NULL) {
            return &art[ckind];
        }
        ckind = CH_CODE(ckind);
    }
    if (ifall.stock == NULL || ckind < 0 || ckind >= CKind_Playable_Count || costume < 0 ||
        costume > 5)
    {
        return NULL;
    }
    /* 30 icons per costume, cached: the first time each is asked for */
    static tgg_image cache[CKind_Playable_Count][6];
    static u8 have[CKind_Playable_Count][6];
    if (!have[ckind][costume]) {
        have[ckind][costume] = 1;
        const float frame = gm_80168B34((CharacterKind) ckind, 0, costume);
        if (!texanim_at(ifall.stock, frame, &cache[ckind][costume])) {
            cache[ckind][costume].image = NULL;
        }
    }
    return cache[ckind][costume].image != NULL ? &cache[ckind][costume] : NULL;
}

/* The stage select's rows, in its table's order (mnstagesel.c): each row's
 * stage (StKind) and picture index (x9) */
static const struct {
    u8 stkind, index;
} sss_rows[] = {
    { 0x04, 0x00 }, { 0x0B, 0x01 }, { 0x05, 0x02 }, { 0x0C, 0x03 }, { 0x0D, 0x04 },
    { 0x0E, 0x05 }, { 0x08, 0x08 }, { 0x10, 0x09 }, { 0x02, 0x0A }, { 0x11, 0x0B },
    { 0x07, 0x0C }, { 0x16, 0x0D }, { 0x06, 0x06 }, { 0x0F, 0x07 }, { 0x09, 0x12 },
    { 0x12, 0x13 }, { 0x0A, 0x10 }, { 0x18, 0x11 }, { 0x03, 0x0E }, { 0x17, 0x0F },
    { 0x13, 0x14 }, { 0x14, 0x15 }, { 0x19, 0x16 }, { 0x1B, 0x17 }, { 0x1F, 0x18 },
    { 0x20, 0x19 }, { 0x1C, 0x1A }, { 0x1D, 0x1B }, { 0x1E, 0x1C },
};
#define SSS_ROWS ((int) (sizeof sss_rows / sizeof *sss_rows))

static int sss_row(int stkind)
{
    for (int i = 0; i < SSS_ROWS; i++) {
        if (sss_rows[i].stkind == stkind) {
            return i;
        }
    }
    return -1;
}

/* The first texture animation of one joint's material animations and its
 * children's, not its siblings' */
static const HSD_TexAnim* own_texanim(const HSD_MatAnimJoint* j)
{
    if (j == NULL) {
        return NULL;
    }
    for (const HSD_MatAnim* m = j->matanim; m != NULL; m = m->next) {
        for (const HSD_TexAnim* t = m->texanim; t != NULL; t = t->next) {
            if (t->n_imagetbl >= 2) {
                return t;
            }
        }
    }
    return find_texanim(j->child, 2);
}

static void sss_open(void)
{
    if (sss.tried) {
        return;
    }
    sss.tried = 1;
    HSD_Archive* a = open_lang("MnSlMap");
    struct MnSelectStageDataTable* t =
        a != NULL ? HSD_ArchiveGetPublicAddress(a, "MnSelectStageDataTable") : NULL;
    if (t == NULL) {
        fprintf(stderr, "draw: no stage pictures in MnSlMap\n");
        return;
    }
    /* The grid's icons: two stages per stacked icon (the odd row on its
     * first child, the even row on the second), then the large and the
     * special icons */
    const HSD_MatAnimJoint* stacked = t->models.icon_stacked.matanim_joint;
    sss.stacked[0] = stacked != NULL ? own_texanim(stacked->child) : NULL;
    sss.stacked[1] =
        stacked != NULL && stacked->child != NULL ? own_texanim(stacked->child->next) : NULL;
    sss.large = find_texanim(t->models.icon_large.matanim_joint, 2);
    sss.special = find_texanim(t->models.icon_special.matanim_joint, 2);
    sss.name = find_texanim(t->models.stage_name.matanim_joint, 2);
}

static const tgg_image* stage_image(int stkind, int name)
{
    sss_open();
    /* An added stage: its own art, else its base's picture */
    static tgg_image added[2][256];
    const int art = host_stage_art(name ? HOST_STAGE_ART_NAME : HOST_STAGE_ART_ICON, stkind);
    if (art != 0) {
        tgg_image* own = &added[name][stkind & 0xFF];
        own->image = host_art_image(art);
        own->tlut = NULL;
        return own;
    }
    if (stkind >= ST_KIND_VANILLA && ST_CODE(stkind) != stkind) {
        stkind = ST_CODE(stkind);
    }
    const int row = sss_row(stkind);
    if (row < 0) {
        return NULL;
    }
    const int x9 = sss_rows[row].index;
    const HSD_TexAnim* t;
    float frame;
    /* The frames the stage select shows each row's picture and name at */
    if (name) {
        t = sss.name;
        frame = 20.0f * (float) x9;
    } else if (row < 22) {
        t = sss.stacked[row % 2 == 1 ? 0 : 1];
        frame = (float) (x9 / 2 + 2);
    } else if (row < 24) {
        t = sss.large;
        frame = (float) (x9 - 0x14);
    } else {
        t = sss.special;
        frame = (float) (x9 - 0x16);
    }
    if (t == NULL) {
        return NULL;
    }
    static tgg_image cache[2][SSS_ROWS];
    static u8 have[2][SSS_ROWS];
    if (!have[name][row]) {
        have[name][row] = 1;
        if (!texanim_at(t, frame, &cache[name][row])) {
            cache[name][row].image = NULL;
        }
    }
    return cache[name][row].image != NULL ? &cache[name][row] : NULL;
}

const tgg_image* tgg_image_stage(const char* stage)
{
    const int stkind = stage != NULL ? tgg_content_stage_number(stage) : -1;
    return stkind >= 0 ? stage_image(stkind, 0) : NULL;
}

const tgg_image* tgg_image_stage_name(const char* stage)
{
    const int stkind = stage != NULL ? tgg_content_stage_number(stage) : -1;
    return stkind >= 0 ? stage_image(stkind, 1) : NULL;
}

/* A mod's own images: PNGs from its assets/ folder, read from the mod's folder
 * (not the game's disc, which belongs to the simulation in a match) the first
 * time they're asked for and kept. At most ASSET_IMAGES of them and
 * ASSET_BYTES of pixels between all mods; one that won't load is remembered
 * too, so it's tried and logged once. */
#define ASSET_IMAGES 256
/* The mod whose event subscriber is running (mods/src/events.c), or -1 */
int tgg_event_mod(void);
#define ASSET_BYTES (64u << 20)
static struct {
    int mod;
    char name[128];
    tgg_image image;
} assets[ASSET_IMAGES];
static int n_assets;
static size_t asset_bytes;

/* A file name inside assets/: no climbing out, no absolute paths, no
 * backslashes or drive letters */
static bool asset_name_ok(const char* name)
{
    if (name == NULL || name[0] == '\0' || name[0] == '/' || strlen(name) >= sizeof assets[0].name ||
        strchr(name, '\\') != NULL || strchr(name, ':') != NULL)
    {
        return false;
    }
    for (const char* p = name; *p != '\0';) {
        const char* end = strchr(p, '/');
        const size_t len = end != NULL ? (size_t) (end - p) : strlen(p);
        if (len == 0 || (len == 2 && p[0] == '.' && p[1] == '.') || (len == 1 && p[0] == '.')) {
            return false;
        }
        p += len + (end != NULL);
    }
    return true;
}

const tgg_image* host_image_asset(int mod, const char* name)
{
    if (mod < 0 || !asset_name_ok(name)) {
        return NULL;
    }
    for (int i = 0; i < n_assets; i++) {
        if (assets[i].mod == mod && strcmp(assets[i].name, name) == 0) {
            return assets[i].image.image != NULL ? &assets[i].image : NULL;
        }
    }
    if (n_assets == ASSET_IMAGES) {
        static bool told;
        if (!told) {
            fprintf(stderr, "draw: mods have %d images already, so no more load\n", ASSET_IMAGES);
            told = true;
        }
        return NULL;
    }
    char path[1024];
    snprintf(path, sizeof path, "%s/assets/%s", tgg_mods_path(mod), name);
    HSD_ImageDesc* d = NULL;
    if (asset_bytes < ASSET_BYTES) {
        d = host_png_image(path);
    }
    if (d != NULL) {
        const size_t bytes = (size_t) ((d->width + 3) / 4) * ((d->height + 3) / 4) * 64;
        if (asset_bytes + bytes > ASSET_BYTES) {
            fprintf(stderr, "draw: %s won't fit, mods' images are at %u MB already\n", path,
                    ASSET_BYTES >> 20);
            free(d->image_ptr);
            free(d);
            d = NULL;
        } else {
            asset_bytes += bytes;
        }
    }
    assets[n_assets].mod = mod;
    snprintf(assets[n_assets].name, sizeof assets[n_assets].name, "%s", name);
    assets[n_assets].image = (tgg_image) { d, NULL };
    n_assets++;
    return d != NULL ? &assets[n_assets - 1].image : NULL;
}

const tgg_image* tgg_image_asset(const char* name)
{
    const int mod = tgg_event_mod();
    return host_image_asset(mod >= 0 ? mod : host_screen_drawing_mod(), name);
}

void tgg_image_size(const tgg_image* image, int* width, int* height)
{
    *width = image != NULL ? image->image->width : 0;
    *height = image != NULL ? image->image->height : 0;
}

void tgg_draw_image(const tgg_image* image, float x, float y, float w, float h, tgg_color tint)
{
    if (outside("tgg_draw_image") || image == NULL || w <= 0 || h <= 0) {
        return;
    }
    FILE* trace = trace_file();
    if (trace != NULL) {
        fprintf(trace, "image %a %a %a %a", x, y, w, h);
        trace_color(trace, tint);
        fputc('\n', trace);
    }
    const HSD_ImageDesc* d = image->image;
    GXTexObj tex;
    switch (d->format) {
    case GX_TF_C4:
    case GX_TF_C8:
    case GX_TF_C14X2: {
        if (image->tlut == NULL) {
            return;
        }
        GXTlutObj tlut;
        GXInitTlutObj(&tlut, image->tlut->lut, image->tlut->fmt, image->tlut->n_entries);
        GXLoadTlut(&tlut, GX_TLUT0);
        GXInitTexObjCI(&tex, d->image_ptr, d->width, d->height, (GXCITexFmt) d->format,
                       GX_CLAMP, GX_CLAMP, GX_FALSE, GX_TLUT0);
        break;
    }
    default:
        GXInitTexObj(&tex, d->image_ptr, d->width, d->height, d->format, GX_CLAMP, GX_CLAMP,
                     GX_FALSE);
        break;
    }
    GXInitTexObjLOD(&tex, GX_LINEAR, GX_LINEAR, 0, 0, 0, GX_FALSE, GX_FALSE, GX_ANISO_1);
    GXLoadTexObj(&tex, GX_TEXMAP0);
    set_mode(MODE_IMAGE);
    GXSetTevColor(GX_TEVREG0, (GXColor) { tint.r, tint.g, tint.b, tint.a });
    quad(x, y, x + w, y + h, 0, 0, 1, 1, 1);
}

/* ---- The event --------------------------------------------------------------- */

static void begin(void)
{
    const AuroraWindowSize size = aurora_get_window_size();
    float aspect = size.fb_height != 0 ? (float) size.fb_width / (float) size.fb_height : 0;
    if (!(aspect > 4.0f / 3.0f)) {
        aspect = 4.0f / 3.0f;
    }
    hud.left = 320.0f - 240.0f * aspect;
    hud.right = 320.0f + 240.0f * aspect;

    Mtx44 proj;
    MTXOrtho(proj, 0.0f, 480.0f, hud.left, hud.right, 0.0f, 2.0f);
    GXSetProjection(proj, GX_ORTHOGRAPHIC);
    GXSetViewport(0.0f, 0.0f, 640.0f, 480.0f, 0.0f, 1.0f);
    GXSetScissor(0, 0, 640, 480);
    Mtx m;
    MTXIdentity(m);
    m[2][3] = -1.0f;
    GXLoadPosMtxImm(m, GX_PNMTX0);
    GXSetCurrentMtx(GX_PNMTX0);
    GXSetZMode(GX_FALSE, GX_ALWAYS, GX_FALSE);
    GXSetCullMode(GX_CULL_NONE);
    GXSetNumChans(0);
    GXSetNumTevStages(1);
    GXSetBlendMode(GX_BM_BLEND, GX_BL_SRCALPHA, GX_BL_INVSRCALPHA, GX_LO_CLEAR);
    GXSetAlphaCompare(GX_ALWAYS, 0, GX_AOP_AND, GX_ALWAYS, 0);
    GXSetColorUpdate(GX_ENABLE);
    GXSetAlphaUpdate(GX_DISABLE);
    GXSetNumIndStages(0);
    GXSetTevDirect(GX_TEVSTAGE0);
    GXSetFog(GX_FOG_NONE, 0, 0, 0, 0, (GXColor) { 0, 0, 0, 0 });
    g_mode = MODE_NONE;
    hud.active = 1;
}

static void end(void)
{
    hud.active = 0;
    GXSetScissor(0, 0, 640, 480);
    HSD_StateInvalidate(-1);
}

/* The stage select's pages (mnstagesel.c): its page line, under the bottom
 * row of icons */
static int sss_page, sss_pages;

void host_sss_pages(int page, int pages)
{
    sss_page = page;
    sss_pages = pages;
}

static void sss_page_line(void)
{
    if (sss_pages <= 1) {
        return;
    }
    char line[32];
    snprintf(line, sizeof line, "L   %d/%d   R", sss_page + 1, sss_pages);
    tgg_draw_text(455.0f, 361.0f, 16.0f, (tgg_color) { 255, 255, 255, 230 }, TGG_ALIGN_CENTER, line);
}

/* A script that didn't reload (tgg mod dev): why, over everything, until it does */
static void dev_error(void)
{
    const char* error = host_scripts_dev_error();
    if (error == NULL) {
        return;
    }
    const tgg_rect b = tgg_draw_bounds();
    char line[160];
    tgg_draw_text_fit(line, (int) sizeof line, 16.0f, b.w - 24.0f, error);
    tgg_draw_rect(b.x, b.y, b.w, 28.0f, (tgg_color) { 120, 20, 20, 230 });
    tgg_draw_text(b.x + 12.0f, b.y + 6.0f, 16.0f, (tgg_color) { 255, 235, 235, 255 }, TGG_ALIGN_LEFT, line);
}

/* A mode that stopped (host_session_stop_mode): why, along the bottom, for a while */
static void session_note(void)
{
    const char* note = host_session_note();
    if (note == NULL) {
        return;
    }
    const tgg_rect b = tgg_draw_bounds();
    char line[160];
    tgg_draw_text_fit(line, (int) sizeof line, 16.0f, b.w - 24.0f, note);
    tgg_draw_rect(b.x, b.y + b.h - 28.0f, b.w, 28.0f, (tgg_color) { 20, 20, 30, 220 });
    tgg_draw_text(b.x + 12.0f, b.y + b.h - 22.0f, 16.0f, (tgg_color) { 255, 255, 255, 255 }, TGG_ALIGN_LEFT, line);
}

void host_hud_draw(void)
{
    if (trace_file() != NULL) {
        fputs("--\n", trace_file());
        fflush(trace_file()); /* the game can end without closing it */
    }
    begin();
    host_screens_draw();
    sss_page_line();
    tgg_emit_hud_draw();
    dev_error();
    session_note();
    /* A character select's panels: each one's name strip, as the select lays
     * them out (the four doors 141 apart) */
    for (int port = 0; port < 4; port++) {
        if (host_css_panel_open(port)) {
            const tgg_panel panel = {.port = port, .x = 60.0f + 141.0f * (float) port, .y = 393.0f, .w = 97.0f, .h = 19.0f};
            tgg_emit_character_select_panel_draw(&panel);
        }
    }
    end();
}

void tgg_sound_play(int sound, float volume, float pan)
{
    host_audio_play(sound, volume, pan);
}
