/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * Dolphin THP video frame decoder (baseline YCbCr 4:2:0 JPEG without 0xFF00
 * byte-stuffing, written directly into GameCube 8x4 I8 tiles) and Melee's
 * split THP entry points.
 */
#include <math.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include <dolphin/thp/thp.h>

#undef THPVideoDecode

/* Error codes matching Dolphin SDK THP */
enum {
    THP_ERR_BAD_SYNTAX = 3,
    THP_ERR_BAD_PRECISION = 10,
    THP_ERR_UNSUPPORTED_MARKER = 11,
    THP_ERR_BAD_COMPONENTS = 12,
    THP_ERR_MISSING_HUFFMAN = 15,
    THP_ERR_BAD_SAMPLING = 19,
    THP_ERR_NO_INPUT = 25,
    THP_ERR_NO_OUTPUT = 27,
};

static const u8 k_natural_order[64] = {
    0,  1,  8,  16, 9,  2,  3,  10, 17, 24, 32, 25, 18, 11, 4,  5,
    12, 19, 26, 33, 40, 48, 41, 34, 27, 20, 13, 6,  7,  14, 21, 28,
    35, 42, 49, 56, 57, 50, 43, 36, 29, 22, 15, 23, 30, 37, 44, 51,
    58, 59, 52, 45, 38, 31, 39, 46, 53, 60, 61, 54, 47, 55, 62, 63,
};

static const double k_aan_scale[8] = {
    1.0,         1.387039845, 1.306562965, 1.175875602,
    1.0,         0.785694958, 0.541196100, 0.275899379,
};

#define K_SQRT2 1.414213562f
#define K_C2 1.847759065f
#define K_C2_MINUS_C6 1.082392200f
#define K_C2_PLUS_C6 2.613125930f
#define K_C6 (K_C2 - K_C2_MINUS_C6)
#define K_OUTPUT_BIAS (128.0f * 8.0f)

typedef struct QuantTable {
    float values[64];
    bool valid;
} QuantTable;

typedef struct HuffTable {
    u8 counts[17];
    u16 first_codes[17];
    u16 symbol_offsets[17];
    u8 symbols[256];
    bool valid;
} HuffTable;

typedef struct ThpComp {
    u8 quant_table;
    u8 dc_table;
    u8 ac_table;
    s32 pred_dc;
} ThpComp;

typedef struct ThpCtx {
    QuantTable quant[3];
    HuffTable huff[4];
    ThpComp comp[3];
    u16 width;
    u16 height;
    u16 restart_interval;
    size_t scan_offset;
} ThpCtx;

static u16 be16(const u8* p)
{
    return (u16) (((u16) p[0] << 8) | p[1]);
}

static bool read_segment(const u8* buf, size_t* pos, const u8** out_data, size_t* out_size)
{
    const u16 len = be16(buf + *pos);
    *pos += 2;
    if (len < 2) {
        return false;
    }
    *out_data = buf + *pos;
    *out_size = (size_t) (len - 2u);
    *pos += *out_size;
    return true;
}

static s32 parse_dqt(const u8* data, size_t size, ThpCtx* ctx)
{
    size_t pos = 0;
    while (pos < size) {
        if (size - pos < 65) {
            return THP_ERR_BAD_SYNTAX;
        }
        const u8 desc = data[pos++];
        const u8 prec = desc >> 4;
        const u8 id = desc & 15u;
        if (prec != 0 || id >= 3) {
            return THP_ERR_BAD_SYNTAX;
        }
        float natural[64];
        for (size_t i = 0; i < 64; i++) {
            natural[k_natural_order[i]] = (float) data[pos++];
        }
        QuantTable* qt = &ctx->quant[id];
        for (size_t r = 0; r < 8; r++) {
            for (size_t c = 0; c < 8; c++) {
                const size_t idx = r * 8 + c;
                qt->values[idx] = (float) ((double) natural[idx] * k_aan_scale[r] * k_aan_scale[c]);
            }
        }
        qt->valid = true;
    }
    return 0;
}

static s32 parse_sof0(const u8* data, size_t size, ThpCtx* ctx)
{
    if (size < 6) {
        return THP_ERR_BAD_SYNTAX;
    }
    if (data[0] != 8) {
        return THP_ERR_BAD_PRECISION;
    }
    ctx->height = be16(data + 1);
    ctx->width = be16(data + 3);
    if (data[5] != 3) {
        return THP_ERR_BAD_COMPONENTS;
    }
    if (size < 15 || ctx->width == 0 || ctx->height == 0) {
        return THP_ERR_BAD_SYNTAX;
    }
    for (size_t i = 0; i < 3; i++) {
        const u8 samp = data[7 + i * 3];
        if ((i == 0 && samp != 0x22) || (i != 0 && samp != 0x11)) {
            return THP_ERR_BAD_SAMPLING;
        }
        const u8 tbl = data[8 + i * 3];
        if (tbl >= 3) {
            return THP_ERR_BAD_SYNTAX;
        }
        ctx->comp[i].quant_table = tbl;
    }
    return 0;
}

static s32 parse_dht(const u8* data, size_t size, ThpCtx* ctx)
{
    size_t pos = 0;
    while (pos < size) {
        if (size - pos < 17) {
            return THP_ERR_BAD_SYNTAX;
        }
        const u8 desc = data[pos++];
        const u8 cls = desc >> 4;
        const u8 id = desc & 15u;
        if (cls > 1 || id > 1) {
            return THP_ERR_BAD_SYNTAX;
        }
        HuffTable ht;
        memset(&ht, 0, sizeof ht);
        size_t sym_count = 0;
        for (size_t len = 1; len <= 16; len++) {
            ht.counts[len] = data[pos++];
            sym_count += ht.counts[len];
        }
        if (sym_count > 256 || sym_count > size - pos) {
            return THP_ERR_BAD_SYNTAX;
        }
        memcpy(ht.symbols, data + pos, sym_count);
        pos += sym_count;

        u32 code = 0;
        u16 sym_off = 0;
        for (size_t len = 1; len <= 16; len++) {
            const u32 cnt = ht.counts[len];
            if (code + cnt > (1u << len)) {
                return THP_ERR_BAD_SYNTAX;
            }
            ht.first_codes[len] = (u16) code;
            ht.symbol_offsets[len] = sym_off;
            code = (code + cnt) << 1;
            sym_off = (u16) (sym_off + cnt);
        }
        ht.valid = true;
        ctx->huff[id * 2 + cls] = ht;
    }
    return 0;
}

static s32 parse_sos(const u8* data, size_t size, ThpCtx* ctx)
{
    if (size < 1) {
        return THP_ERR_BAD_SYNTAX;
    }
    if (data[0] != 3) {
        return THP_ERR_BAD_COMPONENTS;
    }
    if (size < 10) {
        return THP_ERR_BAD_SYNTAX;
    }
    for (size_t i = 0; i < 3; i++) {
        const u8 sel = data[2 + i * 2];
        const u8 dc = sel >> 4;
        const u8 ac = sel & 15u;
        if (dc > 1 || ac > 1 || !ctx->huff[dc * 2].valid || !ctx->huff[ac * 2 + 1].valid) {
            return THP_ERR_MISSING_HUFFMAN;
        }
        ctx->comp[i].dc_table = dc;
        ctx->comp[i].ac_table = ac;
        ctx->comp[i].pred_dc = 0;
    }
    if (data[7] != 0 || data[8] != 63 || data[9] != 0) {
        return THP_ERR_BAD_SYNTAX;
    }
    return 0;
}

static s32 parse_headers(const u8* file, ThpCtx* ctx)
{
    size_t pos = 0;
    for (;;) {
        if (file[pos++] != 0xFF) {
            return THP_ERR_BAD_SYNTAX;
        }
        u8 marker;
        do {
            marker = file[pos++];
        } while (marker == 0xFF);

        if (marker == 0xD8) {
            continue;
        }
        if ((marker >= 0xE0 && marker <= 0xEF) || marker == 0xFE) {
            const u8* ignored;
            size_t ignored_sz;
            if (!read_segment(file, &pos, &ignored, &ignored_sz)) {
                return THP_ERR_BAD_SYNTAX;
            }
            continue;
        }

        const u8* seg = NULL;
        size_t seg_sz = 0;
        switch (marker) {
        case 0xC0: {
            if (!read_segment(file, &pos, &seg, &seg_sz)) {
                return THP_ERR_BAD_SYNTAX;
            }
            const s32 r = parse_sof0(seg, seg_sz, ctx);
            if (r != 0) {
                return r;
            }
            break;
        }
        case 0xC4: {
            if (!read_segment(file, &pos, &seg, &seg_sz)) {
                return THP_ERR_BAD_SYNTAX;
            }
            const s32 r = parse_dht(seg, seg_sz, ctx);
            if (r != 0) {
                return r;
            }
            break;
        }
        case 0xDA: {
            if (!read_segment(file, &pos, &seg, &seg_sz)) {
                return THP_ERR_BAD_SYNTAX;
            }
            const s32 r = parse_sos(seg, seg_sz, ctx);
            if (r != 0) {
                return r;
            }
            ctx->scan_offset = pos;
            return 0;
        }
        case 0xDB: {
            if (!read_segment(file, &pos, &seg, &seg_sz)) {
                return THP_ERR_BAD_SYNTAX;
            }
            const s32 r = parse_dqt(seg, seg_sz, ctx);
            if (r != 0) {
                return r;
            }
            break;
        }
        case 0xDD:
            if (!read_segment(file, &pos, &seg, &seg_sz) || seg_sz != 2) {
                return THP_ERR_BAD_SYNTAX;
            }
            ctx->restart_interval = be16(seg);
            break;
        default:
            return THP_ERR_UNSUPPORTED_MARKER;
        }
    }
}

typedef struct BitReader {
    const u8* data;
    size_t bit_pos;
} BitReader;

static u32 br_read(BitReader* br, u8 count)
{
    u32 val = 0;
    for (u8 i = 0; i < count; i++) {
        const size_t byte_pos = br->bit_pos >> 3;
        val = (val << 1) | ((br->data[byte_pos] >> (7u - (br->bit_pos & 7u))) & 1u);
        br->bit_pos++;
    }
    return val;
}

static void br_align(BitReader* br)
{
    br->bit_pos = (br->bit_pos + 7u) & ~(size_t) 7u;
}

static bool decode_huff(BitReader* br, const HuffTable* ht, u8* out_sym)
{
    u32 code = 0;
    for (size_t len = 1; len <= 16; len++) {
        code = (code << 1) | br_read(br, 1);
        const u32 first = ht->first_codes[len];
        const u32 cnt = ht->counts[len];
        if (code >= first && code - first < cnt) {
            *out_sym = ht->symbols[ht->symbol_offsets[len] + code - first];
            return true;
        }
    }
    return false;
}

static s32 extend_val(u32 v, u8 bits)
{
    if (bits != 0 && v < (1u << (bits - 1u))) {
        return (s32) v - (s32) (1u << bits) + 1;
    }
    return (s32) v;
}

static bool decode_block(BitReader* br, ThpCtx* ctx, size_t ci, s16 block[64])
{
    memset(block, 0, 64 * sizeof(s16));
    ThpComp* c = &ctx->comp[ci];
    const HuffTable* dc_ht = &ctx->huff[c->dc_table * 2];
    const HuffTable* ac_ht = &ctx->huff[c->ac_table * 2 + 1];

    u8 bits = 0;
    if (!decode_huff(br, dc_ht, &bits) || bits > 16) {
        return false;
    }
    c->pred_dc += extend_val(br_read(br, bits), bits);
    block[0] = (s16) c->pred_dc;

    size_t k = 1;
    while (k < 64) {
        u8 rs = 0;
        if (!decode_huff(br, ac_ht, &rs)) {
            return false;
        }
        const u8 run = rs >> 4;
        bits = rs & 15u;
        if (bits == 0) {
            if (run == 15) {
                k += 16;
                continue;
            }
            break;
        }
        k += run;
        if (k >= 64) {
            return false;
        }
        block[k_natural_order[k]] = (s16) extend_val(br_read(br, bits), bits);
        k++;
    }
    return true;
}

typedef struct EvenHalf {
    float o0, o1, o2, o3;
} EvenHalf;

typedef struct OddHalf {
    float o7, o6, o5, o4;
} OddHalf;

static EvenHalf aan_even(float sum04, float dif04, float sum26, float dif26)
{
    const float rot = fmaf(dif26, K_SQRT2, -sum26);
    EvenHalf e = { sum04 + sum26, dif04 + rot, dif04 - rot, sum04 - sum26 };
    return e;
}

static OddHalf aan_odd(float z10, float z11, float z12, float z13)
{
    const float o7 = z11 + z13;
    const float z5 = (z10 + z12) * K_C2;
    const float o6 = fmaf(-z10, K_C2_PLUS_C6, z5) - o7;
    const float o5 = fmaf(z11 - z13, K_SQRT2, -o6);
    const float o4 = fmaf(-z12, K_C2_MINUS_C6, z5) - o5;
    OddHalf o = { o7, o6, o5, o4 };
    return o;
}

static void combine_row(EvenHalf e, OddHalf o, float out[8])
{
    out[0] = e.o0 + o.o7;
    out[1] = e.o1 + o.o6;
    out[2] = e.o2 + o.o5;
    out[3] = e.o3 + o.o4;
    out[4] = e.o3 - o.o4;
    out[5] = e.o2 - o.o5;
    out[6] = e.o1 - o.o6;
    out[7] = e.o0 - o.o7;
}

static void idct_block(const s16 coeff[64], const QuantTable* qt, u8 out[64])
{
    float ws[64];
    for (size_t r = 0; r < 8; r++) {
        const s16* rc = &coeff[r * 8];
        const float* rq = &qt->values[r * 8];
        float* dst = &ws[r * 8];
        size_t ext = 8;
        while (ext > 0 && rc[ext - 1] == 0) {
            ext--;
        }
        if (ext <= 1) {
            const float dc = (float) rc[0] * rq[0];
            for (size_t c = 0; c < 8; c++) {
                dst[c] = dc;
            }
        } else if (ext == 2) {
            const float dc = (float) rc[0] * rq[0];
            const float ac = (float) rc[1] * rq[1];
            const float a1 = fmaf(ac, K_C2, -ac);
            const float a2 = fmaf(ac, K_SQRT2, -a1);
            const float a3 = fmaf(-ac, K_C6, a2);
            dst[0] = dc + ac;
            dst[1] = dc + a1;
            dst[2] = dc + a2;
            dst[3] = dc - a3;
            dst[4] = dc + a3;
            dst[5] = dc - a2;
            dst[6] = dc - a1;
            dst[7] = dc - ac;
        } else if (ext <= 4) {
            const float x0 = (float) rc[0] * rq[0];
            const float x1 = (float) rc[1] * rq[1];
            const float x2 = (float) rc[2] * rq[2];
            const float x3 = (float) rc[3] * rq[3];
            const float sum02 = x0 + x2;
            const float dif02 = x0 - x2;
            const EvenHalf e = { sum02, fmaf(x2, K_SQRT2, dif02), fmaf(-x2, K_SQRT2, sum02), dif02 };
            const OddHalf o = aan_odd(-x3, x1, x1, x3);
            combine_row(e, o, dst);
        } else {
            const float x0 = (float) rc[0] * rq[0];
            const float x1 = (float) rc[1] * rq[1];
            const float x2 = (float) rc[2] * rq[2];
            const float x3 = (float) rc[3] * rq[3];
            const float c4 = (float) rc[4];
            const float c5 = (float) rc[5];
            const float c6 = (float) rc[6];
            const float c7 = (float) rc[7];
            const EvenHalf e = aan_even(fmaf(c4, rq[4], x0), fmaf(-c4, rq[4], x0),
                                        fmaf(c6, rq[6], x2), fmaf(-c6, rq[6], x2));
            const OddHalf o = aan_odd(fmaf(c5, rq[5], -x3), fmaf(c7, rq[7], x1),
                                      fmaf(-c7, rq[7], x1), fmaf(c5, rq[5], x3));
            combine_row(e, o, dst);
        }
    }

    for (size_t c = 0; c < 8; c++) {
        float x[8];
        for (size_t r = 0; r < 8; r++) {
            x[r] = ws[r * 8 + c];
        }
        const EvenHalf e = aan_even((x[0] + x[4]) + K_OUTPUT_BIAS, (x[0] - x[4]) + K_OUTPUT_BIAS,
                                    x[2] + x[6], x[2] - x[6]);
        const OddHalf o = aan_odd(x[5] - x[3], x[1] + x[7], x[1] - x[7], x[5] + x[3]);
        float col[8];
        combine_row(e, o, col);
        for (size_t r = 0; r < 8; r++) {
            const float s = col[r] * 0.125f;
            out[r * 8 + c] = s <= 0.0f ? 0 : s >= 255.0f ? 255 : (u8) s;
        }
    }
}

static void write_i8_block(u8* dst, u16 w, u16 h, u16 bx, u16 by, const u8 pixels[64])
{
    const size_t tiles_per_row = (size_t) (w + 7u) / 8u;
    for (u16 r = 0; r < 8 && by + r < h; r++) {
        for (u16 c = 0; c < 8 && bx + c < w; c++) {
            const u16 x = (u16) (bx + c);
            const u16 y = (u16) (by + r);
            const size_t tile = (size_t) (y / 4u) * tiles_per_row + (size_t) (x / 8u);
            const size_t off = tile * 32u + (size_t) (y & 3u) * 8u + (size_t) (x & 7u);
            dst[off] = pixels[r * 8 + c];
        }
    }
}

static bool decode_and_write(BitReader* br, ThpCtx* ctx, size_t ci, u8* dst, u16 w, u16 h,
                             u16 x, u16 y)
{
    s16 coeff[64];
    if (!decode_block(br, ctx, ci, coeff)) {
        return false;
    }
    const QuantTable* qt = &ctx->quant[ctx->comp[ci].quant_table];
    if (!qt->valid) {
        return false;
    }
    u8 pixels[64];
    idct_block(coeff, qt, pixels);
    write_i8_block(dst, w, h, x, y, pixels);
    return true;
}

void THPInit(void) {}

s32 THPVideoDecode(const void* file, void* tileY, void* tileU, void* tileV, void* work)
{
    (void) work;
    if (file == NULL) {
        return THP_ERR_NO_INPUT;
    }
    if (tileY == NULL || tileU == NULL || tileV == NULL) {
        return THP_ERR_NO_OUTPUT;
    }

    ThpCtx ctx;
    memset(&ctx, 0, sizeof ctx);
    const s32 hdr = parse_headers((const u8*) file, &ctx);
    if (hdr != 0) {
        return hdr;
    }

    const u16 cw = (u16) ((ctx.width + 1u) / 2u);
    const u16 ch = (u16) ((ctx.height + 1u) / 2u);
    BitReader br = { .data = (const u8*) file, .bit_pos = ctx.scan_offset * 8u };
    const u16 mcu_cols = (u16) ((ctx.width + 15u) / 16u);
    const u16 mcu_rows = (u16) ((ctx.height + 15u) / 16u);
    u32 restart_cnt = 0;

    for (u16 my = 0; my < mcu_rows; my++) {
        for (u16 mx = 0; mx < mcu_cols; mx++) {
            const u16 lx = (u16) (mx * 16u);
            const u16 ly = (u16) (my * 16u);
            if (!decode_and_write(&br, &ctx, 0, (u8*) tileY, ctx.width, ctx.height, lx, ly) ||
                !decode_and_write(&br, &ctx, 0, (u8*) tileY, ctx.width, ctx.height,
                                  (u16) (lx + 8u), ly) ||
                !decode_and_write(&br, &ctx, 0, (u8*) tileY, ctx.width, ctx.height, lx,
                                  (u16) (ly + 8u)) ||
                !decode_and_write(&br, &ctx, 0, (u8*) tileY, ctx.width, ctx.height,
                                  (u16) (lx + 8u), (u16) (ly + 8u)) ||
                !decode_and_write(&br, &ctx, 1, (u8*) tileU, cw, ch, (u16) (mx * 8u),
                                  (u16) (my * 8u)) ||
                !decode_and_write(&br, &ctx, 2, (u8*) tileV, cw, ch, (u16) (mx * 8u),
                                  (u16) (my * 8u)))
            {
                return THP_ERR_BAD_SYNTAX;
            }
            if (ctx.restart_interval != 0 && ++restart_cnt == ctx.restart_interval) {
                br_align(&br);
                restart_cnt = 0;
                for (size_t i = 0; i < 3; i++) {
                    ctx.comp[i].pred_dc = 0;
                }
            }
        }
    }
    return 0;
}

/* ---- Melee's split THP interface ----------------------------------------- */

typedef struct HostThp {
    const void* frame;
} HostThp;

s32 THPDec_8032F8D4(u8* data, THPDec_8032FD40_Data* out)
{
    (void) data;
    memset(out, 0, sizeof(*out));
    return 1;
}

s32 THPDec_8032FD40(THPDec_8032FD40_Data* data, u16 num)
{
    (void) num;
    return data->val0 + (s32) sizeof(HostThp);
}

THPFileInfo* melee_THPVideoDecode(void* header, void* status_out,
                                  THPFileInfo* work, void* data,
                                  THPDec_8032FD40_Data* desc)
{
    (void) header;
    (void) desc;
    ((HostThp*) work)->frame = data;
    *(u8*) status_out = 0;
    return work;
}

static void decode_frame(THPFileInfo* work, void* y, void* u, void* v)
{
    if (work != NULL && ((HostThp*) work)->frame != NULL) {
        THPVideoDecode(((HostThp*) work)->frame, y, u, v, NULL);
    }
}

void THPDec_80331340(THPFileInfo* info, void* y, void* u, void* v)
{
    decode_frame(info, y, u, v);
}

void THPDec_803313D0(THPFileInfo* info, void* y, void* u, void* v, u32 width)
{
    (void) width;
    decode_frame(info, y, u, v);
}
