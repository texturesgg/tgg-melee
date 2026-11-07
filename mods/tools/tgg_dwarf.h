/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * The few libdw calls tgg-symbols makes, for a system without elfutils
 * (macOS): a reader of one object file's DWARF (versions 2 to 5), given its
 * .debug_info, .debug_abbrev and string sections as they are in the file. The
 * names and meanings follow libdw's, so tgg-symbols' walk over the DIEs is the
 * same code with either. It needs no relocations: what an object's DWARF
 * relocates is code addresses, which tgg-symbols never reads, and, in an ELF
 * object, section offsets, which a Mach-O object already holds resolved.
 */
#ifndef TGG_DWARF_H
#define TGG_DWARF_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#define DW_TAG_array_type 0x01
#define DW_TAG_lexical_block 0x0b
#define DW_TAG_member 0x0d
#define DW_TAG_structure_type 0x13
#define DW_TAG_typedef 0x16
#define DW_TAG_union_type 0x17
#define DW_TAG_inlined_subroutine 0x1d
#define DW_TAG_base_type 0x24
#define DW_TAG_const_type 0x26
#define DW_TAG_enumeration_type 0x04
#define DW_TAG_pointer_type 0x0f
#define DW_TAG_subprogram 0x2e
#define DW_TAG_volatile_type 0x35
#define DW_TAG_restrict_type 0x37
#define DW_TAG_atomic_type 0x47

#define DW_AT_sibling 0x01
#define DW_AT_name 0x03
#define DW_AT_byte_size 0x0b
#define DW_AT_bit_size 0x0d
#define DW_AT_low_pc 0x11
#define DW_AT_abstract_origin 0x31
#define DW_AT_declaration 0x3c
#define DW_AT_external 0x3f
#define DW_AT_specification 0x47
#define DW_AT_type 0x49
#define DW_AT_data_member_location 0x38
#define DW_AT_ranges 0x55
#define DW_AT_entry_pc 0x52
#define DW_AT_str_offsets_base 0x72

typedef uint64_t Dwarf_Word;
typedef uint64_t Dwarf_Off;
typedef uint64_t Dwarf_Addr;

typedef struct {
    const uint8_t* data;
    size_t size;
} tgg_dw_section;

typedef struct {
    unsigned at, form;
    int64_t implicit;
} tgg_dw_spec;

typedef struct {
    uint64_t code;
    unsigned tag;
    bool children;
    unsigned n;
    tgg_dw_spec* specs;
} tgg_dw_abbrev;

typedef struct {
    size_t start, end;   /* the unit, header included */
    size_t first;        /* its first DIE */
    unsigned version, addr_size, offset_size;
    tgg_dw_abbrev* abbrevs;
    size_t n_abbrevs;
    uint64_t str_offsets_base;
    bool have_str_offsets_base;
} tgg_dw_cu;

typedef struct Dwarf {
    tgg_dw_section info, abbrev, str, line_str, str_offsets;
    tgg_dw_cu* cus;
    size_t n_cus;
} Dwarf;

typedef struct {
    Dwarf* dw;
    tgg_dw_cu* cu;
    size_t off;               /* in .debug_info */
    const tgg_dw_abbrev* ab;  /* NULL for the null entry */
    size_t attrs;             /* where its attribute values start */
} Dwarf_Die;

typedef struct {
    Dwarf_Die die;
    unsigned code, form;
    int64_t implicit;
    size_t at;                /* the value, in .debug_info */
} Dwarf_Attribute;

static bool tgg_dw_uleb(const tgg_dw_section* s, size_t* at, uint64_t* out)
{
    uint64_t v = 0;
    for (unsigned shift = 0; *at < s->size; shift += 7) {
        const uint8_t b = s->data[(*at)++];
        if (shift < 64) {
            v |= (uint64_t) (b & 0x7f) << shift;
        }
        if (!(b & 0x80)) {
            *out = v;
            return true;
        }
    }
    return false;
}

static bool tgg_dw_sleb(const tgg_dw_section* s, size_t* at, int64_t* out)
{
    int64_t v = 0;
    unsigned shift = 0;
    uint8_t b = 0;
    do {
        if (*at >= s->size) {
            return false;
        }
        b = s->data[(*at)++];
        if (shift < 64) {
            v |= (int64_t) ((uint64_t) (b & 0x7f) << shift);
        }
        shift += 7;
    } while (b & 0x80);
    if (shift < 64 && (b & 0x40)) {
        v |= -((int64_t) 1 << shift);
    }
    *out = v;
    return true;
}

static uint64_t tgg_dw_fixed(const tgg_dw_section* s, size_t at, unsigned n)
{
    uint64_t v = 0;
    for (unsigned i = 0; i < n && at + i < s->size; i++) {
        v |= (uint64_t) s->data[at + i] << (8 * i);
    }
    return v;
}

/* The size of a value of this form at `at`, or 0 with *ok false when it can't
 * be read. */
static size_t tgg_dw_form_size(const tgg_dw_cu* cu, const tgg_dw_section* s, unsigned form, size_t at,
    bool* ok)
{
    size_t p = at;
    uint64_t n;
    *ok = true;
    switch (form) {
    case 0x01: return cu->addr_size;                     /* addr */
    case 0x03: return 2 + tgg_dw_fixed(s, at, 2);        /* block2 */
    case 0x04: return 4 + tgg_dw_fixed(s, at, 4);        /* block4 */
    case 0x05: case 0x12: case 0x26: case 0x2a: return 2; /* data2 ref2 strx2 addrx2 */
    case 0x06: case 0x13: case 0x1c: case 0x28: case 0x2c: return 4; /* data4 ref4 ref_sup4 strx4 addrx4 */
    case 0x07: case 0x14: case 0x20: case 0x24: return 8; /* data8 ref8 ref_sig8 ref_sup8 */
    case 0x08:                                           /* string */
        while (p < s->size && s->data[p] != 0) {
            p++;
        }
        return p - at + 1;
    case 0x09: case 0x18:                                /* block exprloc */
        if (!tgg_dw_uleb(s, &p, &n)) {
            break;
        }
        return p - at + (size_t) n;
    case 0x0a: return 1 + tgg_dw_fixed(s, at, 1);        /* block1 */
    case 0x0b: case 0x0c: case 0x11: case 0x25: case 0x29: return 1; /* data1 flag ref1 strx1 addrx1 */
    case 0x0d: {                                         /* sdata */
        int64_t v;
        if (!tgg_dw_sleb(s, &p, &v)) {
            break;
        }
        return p - at;
    }
    case 0x0f: case 0x15: case 0x1a: case 0x1b: case 0x22: case 0x23: /* udata ref_udata strx addrx loclistx rnglistx */
    case 0x1f01: case 0x1f02:                            /* GNU_addr_index GNU_str_index */
        if (!tgg_dw_uleb(s, &p, &n)) {
            break;
        }
        return p - at;
    case 0x10:                                           /* ref_addr */
        return cu->version <= 2 ? cu->addr_size : cu->offset_size;
    case 0x0e: case 0x17: case 0x1d: case 0x1f: case 0x1f20: case 0x1f21: /* strp sec_offset strp_sup line_strp GNU_ref_alt GNU_strp_alt */
        return cu->offset_size;
    case 0x19: case 0x21: return 0;                      /* flag_present implicit_const */
    case 0x1e: return 16;                                /* data16 */
    case 0x27: return 3;                                 /* strx3 */
    default: break;
    }
    *ok = false;
    return 0;
}

static int tgg_dw_by_code(const void* a, const void* b)
{
    const uint64_t x = ((const tgg_dw_abbrev*) a)->code, y = ((const tgg_dw_abbrev*) b)->code;
    return x < y ? -1 : x > y;
}

static bool tgg_dw_read_abbrevs(Dwarf* dw, tgg_dw_cu* cu, size_t at)
{
    const tgg_dw_section* s = &dw->abbrev;
    for (;;) {
        uint64_t code, tag;
        if (!tgg_dw_uleb(s, &at, &code)) {
            return false;
        }
        if (code == 0) {
            break;
        }
        if (!tgg_dw_uleb(s, &at, &tag) || at >= s->size) {
            return false;
        }
        tgg_dw_abbrev ab = {code, (unsigned) tag, s->data[at++] != 0, 0, NULL};
        for (;;) {
            uint64_t name, form;
            int64_t implicit = 0;
            if (!tgg_dw_uleb(s, &at, &name) || !tgg_dw_uleb(s, &at, &form)) {
                return false;
            }
            if (name == 0 && form == 0) {
                break;
            }
            if (form == 0x21 && !tgg_dw_sleb(s, &at, &implicit)) {
                return false;
            }
            ab.specs = realloc(ab.specs, (ab.n + 1) * sizeof *ab.specs);
            if (ab.specs == NULL) {
                abort();
            }
            ab.specs[ab.n++] = (tgg_dw_spec) {(unsigned) name, (unsigned) form, implicit};
        }
        cu->abbrevs = realloc(cu->abbrevs, (cu->n_abbrevs + 1) * sizeof *cu->abbrevs);
        if (cu->abbrevs == NULL) {
            abort();
        }
        cu->abbrevs[cu->n_abbrevs++] = ab;
    }
    qsort(cu->abbrevs, cu->n_abbrevs, sizeof *cu->abbrevs, tgg_dw_by_code);
    return true;
}

/* The DIE at `off` in cu; false past the unit or when it can't be read. */
static bool tgg_dw_die_at(Dwarf* dw, tgg_dw_cu* cu, size_t off, Dwarf_Die* out)
{
    if (off < cu->first || off >= cu->end) {
        return false;
    }
    size_t at = off;
    uint64_t code;
    if (!tgg_dw_uleb(&dw->info, &at, &code)) {
        return false;
    }
    const tgg_dw_abbrev* ab = NULL;
    if (code != 0) {
        tgg_dw_abbrev key = {code, 0, false, 0, NULL};
        ab = bsearch(&key, cu->abbrevs, cu->n_abbrevs, sizeof key, tgg_dw_by_code);
        if (ab == NULL) {
            return false;
        }
    }
    *out = (Dwarf_Die) {dw, cu, off, ab, at};
    return true;
}

/* Where the DIE's attributes end: the next DIE. */
static bool tgg_dw_after_attrs(const Dwarf_Die* die, size_t* end)
{
    size_t at = die->attrs;
    for (unsigned i = 0; die->ab != NULL && i < die->ab->n; i++) {
        unsigned form = die->ab->specs[i].form;
        if (form == 0x16) { /* indirect */
            uint64_t f;
            if (!tgg_dw_uleb(&die->dw->info, &at, &f)) {
                return false;
            }
            form = (unsigned) f;
        }
        bool ok;
        at += tgg_dw_form_size(die->cu, &die->dw->info, form, at, &ok);
        if (!ok) {
            return false;
        }
    }
    *end = at;
    return true;
}

static Dwarf_Attribute* dwarf_attr(Dwarf_Die* die, unsigned code, Dwarf_Attribute* out)
{
    size_t at = die->attrs;
    for (unsigned i = 0; die->ab != NULL && i < die->ab->n; i++) {
        unsigned form = die->ab->specs[i].form;
        if (form == 0x16) {
            uint64_t f;
            if (!tgg_dw_uleb(&die->dw->info, &at, &f)) {
                return NULL;
            }
            form = (unsigned) f;
        }
        if (die->ab->specs[i].at == code) {
            *out = (Dwarf_Attribute) {*die, code, form, die->ab->specs[i].implicit, at};
            return out;
        }
        bool ok;
        at += tgg_dw_form_size(die->cu, &die->dw->info, form, at, &ok);
        if (!ok) {
            return NULL;
        }
    }
    return NULL;
}

static bool dwarf_hasattr(Dwarf_Die* die, unsigned code)
{
    for (unsigned i = 0; die->ab != NULL && i < die->ab->n; i++) {
        if (die->ab->specs[i].at == code) {
            return true;
        }
    }
    return false;
}

static int dwarf_tag(Dwarf_Die* die)
{
    return die->ab != NULL ? (int) die->ab->tag : 0;
}

static Dwarf_Off dwarf_dieoffset(Dwarf_Die* die)
{
    return die->off;
}

static int dwarf_formudata(Dwarf_Attribute* a, Dwarf_Word* out)
{
    const tgg_dw_section* s = &a->die.dw->info;
    size_t at = a->at;
    switch (a->form) {
    case 0x0b: case 0x0c: *out = tgg_dw_fixed(s, at, 1); return 0;
    case 0x05: *out = tgg_dw_fixed(s, at, 2); return 0;
    case 0x06: *out = tgg_dw_fixed(s, at, 4); return 0;
    case 0x07: *out = tgg_dw_fixed(s, at, 8); return 0;
    case 0x17: *out = tgg_dw_fixed(s, at, a->die.cu->offset_size); return 0;
    case 0x0f: return tgg_dw_uleb(s, &at, out) ? 0 : -1;
    case 0x0d: {
        int64_t v;
        if (!tgg_dw_sleb(s, &at, &v)) {
            return -1;
        }
        *out = (Dwarf_Word) v;
        return 0;
    }
    case 0x21: *out = (Dwarf_Word) a->implicit; return 0;
    default: return -1;
    }
}

static tgg_dw_cu* tgg_dw_cu_of(Dwarf* dw, size_t off)
{
    for (size_t i = 0; i < dw->n_cus; i++) {
        if (off >= dw->cus[i].first && off < dw->cus[i].end) {
            return &dw->cus[i];
        }
    }
    return NULL;
}

static Dwarf_Die* dwarf_formref_die(Dwarf_Attribute* a, Dwarf_Die* out)
{
    const tgg_dw_section* s = &a->die.dw->info;
    size_t at = a->at;
    uint64_t off;
    tgg_dw_cu* cu = a->die.cu;
    switch (a->form) {
    case 0x11: off = cu->start + tgg_dw_fixed(s, at, 1); break;
    case 0x12: off = cu->start + tgg_dw_fixed(s, at, 2); break;
    case 0x13: off = cu->start + tgg_dw_fixed(s, at, 4); break;
    case 0x14: off = cu->start + tgg_dw_fixed(s, at, 8); break;
    case 0x15:
        if (!tgg_dw_uleb(s, &at, &off)) {
            return NULL;
        }
        off += cu->start;
        break;
    case 0x10:
        off = tgg_dw_fixed(s, at, cu->version <= 2 ? cu->addr_size : cu->offset_size);
        cu = tgg_dw_cu_of(a->die.dw, (size_t) off);
        if (cu == NULL) {
            return NULL;
        }
        break;
    default: return NULL;
    }
    return tgg_dw_die_at(a->die.dw, cu, (size_t) off, out) && out->ab != NULL ? out : NULL;
}

static const char* tgg_dw_str(const tgg_dw_section* s, uint64_t off)
{
    if (off >= s->size || memchr(s->data + off, 0, s->size - off) == NULL) {
        return NULL;
    }
    return (const char*) s->data + off;
}

static const char* dwarf_formstring(Dwarf_Attribute* a)
{
    Dwarf* dw = a->die.dw;
    const tgg_dw_cu* cu = a->die.cu;
    size_t at = a->at;
    uint64_t index;
    switch (a->form) {
    case 0x08: return tgg_dw_str(&dw->info, at);
    case 0x0e: return tgg_dw_str(&dw->str, tgg_dw_fixed(&dw->info, at, cu->offset_size));
    case 0x1f: return tgg_dw_str(&dw->line_str, tgg_dw_fixed(&dw->info, at, cu->offset_size));
    case 0x25: index = tgg_dw_fixed(&dw->info, at, 1); break;
    case 0x26: index = tgg_dw_fixed(&dw->info, at, 2); break;
    case 0x27: index = tgg_dw_fixed(&dw->info, at, 3); break;
    case 0x28: index = tgg_dw_fixed(&dw->info, at, 4); break;
    case 0x1a: case 0x1f02:
        if (!tgg_dw_uleb(&dw->info, &at, &index)) {
            return NULL;
        }
        break;
    default: return NULL;
    }
    /* A string by its index in the unit's string offsets */
    const uint64_t base = cu->have_str_offsets_base ? cu->str_offsets_base
                                                    : (cu->offset_size == 8 ? 16 : 8);
    const uint64_t slot = base + index * cu->offset_size;
    if (slot + cu->offset_size > dw->str_offsets.size) {
        return NULL;
    }
    return tgg_dw_str(&dw->str, tgg_dw_fixed(&dw->str_offsets, (size_t) slot, cu->offset_size));
}

/* The attribute, or the one the DIE takes from what it is a concrete copy or
 * the definition of (DW_AT_abstract_origin, DW_AT_specification). */
static Dwarf_Attribute* dwarf_attr_integrate(Dwarf_Die* die, unsigned code, Dwarf_Attribute* out)
{
    Dwarf_Die cur = *die;
    for (int depth = 0; depth < 16; depth++) {
        if (dwarf_attr(&cur, code, out) != NULL) {
            return out;
        }
        Dwarf_Attribute link;
        Dwarf_Die next;
        if ((dwarf_attr(&cur, DW_AT_abstract_origin, &link) == NULL &&
                dwarf_attr(&cur, DW_AT_specification, &link) == NULL) ||
            dwarf_formref_die(&link, &next) == NULL) {
            return NULL;
        }
        cur = next;
    }
    return NULL;
}

/* 0 and the first child, 1 when there is none, -1 on damage. */
static int dwarf_child(Dwarf_Die* die, Dwarf_Die* out)
{
    size_t end;
    if (die->ab == NULL || !die->ab->children) {
        return 1;
    }
    if (!tgg_dw_after_attrs(die, &end)) {
        return -1;
    }
    Dwarf_Die child;
    if (!tgg_dw_die_at(die->dw, die->cu, end, &child)) {
        return -1;
    }
    if (child.ab == NULL) {
        return 1;
    }
    *out = child;
    return 0;
}

/* 0 and the next sibling (result may be die), 1 when there is none, -1 on damage. */
static int dwarf_siblingof(Dwarf_Die* die, Dwarf_Die* out)
{
    Dwarf_Die cur = *die;
    size_t next;
    if (!tgg_dw_after_attrs(&cur, &next)) {
        return -1;
    }
    /* Past this DIE's children: each level ends with a null entry. */
    int depth = cur.ab != NULL && cur.ab->children ? 1 : 0;
    while (depth > 0) {
        Dwarf_Die d;
        if (!tgg_dw_die_at(cur.dw, cur.cu, next, &d)) {
            return -1;
        }
        if (d.ab == NULL) {
            depth--;
            next = d.attrs;
            continue;
        }
        if (!tgg_dw_after_attrs(&d, &next)) {
            return -1;
        }
        if (d.ab->children) {
            depth++;
        }
    }
    Dwarf_Die s;
    if (next >= cur.cu->end) {
        return 1;
    }
    if (!tgg_dw_die_at(cur.dw, cur.cu, next, &s)) {
        return -1;
    }
    if (s.ab == NULL) {
        return 1;
    }
    *out = s;
    return 0;
}

/* The unit at `off`: where the next one starts and the size of this one's
 * header. 0, or 1 past the last unit, -1 on damage. */
static int dwarf_nextcu(Dwarf* dw, Dwarf_Off off, Dwarf_Off* next, size_t* header, void* a,
    void* b, void* c)
{
    (void) a;
    (void) b;
    (void) c;
    for (size_t i = 0; i < dw->n_cus; i++) {
        if (dw->cus[i].start == off) {
            *next = dw->cus[i].end;
            *header = dw->cus[i].first - dw->cus[i].start;
            return 0;
        }
    }
    return off >= dw->info.size ? 1 : -1;
}

static Dwarf_Die* dwarf_offdie(Dwarf* dw, Dwarf_Off off, Dwarf_Die* out)
{
    tgg_dw_cu* cu = tgg_dw_cu_of(dw, (size_t) off);
    return cu != NULL && tgg_dw_die_at(dw, cu, (size_t) off, out) && out->ab != NULL ? out : NULL;
}

/* Reads the units' headers and abbreviations. NULL when the DWARF is damaged. */
static Dwarf* tgg_dwarf_open(tgg_dw_section info, tgg_dw_section abbrev, tgg_dw_section str,
    tgg_dw_section line_str, tgg_dw_section str_offsets)
{
    Dwarf* dw = calloc(1, sizeof *dw);
    if (dw == NULL) {
        abort();
    }
    *dw = (Dwarf) {info, abbrev, str, line_str, str_offsets, NULL, 0};
    for (size_t at = 0; at + 11 <= info.size;) {
        tgg_dw_cu cu;
        memset(&cu, 0, sizeof cu);
        cu.start = at;
        uint64_t length = tgg_dw_fixed(&info, at, 4);
        size_t p = at + 4;
        cu.offset_size = 4;
        if (length == 0xffffffffu) {
            length = tgg_dw_fixed(&info, p, 8);
            p += 8;
            cu.offset_size = 8;
        }
        if (length > info.size - p) {
            goto damaged;
        }
        cu.end = p + (size_t) length;
        cu.version = (unsigned) tgg_dw_fixed(&info, p, 2);
        p += 2;
        uint64_t abbrev_off;
        unsigned unit_type = 1;
        if (cu.version >= 5) {
            unit_type = info.data[p++];
            cu.addr_size = info.data[p++];
            abbrev_off = tgg_dw_fixed(&info, p, cu.offset_size);
            p += cu.offset_size;
            if (unit_type == 2 || unit_type == 6) {
                p += 8 + cu.offset_size; /* type unit: signature, type offset */
            } else if (unit_type == 4 || unit_type == 5) {
                p += 8; /* skeleton or split unit: dwo id */
            }
        } else if (cu.version >= 2) {
            abbrev_off = tgg_dw_fixed(&info, p, cu.offset_size);
            p += cu.offset_size;
            cu.addr_size = info.data[p++];
        } else {
            goto damaged;
        }
        cu.first = p;
        if (abbrev_off >= abbrev.size || !tgg_dw_read_abbrevs(dw, &cu, (size_t) abbrev_off)) {
            goto damaged;
        }
        dw->cus = realloc(dw->cus, (dw->n_cus + 1) * sizeof *dw->cus);
        if (dw->cus == NULL) {
            abort();
        }
        dw->cus[dw->n_cus++] = cu;
        tgg_dw_cu* added = &dw->cus[dw->n_cus - 1];
        Dwarf_Die top;
        Dwarf_Attribute base;
        Dwarf_Word value;
        if (tgg_dw_die_at(dw, added, added->first, &top) && top.ab != NULL &&
            dwarf_attr(&top, DW_AT_str_offsets_base, &base) != NULL &&
            dwarf_formudata(&base, &value) == 0) {
            added->str_offsets_base = value;
            added->have_str_offsets_base = true;
        }
        at = cu.end;
    }
    return dw;
damaged:
    free(dw->cus);
    free(dw);
    return NULL;
}

static void tgg_dwarf_close(Dwarf* dw)
{
    for (size_t i = 0; i < dw->n_cus; i++) {
        for (size_t k = 0; k < dw->cus[i].n_abbrevs; k++) {
            free(dw->cus[i].abbrevs[k].specs);
        }
        free(dw->cus[i].abbrevs);
    }
    free(dw->cus);
    free(dw);
}

#endif
