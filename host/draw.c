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
#ifndef TGG_GFX_OWN
/* ---- GX state --------------------------------------------------------------- */

enum { MODE_NONE, MODE_COLOR, MODE_GLYPH, MODE_IMAGE };
static int g_mode;
#endif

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

#ifndef TGG_GFX_OWN
/* Rectangles and shapes: triangles with a color at each corner, kept here and
 * drawn together, so a run of shapes is one draw. Anything else that draws
 * (text, an image, a clip, the frame's end) draws them first, so what's on
 * screen keeps the order of the calls. */
typedef struct {
    float x, y;
    tgg_color color;
} batch_vertex;
#define BATCH_VERTICES 65532 /* the most one GXBegin takes, in whole triangles */
static batch_vertex batch[BATCH_VERTICES];
static int n_batch;

static void flush(void)
{
    if (n_batch == 0) {
        return;
    }
    GXBegin(GX_TRIANGLES, GX_VTXFMT0, (u16) n_batch);
    for (int i = 0; i < n_batch; i++) {
        GXPosition3f32(batch[i].x, batch[i].y, 0.0f);
        GXColor4u8(batch[i].color.r, batch[i].color.g, batch[i].color.b, batch[i].color.a);
    }
    GXEnd();
    n_batch = 0;
}

static void set_mode(int mode)
{
    if (g_mode == mode) {
        return;
    }
    flush();
    g_mode = mode;
    GXClearVtxDesc();
    GXSetVtxAttrFmt(GX_VTXFMT0, GX_VA_POS, GX_POS_XYZ, GX_F32, 0);
    GXSetVtxDesc(GX_VA_POS, GX_DIRECT);
    if (mode == MODE_COLOR) {
        GXSetVtxAttrFmt(GX_VTXFMT0, GX_VA_CLR0, GX_CLR_RGBA, GX_RGBA8, 0);
        GXSetVtxDesc(GX_VA_CLR0, GX_DIRECT);
        GXSetNumChans(1);
        GXSetChanCtrl(GX_COLOR0A0, GX_DISABLE, GX_SRC_REG, GX_SRC_VTX, GX_LIGHT_NULL, GX_DF_NONE,
                      GX_AF_NONE);
        GXSetNumTexGens(0);
        GXSetTevOrder(GX_TEVSTAGE0, GX_TEXCOORD_NULL, GX_TEXMAP_NULL, GX_COLOR0A0);
        GXSetTevColorIn(GX_TEVSTAGE0, GX_CC_ZERO, GX_CC_ZERO, GX_CC_ZERO, GX_CC_RASC);
        GXSetTevAlphaIn(GX_TEVSTAGE0, GX_CA_ZERO, GX_CA_ZERO, GX_CA_ZERO, GX_CA_RASA);
    } else {
        GXSetNumChans(0);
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
#endif /* !TGG_GFX_OWN */

tgg_rect tgg_draw_bounds(void)
{
    if (!hud.active) {
#ifdef TGG_GFX_OWN
        float left = 0.0f, right = 640.0f;
        tgg_gfx_ui2d_bounds(&left, &right);
        return (tgg_rect) { left, 0, right - left, 480 };
#else
        /* Outside hud_draw: the window as it is now */
        const AuroraWindowSize size = aurora_get_window_size();
        float aspect = size.fb_height != 0 ? (float) size.fb_width / (float) size.fb_height : 0;
        if (!(aspect > 4.0f / 3.0f)) {
            aspect = 4.0f / 3.0f;
        }
        const float half = 240.0f * aspect;
        return (tgg_rect) { 320.0f - half, 0, 2 * half, 480 };
#endif
    }
    return (tgg_rect) { hud.left, 0, hud.right - hud.left, 480 };
}

void tgg_draw_clip(const tgg_rect* r)
{
    if (outside("tgg_draw_clip")) {
        return;
    }
#ifdef TGG_GFX_OWN
    if (r == NULL) {
        tgg_gfx_ui2d_clip(false, 0, 0, 0, 0);
    } else {
        tgg_gfx_ui2d_clip(true, r->x, r->y, r->w, r->h);
    }
    return;
#else
    flush();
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
#endif
}

/* A stage point on the screen, in drawing's coordinates (see
 * tgg_draw_world_to_screen); 0 when there's no match camera to say. `in_view`,
 * when not NULL, gets whether the camera shows it. */
static int project(float x, float y, float* sx, float* sy, int* in_view)
{
    *sx = *sy = 0;
    if (in_view != NULL) {
        *in_view = 0;
    }
    /* The game's projection refuses points past 50000 */
    if (!tgg_in_match() || !(x > -50000.0f && x < 50000.0f && y > -50000.0f && y < 50000.0f)) {
        return 0;
    }
    HSD_GObj* camera = Camera_80030A50();
    HSD_CObj* cobj = camera != NULL ? GET_COBJ(camera) : NULL;
    const Vec3 world = { x, y, 0 };
    Vec3 screen;
    if (cobj == NULL || lbVector_WorldToScreen(cobj, &world, &screen, 1) == NULL ||
        screen.x != screen.x || screen.y != screen.y)
    {
        return 0;
    }
    if (in_view != NULL) {
        *in_view = screen.x >= 0 && screen.x < 640 && screen.y >= 0 && screen.y < 480;
    }
#ifdef TGG_GFX_OWN
    /* Both 4:3 pillarboxed and true widescreen keep 4:3 world units centered on [0, 640]. */
    *sx = host_clamp(screen.x, 100000.0f);
    *sy = host_clamp(screen.y, 100000.0f);
#else
    /* The game's 640 columns fill the window, which drawing widens past 640
     * when it's wider than 4:3 */
    const tgg_rect b = tgg_draw_bounds();
    *sx = host_clamp(b.x + screen.x * b.w / 640.0f, 100000.0f);
    *sy = host_clamp(screen.y, 100000.0f);
#endif
    return 1;
}

int tgg_draw_world_to_screen(float x, float y, float* sx, float* sy)
{
    float px, py;
    int in_view;
    project(x, y, &px, &py, &in_view);
    if (sx != NULL) {
        *sx = px;
    }
    if (sy != NULL) {
        *sy = py;
    }
    return in_view;
}

/* ---- Shapes ------------------------------------------------------------------ */

/* How many shapes (rectangles included) each mod has drawn this frame: past
 * TGG_DRAW_MAX_SHAPES a mod's shapes are dropped, and a script's call is an error */
/* The mod whose event subscriber is running (mods/src/events.c), or -1 */
int tgg_event_mod(void);
#define SHAPE_MODS 1024
static struct {
    unsigned frame;
    int n;
    int told;
} shape_count[SHAPE_MODS];
static unsigned shape_frame = 1;

/* The mod drawing now: the one whose event subscriber runs, or whose screen
 * draws; -1 for the port's own drawing, which has no cap */
static int drawing_mod(void)
{
    const int mod = tgg_event_mod();
    return mod >= 0 ? mod : host_screen_drawing_mod();
}

int host_draw_shapes_left(void)
{
    const int mod = drawing_mod();
    if (mod < 0) {
        return TGG_DRAW_MAX_SHAPES;
    }
    const int i = mod < SHAPE_MODS ? mod : SHAPE_MODS - 1;
    return shape_count[i].frame != shape_frame ? TGG_DRAW_MAX_SHAPES : TGG_DRAW_MAX_SHAPES - shape_count[i].n;
}

/* Counts one shape for the mod drawing, or says no (once in the log) */
static int take_shape(const char* what)
{
    if (outside(what)) {
        return 0;
    }
    const int mod = drawing_mod();
    if (mod < 0) {
        return 1;
    }
    const int i = mod < SHAPE_MODS ? mod : SHAPE_MODS - 1;
    if (shape_count[i].frame != shape_frame) {
        shape_count[i].frame = shape_frame;
        shape_count[i].n = 0;
    }
    if (shape_count[i].n >= TGG_DRAW_MAX_SHAPES) {
        if (!shape_count[i].told) {
            shape_count[i].told = 1;
            fprintf(stderr, "draw: %s drew more than %d shapes in a frame, so the rest aren't drawn\n",
                    tgg_mods_id(mod), TGG_DRAW_MAX_SHAPES);
        }
        return 0;
    }
    shape_count[i].n++;
    return 1;
}

static int is_finite(float v)
{
    return v == v && v - v == 0;
}

/* A coordinate as drawn: far past any screen is as good as infinity */
static float coord(float v)
{
    return host_clamp(v, 100000.0f);
}

static void tri(float x0, float y0, float x1, float y1, float x2, float y2, tgg_color c)
{
#ifdef TGG_GFX_OWN
    tgg_gfx_ui2d_tri(coord(x0), coord(y0), coord(x1), coord(y1), coord(x2), coord(y2),
                     c.r, c.g, c.b, c.a);
#else
    if (n_batch + 3 > BATCH_VERTICES) {
        flush();
    }
    batch[n_batch++] = (batch_vertex) { coord(x0), coord(y0), c };
    batch[n_batch++] = (batch_vertex) { coord(x1), coord(y1), c };
    batch[n_batch++] = (batch_vertex) { coord(x2), coord(y2), c };
#endif
}

static void fill_quad(float x0, float y0, float x1, float y1, float x2, float y2, float x3,
                      float y3, tgg_color c)
{
    tri(x0, y0, x1, y1, x2, y2, c);
    tri(x0, y0, x2, y2, x3, y3, c);
}

static void trace_floats(const char* what, const float* v, int n, tgg_color color)
{
    FILE* trace = trace_file();
    if (trace != NULL) {
        fputs(what, trace);
        for (int i = 0; i < n; i++) {
            fprintf(trace, " %a", v[i]);
        }
        trace_color(trace, color);
        fputc('\n', trace);
    }
}

/* Whether every value is a number: a shape with NaN or infinity isn't drawn */
static int all_finite(const float* v, int n)
{
    for (int i = 0; i < n; i++) {
        if (!is_finite(v[i])) {
            return 0;
        }
    }
    return 1;
}

/* Starts a shape: counted, traced, and its values checked */
static int shape(const char* what, const char* name, const float* v, int n, tgg_color color)
{
    if (!take_shape(what)) {
        return 0;
    }
    trace_floats(name, v, n, color);
    if (!all_finite(v, n)) {
        return 0;
    }
#ifndef TGG_GFX_OWN
    set_mode(MODE_COLOR);
#endif
    return 1;
}

void tgg_draw_rect(float x, float y, float w, float h, tgg_color color)
{
    const float v[] = { x, y, w, h };
    if (!(w > 0 && h > 0) || !shape("tgg_draw_rect", "rect", v, 4, color)) {
        return;
    }
    fill_quad(x, y, x + w, y, x + w, y + h, x, y + h, color);
}

void tgg_draw_rect_outline(float x, float y, float w, float h, float width, tgg_color color)
{
    const float v[] = { x, y, w, h, width };
    if (!(w > 0 && h > 0 && width > 0) ||
        !shape("tgg_draw_rect_outline", "rect_outline", v, 5, color))
    {
        return;
    }
    /* Inside the rectangle, four pieces that don't overlap */
    const float t = width;
    if (2 * t >= w || 2 * t >= h) {
        fill_quad(x, y, x + w, y, x + w, y + h, x, y + h, color);
        return;
    }
    fill_quad(x, y, x + w, y, x + w, y + t, x, y + t, color);
    fill_quad(x, y + h - t, x + w, y + h - t, x + w, y + h, x, y + h, color);
    fill_quad(x, y + t, x + t, y + t, x + t, y + h - t, x, y + h - t, color);
    fill_quad(x + w - t, y + t, x + w, y + t, x + w, y + h - t, x + w - t, y + h - t, color);
}

static void line(float x0, float y0, float x1, float y1, float width, tgg_color color)
{
    x0 = coord(x0), y0 = coord(y0), x1 = coord(x1), y1 = coord(y1);
    const float dx = x1 - x0, dy = y1 - y0;
    const float len = sqrtf(dx * dx + dy * dy);
    if (!(len > 0)) {
        return;
    }
    const float half = (width < 100000.0f ? width : 100000.0f) / 2;
    const float nx = -dy / len * half, ny = dx / len * half;
    fill_quad(x0 + nx, y0 + ny, x1 + nx, y1 + ny, x1 - nx, y1 - ny, x0 - nx, y0 - ny, color);
}

void tgg_draw_line(float x0, float y0, float x1, float y1, float width, tgg_color color)
{
    const float v[] = { x0, y0, x1, y1, width };
    if (!(width > 0) || !shape("tgg_draw_line", "line", v, 5, color)) {
        return;
    }
    line(x0, y0, x1, y1, width, color);
}

void tgg_draw_triangle(float x0, float y0, float x1, float y1, float x2, float y2, tgg_color color)
{
    const float v[] = { x0, y0, x1, y1, x2, y2 };
    if (!shape("tgg_draw_triangle", "triangle", v, 6, color)) {
        return;
    }
    tri(x0, y0, x1, y1, x2, y2, color);
}

/* A polygon's points, as given: TGG_DRAW_MAX_POINTS at most, 3 at least */
static int points_ok(const char* what, const float* points, int count)
{
    if (points != NULL && count >= 3 && count <= TGG_DRAW_MAX_POINTS) {
        return 1;
    }
    if (hud.active) {
        static int told;
        if (!told) {
            told = 1;
            fprintf(stderr, "draw: %s takes 3 to %d points, not %d\n", what, TGG_DRAW_MAX_POINTS,
                    points != NULL ? count : 0);
        }
    }
    return 0;
}

void tgg_draw_polygon(const float* points, int count, tgg_color color)
{
    if (!points_ok("tgg_draw_polygon", points, count) ||
        !shape("tgg_draw_polygon", "polygon", points, 2 * count, color))
    {
        return;
    }
    for (int i = 1; i + 1 < count; i++) {
        tri(points[0], points[1], points[2 * i], points[2 * i + 1], points[2 * i + 2],
            points[2 * i + 3], color);
    }
}

/* A closed path's outline, `width` across and centered on the path, with
 * mitered corners (a sharp one reaches at most twice the width out) */
static void outline(const float* p, int count, float width, tgg_color color)
{
    float outer[2 * TGG_DRAW_MAX_POINTS], inner[2 * TGG_DRAW_MAX_POINTS];
    float pts[2 * TGG_DRAW_MAX_POINTS];
    int n = 0;
    /* Points equal to the one before have no direction: left out */
    for (int i = 0; i < count; i++) {
        const float x = coord(p[2 * i]), y = coord(p[2 * i + 1]);
        if (n == 0 || x != pts[2 * n - 2] || y != pts[2 * n - 1]) {
            pts[2 * n] = x;
            pts[2 * n + 1] = y;
            n++;
        }
    }
    if (n > 1 && pts[0] == pts[2 * n - 2] && pts[1] == pts[2 * n - 1]) {
        n--;
    }
    if (n < 2) {
        return;
    }
    const float half = (width < 100000.0f ? width : 100000.0f) / 2;
    for (int i = 0; i < n; i++) {
        const int a = (i + n - 1) % n, b = (i + 1) % n;
        float ex0 = pts[2 * i] - pts[2 * a], ey0 = pts[2 * i + 1] - pts[2 * a + 1];
        float ex1 = pts[2 * b] - pts[2 * i], ey1 = pts[2 * b + 1] - pts[2 * i + 1];
        const float l0 = sqrtf(ex0 * ex0 + ey0 * ey0), l1 = sqrtf(ex1 * ex1 + ey1 * ey1);
        ex0 /= l0, ey0 /= l0, ex1 /= l1, ey1 /= l1;
        /* Each edge's normal, and the corner's direction between them */
        const float nx0 = -ey0, ny0 = ex0, nx1 = -ey1, ny1 = ex1;
        float mx = nx0 + nx1, my = ny0 + ny1;
        const float ml = sqrtf(mx * mx + my * my);
        if (ml > 1e-4f) {
            mx /= ml, my /= ml;
        } else {
            mx = nx1, my = ny1; /* the path turns back on itself */
        }
        float d = mx * nx1 + my * ny1;
        d = d > 0.25f ? d : 0.25f;
        outer[2 * i] = pts[2 * i] + mx * half / d;
        outer[2 * i + 1] = pts[2 * i + 1] + my * half / d;
        inner[2 * i] = pts[2 * i] - mx * half / d;
        inner[2 * i + 1] = pts[2 * i + 1] - my * half / d;
    }
    for (int i = 0; i < n; i++) {
        const int j = (i + 1) % n;
        fill_quad(outer[2 * i], outer[2 * i + 1], outer[2 * j], outer[2 * j + 1], inner[2 * j],
                  inner[2 * j + 1], inner[2 * i], inner[2 * i + 1], color);
    }
}

void tgg_draw_polygon_outline(const float* points, int count, float width, tgg_color color)
{
    if (!points_ok("tgg_draw_polygon_outline", points, count) || !(width > 0)) {
        return;
    }
    float v[2 * TGG_DRAW_MAX_POINTS + 1];
    memcpy(v, points, sizeof(float) * 2 * (size_t) count);
    v[2 * count] = width;
    if (!shape("tgg_draw_polygon_outline", "polygon_outline", v, 2 * count + 1, color)) {
        return;
    }
    outline(points, count, width, color);
}

#ifndef TGG_GFX_OWN
/* Enough sides for a circle to look round at its size */
static int circle_sides(float radius)
{
    const int n = (int) (radius / 2) + 16;
    return n < 96 ? n : 96;
}

/* The corners of a circle with n sides around (0, 0), radius 1, the last
 * equal to the first: turned one step at a time, without a sine each */
static void circle_corners(int n, float* c, float* s)
{
    const double step = 6.283185307179586 / n, cd = cos(step), sd = sin(step);
    double x = 1, y = 0;
    for (int i = 0; i < n; i++) {
        c[i] = (float) x, s[i] = (float) y;
        const double nx = x * cd - y * sd;
        y = y * cd + x * sd, x = nx;
    }
    c[n] = 1, s[n] = 0;
}
#endif

void tgg_draw_circle(float x, float y, float radius, tgg_color color)
{
    const float v[] = { x, y, radius };
    if (!(radius > 0) || !shape("tgg_draw_circle", "circle", v, 3, color)) {
        return;
    }
    x = coord(x), y = coord(y), radius = coord(radius);
#ifdef TGG_GFX_OWN
    tgg_gfx_ui2d_circle(x, y, radius, color.r, color.g, color.b, color.a);
#else
    const int n = circle_sides(radius);
    float c[97], s[97];
    circle_corners(n, c, s);
    for (int i = 0; i < n; i++) {
        tri(x, y, x + radius * c[i], y + radius * s[i], x + radius * c[i + 1],
            y + radius * s[i + 1], color);
    }
#endif
}

void tgg_draw_circle_outline(float x, float y, float radius, float width, tgg_color color)
{
    const float v[] = { x, y, radius, width };
    if (!(radius > 0 && width > 0) ||
        !shape("tgg_draw_circle_outline", "circle_outline", v, 4, color))
    {
        return;
    }
    x = coord(x), y = coord(y), radius = coord(radius), width = coord(width);
#ifdef TGG_GFX_OWN
    tgg_gfx_ui2d_circle_outline(x, y, radius, width, color.r, color.g, color.b, color.a);
#else
    /* Centered on the circle */
    const float r0 = radius > width / 2 ? radius - width / 2 : 0, r1 = radius + width / 2;
    const int n = circle_sides(r1);
    float c[97], s[97];
    circle_corners(n, c, s);
    for (int i = 0; i < n; i++) {
        fill_quad(x + r1 * c[i], y + r1 * s[i], x + r1 * c[i + 1], y + r1 * s[i + 1],
                  x + r0 * c[i + 1], y + r0 * s[i + 1], x + r0 * c[i], y + r0 * s[i], color);
    }
#endif
}

void tgg_draw_world_line(float x0, float y0, float x1, float y1, float width, tgg_color color)
{
    const float v[] = { x0, y0, x1, y1, width };
    float a[2], b[2];
    if (!(width > 0) || !shape("tgg_draw_world_line", "world_line", v, 5, color) ||
        !project(x0, y0, &a[0], &a[1], NULL) || !project(x1, y1, &b[0], &b[1], NULL))
    {
        return;
    }
    line(a[0], a[1], b[0], b[1], width, color);
}

void tgg_draw_world_box(float x0, float y0, float x1, float y1, float width, tgg_color color)
{
    const float v[] = { x0, y0, x1, y1, width };
    float p[8];
    if (!(width > 0) || !shape("tgg_draw_world_box", "world_box", v, 5, color) ||
        !project(x0, y0, &p[0], &p[1], NULL) || !project(x1, y0, &p[2], &p[3], NULL) ||
        !project(x1, y1, &p[4], &p[5], NULL) || !project(x0, y1, &p[6], &p[7], NULL))
    {
        return;
    }
    outline(p, 4, width, color);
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
#ifdef TGG_GFX_OWN
    for (const u8* p = (const u8*) text; *p != '\0'; p++) {
        float left, advance;
        const int g = glyph_metrics(*p, &left, &advance);
        if (g >= 0 && *p != ' ') {
            const float gx = pen - left * s;
            tgg_gfx_ui2d_glyph(g, HSD_SisLib_FontAtlas, 287, gx, y, 32.0f * s, 32.0f * s,
                               color.r, color.g, color.b, color.a);
        }
        pen += advance * s;
    }
#else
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
#endif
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
#ifdef TGG_GFX_OWN
    const int paletted = d->format == GX_TF_C4 || d->format == GX_TF_C8 || d->format == GX_TF_C14X2;
    if (paletted && image->tlut == NULL) {
        return;
    }
    tgg_gfx_ui2d_image(d->image_ptr, d->width, d->height, d->format,
                       paletted ? image->tlut->lut : NULL,
                       paletted ? image->tlut->fmt : 0,
                       paletted ? image->tlut->n_entries : 0,
                       x, y, w, h, tint.r, tint.g, tint.b, tint.a);
#else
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
#endif
}

/* ---- The event --------------------------------------------------------------- */

static void begin(void)
{
#ifdef TGG_GFX_OWN
    tgg_gfx_ui2d_begin(&hud.left, &hud.right);
    shape_frame++;
    hud.active = 1;
#else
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
    GXSetTevSwapMode(GX_TEVSTAGE0, GX_TEV_SWAP0, GX_TEV_SWAP0);
    GXSetTevSwapModeTable(GX_TEV_SWAP0, GX_CH_RED, GX_CH_GREEN, GX_CH_BLUE, GX_CH_ALPHA);
    GXEnableTexOffsets(GX_TEXCOORD0, GX_FALSE, GX_FALSE);
    GXSetTexCoordScaleManually(GX_TEXCOORD0, GX_FALSE, 0, 0);
    GXSetZTexture(GX_ZT_DISABLE, GX_TF_Z8, 0);
    GXSetFog(GX_FOG_NONE, 0, 0, 0, 0, (GXColor) { 0, 0, 0, 0 });
    g_mode = MODE_NONE;
    shape_frame++;
    hud.active = 1;
#endif
}

static void end(void)
{
#ifdef TGG_GFX_OWN
    tgg_gfx_ui2d_end();
    hud.active = 0;
#else
    flush();
    hud.active = 0;
    GXSetScissor(0, 0, 640, 480);
    HSD_StateInvalidate(-1);
#endif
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

/* Presentation-only fighter model tints (ftmaterial.c), keyed by fighter handle
 * (port * 2 + follower). Cleared right after the 3D scene finishes drawing, at
 * the start of host_hud_draw, so tints set during hud_draw or frame apply to
 * the next frame's scene without touching simulation state. */
static tgg_color fighter_tints[12];

static void blend_tint(tgg_color* dst, tgg_color src)
{
    if (src.a == 0) {
        return;
    }
    if (dst->a == 0 || src.a == 255) {
        *dst = src;
        return;
    }
    const uint32_t sa = src.a;
    const uint32_t da = ((uint32_t) dst->a * (255u - sa)) / 255u;
    const uint32_t oa = sa + da;
    if (oa == 0) {
        *dst = (tgg_color) { 0, 0, 0, 0 };
        return;
    }
    dst->r = (uint8_t) ((src.r * sa + dst->r * da) / oa);
    dst->g = (uint8_t) ((src.g * sa + dst->g * da) / oa);
    dst->b = (uint8_t) ((src.b * sa + dst->b * da) / oa);
    dst->a = (uint8_t) (oa > 255u ? 255u : oa);
}

void tgg_draw_fighter_tint(tgg_fighter fighter, tgg_color color)
{
    if (host_in_logic_frame || fighter < 0 || fighter >= 12 || color.a == 0) {
        return;
    }
    blend_tint(&fighter_tints[fighter], color);
    FILE* trace = hud.active ? trace_file() : NULL;
    if (trace != NULL) {
        fprintf(trace, "fighter_tint %d %u %u %u %u\n", (int) fighter, color.r, color.g, color.b,
                color.a);
    }
}

int host_fighter_tint(int slot, uint8_t* r, uint8_t* g, uint8_t* b, uint8_t* a, int has_color)
{
    if (slot < 0 || slot >= 12 || fighter_tints[slot].a == 0) {
        return 0;
    }
    const tgg_color t = fighter_tints[slot];
    if (!has_color) {
        *r = t.r;
        *g = t.g;
        *b = t.b;
        *a = t.a;
        return 1;
    }
    tgg_color base = { *r, *g, *b, *a };
    blend_tint(&base, t);
    *r = base.r;
    *g = base.g;
    *b = base.b;
    *a = base.a;
    return 1;
}

void host_hud_draw(void)
{
    /* The 3D scene just finished using this frame's fighter tints; clear them
     * before screens and hud_draw set tints for the next scene. */
    memset(fighter_tints, 0, sizeof fighter_tints);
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
