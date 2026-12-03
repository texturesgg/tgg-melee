/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * The fighter and stage registries.
 *
 * Vanilla stays in the game's own tables. Mods add fighters after it, numbered
 * from 0x22 in load order (0x21 stays "none"), and each added fighter has a
 * base: its rows in every per-fighter table start as a copy of its base's, and
 * FT_CODE (kind_table.h) answers "who does this behave as" with the vanilla
 * fighter at the bottom of its chain of bases.
 *
 *   host_registry_resolve  after the load order, before any mod code loads:
 *                          numbers, bases and attributes, refusing a mod
 *                          whose fighters don't make sense
 *   host_registry_build    before the first scene: the longer tables, each
 *                          added row its base's, then frozen
 *
 * With no added fighters nothing is built: the game reads its own tables.
 *
 * The self-check, `tgg-melee --registry-check` (a ctest): with no mods, every
 * table the registries can lengthen still points at the game's own array,
 * every count is the game's, and every FT_CODE, GR_CODE and ST_CODE is the
 * identity.
 */
#include <melee/ft/forward.h>
#include <melee/kind_table.h>
#include <sysdolphin/baselib/tobj.h>

#include <png.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "host.h"
/* The port's own code: the API's declarations, without a mod's records */
#define TGG_RUNTIME 1
#include "tgg/content.h"
#include "tgg/mod.h"
#include "tgg_mods.h"

/* ftdata.c, ftkirby.c, ftchangeparam.c */
const KindTable* ftData_KindTables(int* n);
const KindTable* ftKb_KindTables(int* n);
void ftData_KindAdded(int kind, void* (*alloc)(size_t));
int pc_attribute_offset_of(int attr);
extern int ftKind_count;
extern const unsigned char* ftKind_codes;
/* player.c, gm_1601.c, lbaudio_ax.c: the character tables */
const KindTable* Player_CharTables(int* n);
const KindTable* gm_CharTables(int* n);
const KindTable* lbAudioAx_CharTables(int* n);
void gm_CharSetName(int ckind, char* sjis);
extern int chKind_count;
extern const unsigned char* chKind_codes;
/* ground.c, stage.c, mplib.c, lbaudio_ax.c: the stage tables */
const KindTable* Ground_KindTables(int* n);
const KindTable* Stage_KindTables(int* n);
const KindTable* mpLib_KindTables(int* n);
const KindTable* lbAudioAx_KindTables(int* n);

/* A row of ftMapping_list (player.c): a character's fighter, its partner or
 * other form, and whether it transforms */
typedef struct ftMapping_row {
    signed char internal_id;
    signed char extra_internal_id;
    signed char has_transformation;
} ftMapping_row;

/* Vanilla fighters by kind, as content ids: "melee/<name>" */
static const char* const vanilla_names[Ft_Kind_Max] = {
    "mario",      "fox",          "captain-falcon",  "donkey-kong",    "kirby",
    "bowser",     "link",         "sheik",           "ness",           "peach",
    "popo",       "nana",         "pikachu",         "samus",          "yoshi",
    "jigglypuff", "mewtwo",       "luigi",           "marth",          "zelda",
    "young-link", "dr-mario",     "falco",           "pichu",          "game-and-watch",
    "ganondorf",  "roy",          "master-hand",     "crazy-hand",     "wireframe-male",
    "wireframe-female", "giga-bowser", "sandbag",
};

/* Fighter kinds are an s8 where the game makes a fighter (plAllocInfo) */
#define ADDED_MAX (127 - (Ft_Kind_Max + 1))

typedef struct Added {
    char id[200]; /* "<mod id>/<fighter id>" */
    int mod;
    const tgg_mods_fighter* rec;
    int base;     /* a fighter kind, vanilla or added */
    int code;     /* the vanilla fighter at the bottom of the chain */
    int ccode;    /* the vanilla character it plays as */
    /* The record's attributes, resolved: where each is in ftCo_DatAttrs */
    int field[TGG_FIGHTER_ATTRS_MAX];
    /* Its art as game textures, by CH_ART_*: NULL keeps the base's */
    HSD_ImageDesc* art[TGG_FIGHTER_ART_COUNT];
} Added;

static Added added[ADDED_MAX];
static int n_added;
static int built;

static void load_all_art(void);

static int kind_of_added(int i)
{
    return Ft_Kind_Max + 1 + i;
}

/* The kind a content id names, or -1 */
static int find_fighter(const char* id)
{
    if (strncmp(id, "melee/", 6) == 0) {
        for (int k = 0; k < Ft_Kind_Max; k++) {
            if (strcmp(id + 6, vanilla_names[k]) == 0) {
                return k;
            }
        }
        return -1;
    }
    for (int i = 0; i < n_added; i++) {
        if (strcmp(added[i].id, id) == 0) {
            return kind_of_added(i);
        }
    }
    return -1;
}

/* A manifest fighter's "attributes" use tgg.attribute's names, in lower case
 * (TGG_ATTRIBUTE_, in order) */
static const char* const attribute_names[] = {
    "weight",     "gravity",    "fall_speed", "fast_fall_speed", "walk_speed",
    "dash_speed", "run_speed",  "traction",   "air_speed",       "air_friction",
    "jump_speed", "short_hop_speed", "air_jump_multiplier",
};

static int find_field(const char* name)
{
    for (int i = 0; i < (int) (sizeof attribute_names / sizeof attribute_names[0]); i++) {
        if (strcmp(attribute_names[i], name) == 0) {
            return pc_attribute_offset_of(i);
        }
    }
    return -1;
}

/* Checks that "<owner>/<item>" belongs to vanilla ("melee/"), `mod` itself,
 * or a mod `mod` depends on. Returns false and writes the missing owner id
 * into `owner_out` otherwise. */
static bool check_owner_dep(int mod, const char* ref, char* owner_out, size_t owner_cap)
{
    const char* slash = strchr(ref, '/');
    if (slash == NULL || strncmp(ref, "melee/", 6) == 0) {
        return true;
    }
    const size_t owner = (size_t) (slash - ref);
    const char* mod_id = tgg_mods_id(mod);
    if (mod_id != NULL && strlen(mod_id) == owner && strncmp(ref, mod_id, owner) == 0) {
        return true;
    }
    snprintf(owner_out, owner_cap, "%.*s", (int) owner, ref);
    return tgg_mods_depends_on(mod, owner_out);
}

/* Why the mod's fighters can't be added, or NULL; each one that can is */
static const char* add_mod_fighters(int mod, char* why, size_t cap)
{
    const tgg_mods_fighter* recs;
    const int n = tgg_mods_fighters(mod, &recs);
    const char* mod_id = tgg_mods_id(mod);
    const int first = n_added;
    for (int r = 0; r < n; r++) {
        const tgg_mods_fighter* f = &recs[r];
        if (n_added == ADDED_MAX) {
            snprintf(why, cap, "it adds a fighter past the %d the game has room for", ADDED_MAX);
            break;
        }
        Added* a = &added[n_added];
        memset(a, 0, sizeof *a);
        snprintf(a->id, sizeof a->id, "%s/%s", mod_id, f->id);
        if (find_fighter(a->id) >= 0) {
            snprintf(why, cap, "it adds the fighter %s twice", a->id);
            break;
        }
        /* A base is vanilla, this mod's own (declared earlier), or one in a
         * mod it depends on */
        char owner_id[132];
        if (!check_owner_dep(mod, f->base, owner_id, sizeof owner_id)) {
            snprintf(why, cap, "%s's base %s is in %s, which it doesn't depend on", a->id,
                     f->base, owner_id);
            break;
        }
        a->base = find_fighter(f->base);
        if (a->base < 0) {
            snprintf(why, cap, "%s's base %s isn't a fighter. Use one like \"melee/mario\", or one "
                     "added before it", a->id, f->base);
            break;
        }
        a->code = a->base < Ft_Kind_Max ? a->base : added[a->base - Ft_Kind_Max - 1].code;
        for (int i = 0; i < f->n_attrs; i++) {
            a->field[i] = find_field(f->attrs[i].name);
            if (a->field[i] < 0) {
                snprintf(why, cap, "%s's attribute %s isn't one there is. Use one like \"weight\" or "
                         "\"run_speed\"", a->id, f->attrs[i].name);
                break;
            }
        }
        if (why[0] != '\0') {
            break;
        }
        a->mod = mod;
        a->rec = f;
        n_added++;
    }
    if (why[0] != '\0') {
        n_added = first; /* none of the mod's */
        return why;
    }
    return NULL;
}

const char* ftData_CostumeFile(int kind, int costume);
int ftData_CostumeCount(int kind);
static int costume_count(int kind);

/* Why the mod's costumes can't be added, or NULL: each names a fighter there is
 * (a mod's makes that mod a dependency) and one of its costumes */
static const char* check_mod_costumes(int mod, char* why, size_t cap)
{
    const tgg_mods_costume* recs;
    const int n = tgg_mods_costumes(mod, &recs);
    for (int r = 0; r < n; r++) {
        const tgg_mods_costume* c = &recs[r];
        char owner_id[132];
        if (!check_owner_dep(mod, c->fighter, owner_id, sizeof owner_id)) {
            snprintf(why, cap, "its costume %s is for %s, in %s, which it doesn't depend on", c->id,
                     c->fighter, owner_id);
            return why;
        }
        const int kind = find_fighter(c->fighter);
        if (kind < 0) {
            snprintf(why, cap, "its costume %s is for %s, which isn't a fighter. Use one like \"melee/fox\"",
                     c->id, c->fighter);
            return why;
        }
        if (c->like >= costume_count(kind)) {
            snprintf(why, cap, "its costume %s is like %s's costume %d, and it has %d (0 is the first)",
                     c->id, c->fighter, c->like, costume_count(kind));
            return why;
        }
    }
    return NULL;
}

static const char* add_mod_stages(int mod, char* why, size_t cap);
/* Art ids for stages, at the top of a texture object's u16 (the fighters' and
 * costumes' count up from 1) */
#define STAGE_ART_FIRST 0xC000
_Static_assert(HOST_STAGE_ART_ICON == TGG_STAGE_ART_ICON &&
                   HOST_STAGE_ART_NAME == TGG_STAGE_ART_NAME,
               "the game's and the loader's stage art numbers");

void host_registry_resolve(void)
{
    const int* order;
    const int n = tgg_mods_order(&order);
    for (int i = 0; i < n; i++) {
        char why[300] = "";
        const int fighters = n_added;
        if (add_mod_fighters(order[i], why, sizeof why) != NULL ||
            check_mod_costumes(order[i], why, sizeof why) != NULL ||
            add_mod_stages(order[i], why, sizeof why) != NULL)
        {
            n_added = fighters; /* none of the mod's content */
            tgg_mods_refuse(order[i], why);
        }
    }
}

/* ---- Building the tables ---------------------------------------------------- */

/* The tables the game writes while it runs are simulation state: they're
 * built in one block, registered with the state saver */
static unsigned char* written_block;
static size_t written_used, written_cap;

static void* alloc_written(size_t n)
{
    n = (n + 15) & ~(size_t) 15;
    if (written_used + n > written_cap) {
        fprintf(stderr, "registry: the written tables outgrew their block\n");
        abort();
    }
    void* p = written_block + written_used;
    written_used += n;
    return p;
}

static void* alloc_constant(size_t n)
{
    void* p = calloc(1, n);
    if (p == NULL) {
        abort();
    }
    return p;
}

/* Lengthens a table to `count` rows: vanilla rows as they are, the rows between
 * the vanilla ones and the first added one (0x21, "none") empty, each added
 * row its base's (whose own row is already its base's, down to vanilla). A
 * table can be longer or shorter than its numbering (the results' 0x1B rows);
 * an added row whose base is past its end stays empty. */
static void grow(const KindTable* t, int count, const unsigned char* codes)
{
    const int vanilla = *t->count;
    unsigned char* rows = t->written ? alloc_written((size_t) count * t->row)
                                     : alloc_constant((size_t) count * t->row);
    memset(rows, 0, (size_t) count * t->row);
    memcpy(rows, t->vanilla, (size_t) vanilla * t->row);
    for (int k = Ft_Kind_Max + 1; k < count; k++) {
        if (codes[k] < vanilla) {
            memcpy(rows + (size_t) k * t->row,
                   (const unsigned char*) t->vanilla + (size_t) codes[k] * t->row, t->row);
        }
    }
    *t->table = rows;
    *t->count = count;
}

/* An added character's name in the game's text: Shift-JIS, full width, as the
 * game's own names are ("Ｆｏｘ"); what has no full-width form is left out */
static char* sjis_name(const char* name)
{
    char* out = alloc_constant(strlen(name) * 2 + 1);
    size_t n = 0;
    for (const unsigned char* p = (const unsigned char*) name; *p != '\0'; p++) {
        unsigned code = 0;
        if (*p >= 'A' && *p <= 'Z') {
            code = 0x8260 + (*p - 'A');
        } else if (*p >= 'a' && *p <= 'z') {
            code = 0x8281 + (*p - 'a');
        } else if (*p >= '0' && *p <= '9') {
            code = 0x824F + (*p - '0');
        } else if (*p == ' ') {
            code = 0x8140;
        } else if (*p == '.') {
            code = 0x8144;
        } else if (*p == '-') {
            code = 0x817C;
        } else if (*p == '&') {
            code = 0x8195;
        } else if (*p == '\'') {
            code = 0x8166;
        }
        if (code != 0) {
            out[n++] = (char) (code >> 8);
            out[n++] = (char) (code & 0xFF);
        }
    }
    out[n] = '\0';
    return out;
}

/* The vanilla character a vanilla fighter is (the first ftMapping_list row
 * that makes it: Popo is the Ice Climbers); Nana, who is no character on her
 * own, is the Ice Climbers too */
static int character_of(int fighter, const ftMapping_row* map)
{
    for (int ck = 0; ck < ChKind_Max; ck++) {
        if (map[ck].internal_id == fighter) {
            return ck;
        }
    }
    return fighter == Ft_Kind_Nana ? CKind_PopoNana : ChKind_None;
}

void host_registry_build(void)
{
    if (built) {
        return;
    }
    /* Drop fighters whose mod (or base's mod) was refused during tgg_mods_load() */
    int remap[ADDED_MAX];
    int kept = 0;
    for (int i = 0; i < n_added; i++) {
        remap[i] = -1;
        if (tgg_mods_refused(added[i].mod)) {
            continue;
        }
        int base = added[i].base;
        if (base > Ft_Kind_Max) {
            const int bi = base - (Ft_Kind_Max + 1);
            if (bi < 0 || bi >= i || remap[bi] < 0) {
                continue;
            }
            base = kind_of_added(remap[bi]);
        }
        if (kept != i) {
            added[kept] = added[i];
        }
        added[kept].base = base;
        remap[i] = kept++;
    }
    n_added = kept;
    if (n_added == 0) {
        return;
    }
    built = 1;
    const int count = Ft_Kind_Max + 1 + n_added;
    unsigned char* codes = alloc_constant((size_t) count);
    for (int k = 0; k < Ft_Kind_Max; k++) {
        codes[k] = (unsigned char) k;
    }
    codes[Ft_Kind_Max] = Ft_Kind_Max;
    for (int i = 0; i < n_added; i++) {
        codes[kind_of_added(i)] = (unsigned char) added[i].code;
    }

    int n_data, n_kirby;
    const KindTable* data = ftData_KindTables(&n_data);
    const KindTable* kirby = ftKb_KindTables(&n_kirby);
    written_cap = 0;
    for (int i = 0; i < n_data; i++) {
        if (data[i].written) {
            written_cap += ((size_t) count * data[i].row + 15) & ~(size_t) 15;
        }
    }
    /* Each added fighter's own costume list (ftData_KindAdded) */
    written_cap += (size_t) n_added * 1024;
    written_block = alloc_constant(written_cap);
    for (int i = 0; i < n_data; i++) {
        grow(&data[i], count, codes);
    }
    for (int i = 0; i < n_kirby; i++) {
        grow(&kirby[i], count, codes);
    }
    for (int i = 0; i < n_added; i++) {
        ftData_KindAdded(kind_of_added(i), alloc_written);
    }
    host_state_add_extra(written_block, written_cap);
    ftKind_codes = codes;
    ftKind_count = count;

    /* Characters: each added fighter is a character of the same number, its
     * rows in the character tables its base character's, its fighter its own */
    const KindTable* tables[3];
    int n_tables[3];
    tables[0] = Player_CharTables(&n_tables[0]);
    tables[1] = gm_CharTables(&n_tables[1]);
    tables[2] = lbAudioAx_CharTables(&n_tables[2]);
    const ftMapping_row* map = tables[0][0].vanilla; /* ftMapping_list */
    unsigned char* ccodes = alloc_constant((size_t) count);
    for (int k = 0; k <= ChKind_Max; k++) {
        ccodes[k] = (unsigned char) k;
    }
    for (int i = 0; i < n_added; i++) {
        added[i].ccode = character_of(added[i].code, map);
        ccodes[kind_of_added(i)] = (unsigned char) added[i].ccode;
    }
    for (int t = 0; t < 3; t++) {
        for (int i = 0; i < n_tables[t]; i++) {
            grow(&tables[t][i], count, ccodes);
        }
    }
    ftMapping_row* rows = *tables[0][0].table;
    for (int i = 0; i < n_added; i++) {
        const int k = kind_of_added(i);
        rows[k].internal_id = (signed char) k;
        gm_CharSetName(k, sjis_name(added[i].rec->name[0] != '\0' ? added[i].rec->name : added[i].rec->id));
    }
    chKind_codes = ccodes;
    chKind_count = count;
    for (int i = 0; i < n_added; i++) {
        printf("registry: fighter %s is %#x, behaving as melee/%s\n", added[i].id, kind_of_added(i),
               vanilla_names[added[i].code]);
    }
    load_all_art();
}

/* ---- Menu art --------------------------------------------------------------- */

_Static_assert(CH_ART_ICON == TGG_FIGHTER_ART_ICON && CH_ART_PORTRAIT == TGG_FIGHTER_ART_PORTRAIT &&
                   CH_ART_STOCK == TGG_FIGHTER_ART_STOCK &&
                   CH_ART_RESULT_NAME == TGG_FIGHTER_ART_RESULT_NAME,
               "the game's and the loader's art numbers");

/* A PNG as a game texture, outside the game's heaps, or NULL (and why) */
HSD_ImageDesc* host_png_image(const char* path)
{
    png_image png;
    memset(&png, 0, sizeof png);
    png.version = PNG_IMAGE_VERSION;
    if (!png_image_begin_read_from_file(&png, path)) {
        fprintf(stderr, "%s: %s\n", path, png.message);
        return NULL;
    }
    if (png.width == 0 || png.height == 0 || png.width > 1024 || png.height > 1024) {
        fprintf(stderr, "%s is %ux%u, but an image can be 1024 on a side at most\n", path, png.width,
                png.height);
        png_image_free(&png);
        return NULL;
    }
    png.format = PNG_FORMAT_RGBA;
    HSD_ImageDesc* d = calloc(1, sizeof *d);
    void* pixels = malloc(PNG_IMAGE_SIZE(png));
    if (d == NULL || pixels == NULL || !png_image_finish_read(&png, NULL, pixels, 0, NULL)) {
        fprintf(stderr, "%s: %s\n", path, png.message);
        png_image_free(&png);
        free(d);
        free(pixels);
        return NULL;
    }
    png_image_free(&png);
    /* The console's RGBA8: 4x4 tiles, each 16 alpha-red pairs then 16
     * green-blue pairs, the edges padded out to whole tiles */
    const u32 w = png.width, h = png.height, tw = (w + 3) / 4, th = (h + 3) / 4;
    u8* tiles = calloc((size_t) tw * th, 64);
    if (tiles == NULL) {
        free(d);
        free(pixels);
        return NULL;
    }
    const u8* rgba = pixels;
    for (u32 ty = 0; ty < th; ty++) {
        for (u32 tx = 0; tx < tw; tx++) {
            u8* t = tiles + ((size_t) ty * tw + tx) * 64;
            for (u32 k = 0; k < 16; k++) {
                const u32 x = tx * 4 + k % 4, y = ty * 4 + k / 4;
                if (x < w && y < h) {
                    const u8* p = rgba + ((size_t) y * w + x) * 4;
                    t[k * 2] = p[3];
                    t[k * 2 + 1] = p[0];
                    t[32 + k * 2] = p[1];
                    t[32 + k * 2 + 1] = p[2];
                }
            }
        }
    }
    free(pixels);
    d->image_ptr = (HSD_ImageData*) tiles;
    d->width = (u16) w;
    d->height = (u16) h;
    d->format = GX_TF_RGBA8;
    return d;
}

/* Every added fighter's art, at the build. Art that won't load is left to the
 * base's, with a line saying why. */
static void load_all_art(void)
{
    for (int i = 0; i < n_added; i++) {
        for (int a = 0; a < TGG_FIGHTER_ART_COUNT; a++) {
            const char* name = added[i].rec->art[a];
            if (name[0] != '\0') {
                char path[1024];
                snprintf(path, sizeof path, "%s/assets/%s", tgg_mods_path(added[i].mod), name);
                added[i].art[a] = host_png_image(path);
            }
        }
    }
}

/* The art id for CH_ART: 0 for none, so the game's frame shows */
int host_art_id(int what, int ckind)
{
    const int i = ckind - kind_of_added(0);
    if (i < 0 || i >= n_added || what < 0 || what >= TGG_FIGHTER_ART_COUNT ||
        added[i].art[what] == NULL)
    {
        return 0;
    }
    return 1 + i * TGG_FIGHTER_ART_COUNT + what;
}


/* A fighter's own copy of its attributes, just copied from its data: an added
 * fighter's bases' attributes, then its own */
static void apply_attrs(int kind, unsigned char* attrs)
{
    if (kind <= Ft_Kind_Max || kind > Ft_Kind_Max + n_added) {
        return;
    }
    const Added* a = &added[kind - Ft_Kind_Max - 1];
    apply_attrs(a->base, attrs);
    for (int i = 0; i < a->rec->n_attrs; i++) {
        const float x = (float) a->rec->attrs[i].value;
        memcpy(attrs + a->field[i], &x, sizeof x);
    }
}

void host_registry_attrs(int kind, void* attrs)
{
    apply_attrs(kind, attrs);
}

/* TGG_CLONE_SWAP=<slots>, the digits 0 to 5 ("012345"): each listed player plays the first added
 * character that plays as theirs, and each of their fighters (Nana, Sheik as
 * well) is the first added fighter that behaves as it, if there is one. For
 * checks: the null clone on the replay corpus, clones in synctest. */
static int swap_slots(void)
{
    static int slots = -1;
    if (slots < 0) {
        slots = 0;
        const char* env = getenv("TGG_CLONE_SWAP");
        for (const char* p = env; p != NULL && *p != '\0'; p++) {
            if (*p >= '0' && *p <= '5') {
                slots |= 1 << (*p - '0');
            }
        }
    }
    return slots;
}

int host_registry_swap_character(int slot, int ckind)
{
    if (ckind < 0 || ckind >= ChKind_Max || !(swap_slots() & (1 << slot))) {
        return ckind;
    }
    for (int i = 0; i < n_added; i++) {
        if (added[i].ccode == ckind) {
            printf("registry: player %d plays %s\n", slot + 1, added[i].id);
            return kind_of_added(i);
        }
    }
    return ckind;
}

int host_registry_swap(int slot, int kind)
{
    if (kind < 0 || kind >= Ft_Kind_Max || !(swap_slots() & (1 << slot))) {
        return kind;
    }
    for (int i = 0; i < n_added; i++) {
        if (added[i].code == kind) {
            printf("registry: player %d's %s is %s\n", slot + 1, vanilla_names[kind], added[i].id);
            return kind_of_added(i);
        }
    }
    return kind;
}

/* The character a content id names ("tgg.heavy-mario/heavy-mario"), or -1 */
int host_registry_character(const char* id)
{
    for (int i = 0; i < n_added; i++) {
        if (strcmp(added[i].id, id) == 0) {
            return kind_of_added(i);
        }
    }
    return -1;
}

/* ---- Costumes -----------------------------------------------------------------
 *
 * An added costume is a file on top of one of its fighter's own costumes (its
 * `like`): the simulation only ever sees the like number, so players with
 * different costume packs play the same match. The character select offers a
 * character's own costumes, then the added ones in load order; a player who
 * picks one gets the like number in StartMeleeData and a pick here, and their
 * fighter loads the costume's file into a costume list slot of its own past the
 * vanilla ones (host_costume_slot). */

size_t ftData_CostumesGrow(int kind, int total, void* (*alloc)(size_t));
int tgg_files_add(const char* host_path, const char* like, char* out, int cap); /* tgg/files.h */

typedef struct Costume {
    char id[200];  /* "<mod id>/<costume id>" */
    int kind;      /* the fighter */
    int ckind;     /* the character the select shows it under */
    int like;
    int index;     /* among the character's added costumes */
    int slot;      /* in the fighter's costume list */
    char file[32]; /* on the disc: "/added/..." */
    HSD_ImageDesc* art[TGG_COSTUME_ART_COUNT];
} Costume;

/* A character's costumes are a byte on the select (CSSDoor.costume) */
#define COSTUMES_PER_CHARACTER (255 - 6)

static Costume* costumes;
static int n_costumes, costumes_cap;
static int costumes_built;
static int picks[6] = { -1, -1, -1, -1, -1, -1 }; /* a costume by player, or -1 */
static int* extra;   /* added costumes by fighter kind, once built */
static int n_extra;

static int costume_count(int kind)
{
    return ftData_CostumeCount(kind < Ft_Kind_Max ? kind : added[kind - Ft_Kind_Max - 1].code);
}

int host_registry_character_of(int kind)
{
    if (kind > Ft_Kind_Max) {
        return kind;
    }
    int n;
    return character_of(kind, Player_CharTables(&n)[0].vanilla);
}

/* Adds a costume: 0, or -1 with a line saying why */
static int costume_add(int mod, const char* id, const char* fighter, const char* host_file, int like,
                       const char* const art[TGG_COSTUME_ART_COUNT])
{
    if (costumes_built) {
        printf("registry: costume %s: costumes are only added while mods start\n", id);
        return -1;
    }
    const int kind = find_fighter(fighter);
    if (kind < 0 || like < 0 || like >= costume_count(kind)) {
        printf("registry: costume %s: %s has no costume %d\n", id, fighter, like);
        return -1;
    }
    Costume c = { 0 };
    snprintf(c.id, sizeof c.id, "%s/%s", tgg_mods_id(mod), id);
    for (int i = 0; i < n_costumes; i++) {
        if (strcmp(costumes[i].id, c.id) == 0) {
            printf("registry: costume %s is added twice\n", c.id);
            return -1;
        }
    }
    c.kind = kind;
    c.ckind = host_registry_character_of(kind);
    c.like = like;
    for (int i = 0; i < n_costumes; i++) {
        c.index += costumes[i].ckind == c.ckind;
    }
    if (c.ckind < 0 || c.index >= COSTUMES_PER_CHARACTER) {
        printf("registry: costume %s: no room for another costume of %s\n", c.id, fighter);
        return -1;
    }
    /* Checked against the costume it stands on: looks only, or not (host_costume_file) */
    const char* like_file = ftData_CostumeFile(kind, like);
    if (tgg_files_add(host_file, like_file, c.file, sizeof c.file) != 0) {
        return -1;
    }
    for (int a = 0; a < TGG_COSTUME_ART_COUNT; a++) {
        if (art[a] != NULL && art[a][0] != '\0') {
            c.art[a] = host_png_image(art[a]);
        }
    }
    if (n_costumes == costumes_cap) {
        costumes_cap = costumes_cap != 0 ? costumes_cap * 2 : 16;
        costumes = realloc(costumes, (size_t) costumes_cap * sizeof *costumes);
        if (costumes == NULL) {
            abort();
        }
    }
    costumes[n_costumes++] = c;
    printf("registry: costume %s for %s, like costume %d\n", c.id, fighter, like);
    return 0;
}

void host_costumes_add_manifests(void)
{
    const int* order;
    const int n = tgg_mods_order(&order);
    for (int i = 0; i < n; i++) {
        const tgg_mods_costume* recs;
        const int nc = tgg_mods_costumes(order[i], &recs);
        const char* root = tgg_mods_path(order[i]);
        for (int r = 0; r < nc; r++) {
            char file[1024], art[TGG_COSTUME_ART_COUNT][1024];
            const char* arts[TGG_COSTUME_ART_COUNT];
            snprintf(file, sizeof file, "%s/assets/%s", root, recs[r].file);
            for (int a = 0; a < TGG_COSTUME_ART_COUNT; a++) {
                snprintf(art[a], sizeof art[a], "%s/assets/%s", root, recs[r].art[a]);
                arts[a] = recs[r].art[a][0] != '\0' ? art[a] : NULL;
            }
            costume_add(order[i], recs[r].id, recs[r].fighter, file, recs[r].like, arts);
        }
    }
}

int host_costume_add(int mod, const char* id, const char* fighter, const char* file, int like,
                     const char* portrait, const char* stock_icon)
{
    const char* art[TGG_COSTUME_ART_COUNT] = { portrait, stock_icon };
    return costume_add(mod, id, fighter, file, like, art);
}

/* After every mod's TGG_INIT: each fighter with added costumes gets a longer
 * costume list (simulation state, as the game's own are), one slot each */
void host_costumes_build(void)
{
    costumes_built = 1;
    if (n_costumes == 0) {
        return;
    }
    n_extra = Ft_Kind_Max + 1 + n_added;
    extra = calloc((size_t) n_extra, sizeof *extra);
    for (int i = 0; i < n_costumes; i++) {
        costumes[i].slot = costume_count(costumes[i].kind) + extra[costumes[i].kind]++;
    }
    size_t bytes = 0;
    for (int k = 0; k < n_extra; k++) {
        if (extra[k] > 0) {
            bytes += (ftData_CostumesGrow(k, costume_count(k) + extra[k], NULL) + 15) & ~(size_t) 15;
        }
    }
    /* A block of their own, after the fighters' (host_registry_build) */
    written_block = alloc_constant(bytes);
    written_used = 0;
    written_cap = bytes;
    for (int k = 0; k < n_extra; k++) {
        if (extra[k] > 0) {
            ftData_CostumesGrow(k, costume_count(k) + extra[k], alloc_written);
        }
    }
    host_state_add_extra(written_block, written_cap);
}

int host_costume_extra(int kind)
{
    return kind >= 0 && kind < n_extra ? extra[kind] : 0;
}

int host_costume_count(int ckind)
{
    int n = 0;
    for (int i = 0; i < n_costumes; i++) {
        n += costumes[i].ckind == ckind;
    }
    return n;
}

static int costume_of(int ckind, int index)
{
    for (int i = 0; i < n_costumes; i++) {
        if (costumes[i].ckind == ckind && costumes[i].index == index) {
            return i;
        }
    }
    return -1;
}

int host_costume_pick(int player, int ckind, int index)
{
    if (player < 0 || player >= 6) {
        return -1;
    }
    picks[player] = index >= 0 ? costume_of(ckind, index) : -1;
    return picks[player] >= 0 ? costumes[picks[player]].like : -1;
}

int host_costume_picked(int player, int ckind, int like)
{
    if (player < 0 || player >= 6 || picks[player] < 0) {
        return -1;
    }
    const Costume* c = &costumes[picks[player]];
    return c->ckind == ckind && c->like == like ? c->index : -1;
}

int host_costume_index(int ckind, const char* id)
{
    for (int i = 0; id != NULL && id[0] != '\0' && i < n_costumes; i++) {
        if (costumes[i].ckind == ckind && strcmp(costumes[i].id, id) == 0) {
            return costumes[i].index;
        }
    }
    return -1;
}

void host_costume_clear(void)
{
    for (int p = 0; p < 6; p++) {
        picks[p] = -1;
    }
}

int host_costume_slot(int player, int kind, int costume)
{
    if (player < 0 || player >= 6 || picks[player] < 0) {
        return costume;
    }
    const Costume* c = &costumes[picks[player]];
    return c->kind == kind && c->like == costume ? c->slot : costume;
}

/* The costume in a slot past the fighter's own, or NULL */
static const Costume* costume_in(int kind, int slot)
{
    for (int i = 0; i < n_costumes && slot >= costume_count(kind); i++) {
        if (costumes[i].kind == kind && costumes[i].slot == slot) {
            return &costumes[i];
        }
    }
    return NULL;
}

int host_costume_like(int kind, int slot)
{
    const Costume* c = costume_in(kind, slot);
    return c != NULL ? c->like : slot;
}

const char* host_costume_added_file(int kind, int slot)
{
    const Costume* c = costume_in(kind, slot);
    return c != NULL ? c->file : NULL;
}

/* Art ids past the added fighters' (host_art_id) */
#define COSTUME_ART_FIRST (1 + ADDED_MAX * TGG_FIGHTER_ART_COUNT)

static int costume_art(int what, int i)
{
    const int a = what == CH_ART_PORTRAIT ? TGG_COSTUME_ART_PORTRAIT
                  : what == CH_ART_STOCK  ? TGG_COSTUME_ART_STOCK
                                          : -1;
    if (i < 0 || i >= n_costumes || a < 0 || costumes[i].art[a] == NULL) {
        return 0;
    }
    const int id = COSTUME_ART_FIRST + i * TGG_COSTUME_ART_COUNT + a;
    return id < STAGE_ART_FIRST ? id : 0;
}

int host_costume_art(int what, int ckind, int index)
{
    const int i = costume_of(ckind, index);
    const int id = costume_art(what, i);
    return id != 0 ? id : host_art_id(what, ckind);
}

int host_art_player(int what, int player, int ckind)
{
    if (player >= 0 && player < 6 && picks[player] >= 0 && costumes[picks[player]].ckind == ckind) {
        const int id = costume_art(what, picks[player]);
        if (id != 0) {
            return id;
        }
    }
    return host_art_id(what, ckind);
}

static HSD_ImageDesc* stage_art_image(int id);

HSD_ImageDesc* host_art_image(int id)
{
    if (id <= 0) {
        return NULL;
    }
    if (id >= STAGE_ART_FIRST) {
        return stage_art_image(id);
    }
    if (id >= COSTUME_ART_FIRST) {
        const int off = id - COSTUME_ART_FIRST;
        const int c = off / TGG_COSTUME_ART_COUNT;
        return c < n_costumes ? costumes[c].art[off % TGG_COSTUME_ART_COUNT] : NULL;
    }
    const int i = (id - 1) / TGG_FIGHTER_ART_COUNT, what = (id - 1) % TGG_FIGHTER_ART_COUNT;
    return i < n_added ? added[i].art[what] : NULL;
}

/* ---- Stages ----------------------------------------------------------------- *
 *
 * An added stage gets a StKind (what the stage select, a match's rules and
 * Slippi use) and a GrKind (its StageData and file). StKinds are numbered past
 * 0x148, the game's "no stage", and GrKinds past the 0x6F rows of the longest
 * table the game keeps by GrKind, so neither meets a number the game uses. Its
 * rows in the stage tables start as its base's; its StageData is a copy of its
 * base's (or its TGG_STAGE's) with its own file, and ST_CODE and GR_CODE answer
 * with the vanilla stage at the bottom of its chain of bases.
 */

void Ground_KindAdded(int grkind, const void* data, const char* file);
int Stage_8022519C(int stkind); /* stage.c: the GrKind a StKind plays on */
extern int grKind_count;
extern const unsigned char* grKind_codes;
extern const unsigned short* stKind_codes;
void Stage_KindAdded(int stkind, int grkind);
const char* Ground_KindFile(int grkind);
int lbAudioAx_SongNumber(const char* stem);
#define LB_SONG_COUNT 0x62

#define ST_ADDED_FIRST 0x149
#define GR_ADDED_FIRST 0x6F
/* GrKinds are a byte in places (grKind_codes, the game's u8 casts) */
#define STAGES_MAX (0x100 - GR_ADDED_FIRST)

/* Vanilla stages by StKind, as content ids ("melee/<id>") and names: the 29 on
 * the stage select */
static const struct {
    const char* id;
    const char* name;
} vanilla_stages[St_Kind_Last + 1] = {
    [St_Kind_Izumi] = { "fountain-of-dreams", "Fountain of Dreams" },
    [St_Kind_PStadium] = { "pokemon-stadium", "Pokemon Stadium" },
    [St_Kind_Castle] = { "princess-peachs-castle", "Princess Peach's Castle" },
    [St_Kind_Kongo] = { "kongo-jungle", "Kongo Jungle" },
    [St_Kind_Zebes] = { "brinstar", "Brinstar" },
    [St_Kind_Corneria] = { "corneria", "Corneria" },
    [St_Kind_Story] = { "yoshis-story", "Yoshi's Story" },
    [St_Kind_Onett] = { "onett", "Onett" },
    [St_Kind_MuteCity] = { "mute-city", "Mute City" },
    [St_Kind_RCruise] = { "rainbow-cruise", "Rainbow Cruise" },
    [St_Kind_Garden] = { "jungle-japes", "Jungle Japes" },
    [St_Kind_GreatBay] = { "great-bay", "Great Bay" },
    [St_Kind_Shrine] = { "hyrule-temple", "Hyrule Temple" },
    [St_Kind_Kraid] = { "brinstar-depths", "Brinstar Depths" },
    [St_Kind_Yoster] = { "yoshis-island", "Yoshi's Island" },
    [St_Kind_Greens] = { "green-greens", "Green Greens" },
    [St_Kind_Fourside] = { "fourside", "Fourside" },
    [St_Kind_Inishie1] = { "mushroom-kingdom", "Mushroom Kingdom" },
    [St_Kind_Inishie2] = { "mushroom-kingdom-ii", "Mushroom Kingdom II" },
    [St_Kind_Venom] = { "venom", "Venom" },
    [St_Kind_Pura] = { "poke-floats", "Poke Floats" },
    [St_Kind_BigBlue] = { "big-blue", "Big Blue" },
    [St_Kind_Icemt] = { "icicle-mountain", "Icicle Mountain" },
    [St_Kind_Flatzone] = { "flat-zone", "Flat Zone" },
    [St_Kind_OldPupupu] = { "dream-land", "Dream Land" },
    [St_Kind_OldYoshi] = { "yoshis-island-64", "Yoshi's Island (64)" },
    [St_Kind_OldKongo] = { "kongo-jungle-64", "Kongo Jungle (64)" },
    [St_Kind_Battle] = { "battlefield", "Battlefield" },
    [St_Kind_Last] = { "final-destination", "Final Destination" },
};

typedef struct AddedStage {
    char id[200]; /* "<mod id>/<stage id>" */
    int mod;
    const tgg_mods_stage* rec;
    int base;     /* a StKind, vanilla or added */
    int code;     /* the vanilla StKind at the bottom of the chain */
    char file[32]; /* its file on the disc, or "" for its base's */
    int song[2];  /* its songs, or -1 for its file's */
    HSD_ImageDesc* art[TGG_STAGE_ART_COUNT];
} AddedStage;

static AddedStage added_stages[STAGES_MAX];
static int n_stages;
static int stages_built;
/* Songs from mods' files (lbAudioAx), numbered after the game's */
static char (*songs)[32];
static int n_songs;

static int stage_index(int stkind)
{
    const int i = stkind - ST_ADDED_FIRST;
    return i >= 0 && i < n_stages ? i : -1;
}

/* The StKind a content id names, or -1 */
static int find_stage(const char* id)
{
    if (strncmp(id, "melee/", 6) == 0) {
        for (int k = 0; k <= St_Kind_Last; k++) {
            if (vanilla_stages[k].id != NULL && strcmp(id + 6, vanilla_stages[k].id) == 0) {
                return k;
            }
        }
        return -1;
    }
    for (int i = 0; i < n_stages; i++) {
        if (strcmp(added_stages[i].id, id) == 0) {
            return ST_ADDED_FIRST + i;
        }
    }
    return -1;
}

/* Why the mod's stages can't be added, or NULL; each one that can is */
static const char* add_mod_stages(int mod, char* why, size_t cap)
{
    const tgg_mods_stage* recs;
    const int n = tgg_mods_stages(mod, &recs);
    const char* mod_id = tgg_mods_id(mod);
    const int first = n_stages;
    for (int r = 0; r < n && why[0] == '\0'; r++) {
        const tgg_mods_stage* s = &recs[r];
        if (n_stages == STAGES_MAX) {
            snprintf(why, cap, "it adds a stage past the %d the game has room for", STAGES_MAX);
            break;
        }
        AddedStage* a = &added_stages[n_stages];
        memset(a, 0, sizeof *a);
        snprintf(a->id, sizeof a->id, "%s/%s", mod_id, s->id);
        if (find_stage(a->id) >= 0) {
            snprintf(why, cap, "it adds the stage %s twice", a->id);
            break;
        }
        char owner_id[132];
        if (!check_owner_dep(mod, s->base, owner_id, sizeof owner_id)) {
            snprintf(why, cap, "%s's base %s is in %s, which it doesn't depend on", a->id, s->base,
                     owner_id);
            break;
        }
        a->base = find_stage(s->base);
        if (a->base < 0) {
            snprintf(why, cap, "%s's base %s isn't a stage. Use one like \"melee/final-destination\", "
                     "or one added before it", a->id, s->base);
            break;
        }
        a->code = a->base < ST_ADDED_FIRST ? a->base : added_stages[a->base - ST_ADDED_FIRST].code;
        a->mod = mod;
        a->rec = s;
        a->song[0] = a->song[1] = -1;
        n_stages++;
    }
    if (why[0] != '\0') {
        n_stages = first;
        return why;
    }
    return NULL;
}

/* A song for an added stage: a game song by its file's name, or a mod's file
 * added to the disc; -1 (and why) for neither */
static int stage_song(const AddedStage* a, const char* song)
{
    if (strncmp(song, "melee/", 6) == 0) {
        const int n = lbAudioAx_SongNumber(song + 6);
        if (n < 0) {
            printf("registry: stage %s: %s isn't one of the game's songs (use its file name without "
                   ".hps, like \"melee/vl_last_v2\")\n", a->id, song);
        }
        return n;
    }
    char path[1024], disc[32];
    snprintf(path, sizeof path, "%s/assets/%s", tgg_mods_path(a->mod), song);
    if (tgg_files_add(path, NULL, disc, sizeof disc) != 0) {
        return -1;
    }
    songs = realloc(songs, (size_t) (n_songs + 1) * sizeof *songs);
    if (songs == NULL) {
        abort();
    }
    snprintf(songs[n_songs], sizeof songs[n_songs], "%s", disc);
    return LB_SONG_COUNT + n_songs++;
}

/* Drop stages whose mod (or base's mod) was refused after host_registry_resolve() */
static void prune_refused_stages(void)
{
    int remap[STAGES_MAX];
    int kept = 0;
    for (int i = 0; i < n_stages; i++) {
        remap[i] = -1;
        if (tgg_mods_refused(added_stages[i].mod)) {
            continue;
        }
        int base = added_stages[i].base;
        if (base >= ST_ADDED_FIRST) {
            const int bi = base - ST_ADDED_FIRST;
            if (bi < 0 || bi >= i || remap[bi] < 0) {
                continue;
            }
            base = ST_ADDED_FIRST + remap[bi];
        }
        if (kept != i) {
            added_stages[kept] = added_stages[i];
        }
        added_stages[kept].base = base;
        remap[i] = kept++;
    }
    n_stages = kept;
}

void host_stages_add_files(void)
{
    prune_refused_stages();
    for (int i = 0; i < n_stages; i++) {
        AddedStage* a = &added_stages[i];
        const char* root = tgg_mods_path(a->mod);
        if (a->rec->file[0] != '\0') {
            char path[1024];
            snprintf(path, sizeof path, "%s/assets/%s", root, a->rec->file);
            /* Converted as its base's file, whose roots it holds; it's what the
             * match plays on, so it enters the mod-set id */
            if (host_files_add_gameplay(path, Ground_KindFile(Stage_8022519C(a->code)), a->file,
                                        sizeof a->file) != 0)
            {
                printf("registry: stage %s plays on its base's file\n", a->id);
                a->file[0] = '\0';
            }
        }
        for (int s = 0; s < 2; s++) {
            if (a->rec->music[s][0] != '\0') {
                a->song[s] = stage_song(a, a->rec->music[s]);
            }
        }
        for (int t = 0; t < TGG_STAGE_ART_COUNT; t++) {
            if (a->rec->art[t][0] != '\0') {
                char path[1024];
                snprintf(path, sizeof path, "%s/assets/%s", root, a->rec->art[t]);
                a->art[t] = host_png_image(path);
            }
        }
    }
}

/* Lengthens a stage table to `count` rows, each added row (from `first`) a copy
 * of its base's row in the longer table, so a base added before it gives its
 * own; a base past the vanilla rows leaves the row empty */
static void grow_stage(const KindTable* t, int count, int first, const int* base_rows)
{
    const int vanilla = *t->count;
    unsigned char* rows = alloc_constant((size_t) count * t->row);
    memcpy(rows, t->vanilla, (size_t) vanilla * t->row);
    for (int i = 0; i < n_stages; i++) {
        const int b = base_rows[i];
        if (b < vanilla || b >= first) {
            memcpy(rows + (size_t) (first + i) * t->row, rows + (size_t) b * t->row, t->row);
        }
    }
    *t->table = rows;
    *t->count = count;
}

/* A mod's TGG_STAGE for one of its stages: the game's StageData */
typedef struct StageCode {
    int mod;
    const char* id;
    const void* data;
} StageCode;

static void find_stage_code(int mod, const char* symbol, const void* data, void* user)
{
    StageCode* c = user;
    if (mod == c->mod && strncmp(symbol, "stage:", 6) == 0 && strcmp(symbol + 6, c->id) == 0) {
        c->data = data;
    }
}

/* The tables (ground.c, stage.c, mplib.c, lbaudio_ax.c): after every TGG_INIT,
 * before the first scene */
void host_stages_build(void)
{
    if (stages_built) {
        return;
    }
    prune_refused_stages();
    if (n_stages == 0) {
        return;
    }
    stages_built = 1;
    const int gr_count = GR_ADDED_FIRST + n_stages, st_count = ST_ADDED_FIRST + n_stages;
    int gr_base[STAGES_MAX], st_base[STAGES_MAX];
    unsigned char* gr_codes = alloc_constant((size_t) gr_count);
    unsigned short* st_codes = alloc_constant((size_t) st_count * sizeof *st_codes);
    for (int k = 0; k < gr_count; k++) {
        gr_codes[k] = (unsigned char) k;
    }
    for (int k = 0; k < st_count; k++) {
        st_codes[k] = (unsigned short) k;
    }
    int n;
    for (int i = 0; i < n_stages; i++) {
        const AddedStage* a = &added_stages[i];
        st_base[i] = a->base;
        /* Its base's GrKind: a vanilla one's from the game's own map */
        gr_base[i] = a->base < ST_ADDED_FIRST ? Stage_8022519C(a->base)
                                              : GR_ADDED_FIRST + (a->base - ST_ADDED_FIRST);
        gr_codes[GR_ADDED_FIRST + i] = (unsigned char) GR_CODE(gr_base[i]);
        st_codes[ST_ADDED_FIRST + i] = (unsigned short) a->code;
    }
    const KindTable* (*const gr_tables[])(int*) = { Ground_KindTables, mpLib_KindTables,
                                                    lbAudioAx_KindTables };
    for (size_t g = 0; g < sizeof gr_tables / sizeof gr_tables[0]; g++) {
        const KindTable* t = gr_tables[g](&n);
        for (int i = 0; i < n; i++) {
            grow_stage(&t[i], gr_count, GR_ADDED_FIRST, gr_base);
        }
    }
    const KindTable* t = Stage_KindTables(&n);
    for (int i = 0; i < n; i++) {
        grow_stage(&t[i], st_count, ST_ADDED_FIRST, st_base);
    }
    grKind_codes = gr_codes;
    grKind_count = gr_count;
    stKind_codes = st_codes;

    /* Each its own StageData, and its StKind playing on its GrKind */
    for (int i = 0; i < n_stages; i++) {
        AddedStage* a = &added_stages[i];
        StageCode code = { a->mod, a->rec->id, NULL };
        tgg_mods_each_record(TGG_KIND_CONTENT, find_stage_code, &code);
        const void* data = code.data;
        Ground_KindAdded(GR_ADDED_FIRST + i, data, a->file[0] != '\0' ? a->file : NULL);
        Stage_KindAdded(ST_ADDED_FIRST + i, GR_ADDED_FIRST + i);
        printf("registry: stage %s is %#x, behaving as melee/%s%s\n", a->id, ST_ADDED_FIRST + i,
               vanilla_stages[a->code].id, data != NULL ? ", with its own code" : "");
    }
}

/* The stage select's added stages, in number order */
int host_stages_added(void)
{
    return stages_built ? n_stages : 0;
}

int host_stage_added_kind(int i)
{
    return ST_ADDED_FIRST + i;
}

int host_stage_added_code(int i)
{
    return i >= 0 && i < n_stages ? added_stages[i].code : -1;
}

int host_stage_added_random(int i)
{
    return i >= 0 && i < n_stages && added_stages[i].rec->random;
}

int host_stage_art(int what, int stkind)
{
    const int i = stage_index(stkind);
    if (i < 0 || what < 0 || what >= TGG_STAGE_ART_COUNT || added_stages[i].art[what] == NULL) {
        return 0;
    }
    return STAGE_ART_FIRST + i * TGG_STAGE_ART_COUNT + what;
}

static HSD_ImageDesc* stage_art_image(int id)
{
    const int i = (id - STAGE_ART_FIRST) / TGG_STAGE_ART_COUNT;
    return i < n_stages ? added_stages[i].art[(id - STAGE_ART_FIRST) % TGG_STAGE_ART_COUNT] : NULL;
}

int host_stage_song(int stkind, int alt)
{
    const int i = stage_index(stkind);
    if (i < 0) {
        return -1;
    }
    /* Its own song for both tracks when it names one */
    return added_stages[i].song[alt != 0] >= 0 ? added_stages[i].song[alt != 0] : added_stages[i].song[0];
}

const char* host_song_file(int song)
{
    const int i = song - LB_SONG_COUNT;
    return i >= 0 && i < n_songs ? songs[i] : NULL;
}

/* ---- Content ids (tgg/content.h) -------------------------------------------- */

int tgg_content_character_count(void)
{
    return n_added > 0 ? kind_of_added(n_added) : ChKind_Max;
}

const char* tgg_content_character_id(int ckind)
{
    static char ids[ChKind_Max][32];
    if (ckind >= 0 && ckind < ChKind_Max) {
        int n;
        const ftMapping_row* map = Player_CharTables(&n)[0].vanilla;
        const int kind = map[ckind].internal_id;
        if (kind < 0 || kind >= Ft_Kind_Max) {
            return NULL;
        }
        if (ids[ckind][0] == '\0') {
            snprintf(ids[ckind], sizeof ids[ckind], "melee/%s", vanilla_names[kind]);
        }
        return ids[ckind];
    }
    const int i = ckind - kind_of_added(0);
    return i >= 0 && i < n_added ? added[i].id : NULL;
}

int tgg_content_character_number(const char* id)
{
    if (id == NULL) {
        return -1;
    }
    for (int ck = 0; ck < tgg_content_character_count(); ck++) {
        const char* own = tgg_content_character_id(ck);
        if (own != NULL && strcmp(own, id) == 0) {
            return ck;
        }
    }
    return -1;
}

const char* tgg_content_costume(int player)
{
    return player >= 0 && player < 6 && picks[player] >= 0 ? costumes[picks[player]].id : NULL;
}

int tgg_content_costume_pick(int player, const char* id)
{
    if (player < 0 || player >= 6) {
        return -1;
    }
    picks[player] = -1;
    for (int i = 0; id != NULL && i < n_costumes; i++) {
        if (strcmp(costumes[i].id, id) == 0) {
            picks[player] = i;
            return costumes[i].like;
        }
    }
    return -1;
}

int tgg_content_stage_count(void)
{
    return n_stages > 0 ? ST_ADDED_FIRST + n_stages : St_Kind_Last + 1;
}

const char* tgg_content_stage_id(int stkind)
{
    static char ids[St_Kind_Last + 1][40];
    if (stkind >= 0 && stkind <= St_Kind_Last && vanilla_stages[stkind].id != NULL) {
        if (ids[stkind][0] == '\0') {
            snprintf(ids[stkind], sizeof ids[stkind], "melee/%s", vanilla_stages[stkind].id);
        }
        return ids[stkind];
    }
    const int i = stage_index(stkind);
    return i >= 0 ? added_stages[i].id : NULL;
}

int tgg_content_stage_number(const char* id)
{
    return id != NULL ? find_stage(id) : -1;
}

const char* tgg_content_stage_name(const char* id)
{
    const int stkind = tgg_content_stage_number(id);
    if (stkind < 0) {
        return NULL;
    }
    if (stkind <= St_Kind_Last) {
        return vanilla_stages[stkind].name;
    }
    const int i = stage_index(stkind);
    return i < 0 ? NULL : added_stages[i].rec->name[0] != '\0' ? added_stages[i].rec->name : added_stages[i].rec->id;
}

static int file_matches_stem(const char* a, const char* b)
{
    if (a == NULL || b == NULL) {
        return 0;
    }
    if (a[0] == '/') {
        a++;
    }
    if (b[0] == '/') {
        b++;
    }
    if (strcasecmp(a, b) == 0) {
        return 1;
    }
    /* Ground_KindFile omits the extension on some stages (e.g. "/GrPs" vs "GrPs.dat") */
    const char* da = strrchr(a, '.');
    const char* db = strrchr(b, '.');
    const size_t la = da != NULL ? (size_t) (da - a) : strlen(a);
    const size_t lb = db != NULL ? (size_t) (db - b) : strlen(b);
    return la == lb && la > 0 && strncasecmp(a, b, la) == 0;
}

const char* host_content_resolve_file(const char* disc_path,
                                      char* id_out, size_t id_cap,
                                      int* costume_out)
{
    if (id_out != NULL && id_cap > 0) {
        id_out[0] = '\0';
    }
    if (costume_out != NULL) {
        *costume_out = 0;
    }
    if (disc_path == NULL || disc_path[0] == '\0') {
        return NULL;
    }
    const char* target = disc_path[0] == '/' ? disc_path + 1 : disc_path;

    int n = 0;
    const ftMapping_row* map = Player_CharTables(&n)[0].vanilla;
    for (int ck = 0; ck < ChKind_Max; ck++) {
        const int kind = map[ck].internal_id;
        if (kind < 0 || kind >= Ft_Kind_Max) {
            continue;
        }
        const char* cid = tgg_content_character_id(ck);
        if (cid == NULL) {
            continue;
        }
        const int count = ftData_CostumeCount(kind);
        for (int c = 0; c < count; c++) {
            const char* f = ftData_CostumeFile(kind, c);
            if (f != NULL && strcasecmp(f[0] == '/' ? f + 1 : f, target) == 0) {
                if (id_out != NULL && id_cap > 0) {
                    snprintf(id_out, id_cap, "%s", cid);
                }
                if (costume_out != NULL) {
                    *costume_out = c;
                }
                return "costume";
            }
        }
    }

    for (int st = 0; st <= St_Kind_Last; st++) {
        if (vanilla_stages[st].id == NULL) {
            continue;
        }
        const char* gf = Ground_KindFile(Stage_8022519C(st));
        if (gf != NULL && file_matches_stem(gf, target)) {
            const char* sid = tgg_content_stage_id(st);
            if (sid != NULL) {
                if (id_out != NULL && id_cap > 0) {
                    snprintf(id_out, id_cap, "%s", sid);
                }
                return "stage";
            }
        }
    }
    return NULL;
}

uint64_t tgg_content_hash(void)
{
    uint64_t h = 0xcbf29ce484222325ull;
    for (int ck = 0; ck < tgg_content_character_count(); ck++) {
        const char* id = tgg_content_character_id(ck);
        for (const char* c = id != NULL ? id : ""; ; c++) {
            h = (h ^ (unsigned char) *c) * 0x100000001b3ull;
            if (*c == '\0') {
                break;
            }
        }
    }
    /* Then the added stages: the vanilla ones are every game's */
    for (int i = 0; i < n_stages; i++) {
        for (const char* c = added_stages[i].id; ; c++) {
            h = (h ^ (unsigned char) *c) * 0x100000001b3ull;
            if (*c == '\0') {
                break;
            }
        }
    }
    return h;
}

/* ---- The self-check --------------------------------------------------------- */

static int check_tables(const KindTable* t, int n)
{
    int failed = 0;
    for (int i = 0; i < n; i++) {
        if (*t[i].table != t[i].vanilla || *t[i].count != t[i].vanilla_count) {
            printf("registry check: %s isn't the game's own table at its own length\n", t[i].name);
            failed++;
        }
    }
    return failed;
}

int host_registry_check(void)
{
    int n, failed = 0;
    const KindTable* t = ftData_KindTables(&n);
    failed += check_tables(t, n);
    t = ftKb_KindTables(&n);
    failed += check_tables(t, n);
    if (ftKind_count != Ft_Kind_Max) {
        printf("registry check: ftKind_count is %d\n", ftKind_count);
        failed++;
    }
    for (int k = 0; k < Ft_Kind_Max; k++) {
        if (FT_CODE(k) != k) {
            printf("registry check: FT_CODE(%#x) is %#x\n", k, FT_CODE(k));
            failed++;
        }
    }
    const KindTable* (*const stage_tables[])(int*) = { Ground_KindTables, Stage_KindTables,
                                                       mpLib_KindTables, lbAudioAx_KindTables };
    for (size_t i = 0; i < sizeof stage_tables / sizeof stage_tables[0]; i++) {
        t = stage_tables[i](&n);
        failed += check_tables(t, n);
    }
    if (GR_KIND_COUNT != GR_KIND_VANILLA || ST_KIND_COUNT != ST_KIND_VANILLA) {
        printf("registry check: %d ground and %d stage kinds\n", GR_KIND_COUNT, ST_KIND_COUNT);
        failed++;
    }
    for (int k = 0; k < GR_KIND_VANILLA; k++) {
        if (GR_CODE(k) != k) {
            printf("registry check: GR_CODE(%#x) is %#x\n", k, GR_CODE(k));
            failed++;
        }
    }
    for (int k = 0; k < ST_KIND_VANILLA; k++) {
        if (ST_CODE(k) != k) {
            printf("registry check: ST_CODE(%#x) is %#x\n", k, ST_CODE(k));
            failed++;
        }
    }
    if (failed == 0) {
        printf("registry check: the game's own tables, counts and codes\n");
    }
    return failed == 0 ? 0 : 1;
}
