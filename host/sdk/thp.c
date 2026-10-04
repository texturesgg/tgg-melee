/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * THP video decoding, used by lbMthp_8001F410 (movies) and lbMthp8001FAA0
 * (still images).
 *
 * The decomp's implementation (game/libs/dolphin/src/dolphin/thp/THPDec.c)
 * is the console player: it runs on the Gekko's paired-single and locked-cache
 * hardware and keeps 32-bit pointers in its work area, so it cannot be built
 * here. This is a baseline JPEG decoder with the same entry points. A THP
 * video frame is a JFIF baseline JPEG, YUV 4:2:0 (2x2 luma blocks per MCU),
 * and no byte stuffing in the entropy-coded data.
 *
 * THPVideoDecode reads a frame's headers into the work area; the decode of the
 * entropy-coded scan happens in THPDec_80331340 / THPDec_803313D0, which write
 * the Y, U and V planes the way the game's I8 textures read them: GX tiles of
 * 8x4 texels, 32 bytes each, in row-major tile order. U and V are half the
 * width and height of Y.
 */
#include <math.h>
#include <stdint.h>
#include <string.h>

#include <dolphin/thp/thp.h>

#define THP_ERR_SYNTAX 3
#define THP_ERR_PRECISION 10
#define THP_ERR_MARKER 11
#define THP_ERR_COMPONENTS 12
#define THP_ERR_SAMPLING 19

typedef struct HuffTab {
    uint8_t vals[256];
    int32_t mincode[17];
    int32_t maxcode[18];
    int32_t valptr[17];
    uint8_t valid;
} HuffTab;

typedef struct HostThp {
    uint32_t magic;
    int failed;
    uint16_t width;
    uint16_t height;
    uint16_t frame_w;
    uint16_t frame_h;
    uint16_t restart_interval;
    uint8_t ncomp;
    struct {
        uint8_t id, h, v, tq, td, ta;
    } comp[3];
    uint8_t quant_valid;
    uint16_t quant[4][64]; /* natural order */
    HuffTab huff[2][4];    /* [class][id] */
    const uint8_t* scan;

    /* bit reader */
    const uint8_t* p;
    uint32_t bits;
    int nbits;
} HostThp;

#define THP_MAGIC 0x54485044u

static const uint8_t zigzag[64] = {
    0,  1,  8,  16, 9,  2,  3,  10, 17, 24, 32, 25, 18, 11, 4,  5,
    12, 19, 26, 33, 40, 48, 41, 34, 27, 20, 13, 6,  7,  14, 21, 28,
    35, 42, 49, 56, 57, 50, 43, 36, 29, 22, 15, 23, 30, 37, 44, 51,
    58, 59, 52, 45, 38, 31, 39, 46, 53, 60, 61, 54, 47, 55, 62, 63};

static float cos_table[8][8]; /* [x][u] = c(u)/2 * cos((2x+1)u pi/16) */
static int cos_ready;

static HostThp* work_state(THPFileInfo* work)
{
    return (HostThp*) (((uintptr_t) work + 15) & ~(uintptr_t) 15);
}

void THPInit(void)
{
    if (cos_ready) {
        return;
    }
    for (int x = 0; x < 8; x++) {
        for (int u = 0; u < 8; u++) {
            double c = u == 0 ? sqrt(0.125) : 0.5;
            cos_table[x][u] = (float) (c * cos((2 * x + 1) * u * M_PI / 16.0));
        }
    }
    cos_ready = 1;
}

/* Reads the frame size and the subsampling out of a JPEG's headers. */
s32 THPDec_8032F8D4(u8* data, THPDec_8032FD40_Data* out)
{
    int valid = 0;

    memset(out, 0, 0xC);
    if (data[0] != 0xFF || data[1] != 0xD8) {
        return 0;
    }
    data += 2;

    for (;;) {
        u8 marker;
        if (*data++ != 0xFF) {
            return 0;
        }
        while (*data == 0xFF) {
            data++;
        }
        marker = *data++;

        if (marker == 0xC0) {
            u8 hs[3], vs[3];
            out->_pad = (u16) ((data[3] << 8) | data[4]);
            out->val1 = (u16) ((data[5] << 8) | data[6]);
            if (data[7] != 3) {
                return 0;
            }
            for (int i = 0; i < 3; i++) {
                hs[i] = data[9 + i * 3] >> 4;
                vs[i] = data[9 + i * 3] & 0xF;
            }
            data += 8 + 9;
            if (hs[1] == 0 || hs[2] == 0 || vs[1] == 0 || vs[2] == 0) {
                return 0;
            }
            if (hs[0] / hs[1] == 2 && hs[0] / hs[2] == 2) {
                if (vs[0] / vs[1] == 2 && vs[0] / vs[2] == 2) {
                    out->val2 = 4;
                } else if (vs[0] == vs[1] && vs[0] == vs[2]) {
                    out->val2 = 2;
                }
            } else if (hs[0] == hs[1] && hs[0] == hs[2]) {
                if (vs[0] == vs[1] && vs[0] == vs[2]) {
                    out->val2 = 1;
                }
            } else {
                return 0;
            }
        } else if (marker == 0xE0) {
            u16 length = (u16) ((data[0] << 8) | data[1]);
            if (memcmp(data + 2, "JFIF", 5) != 0) {
                return 0;
            }
            valid = 1;
            data += length;
        } else if (marker == 0xDA) {
            break;
        } else if (marker >= 0xC0 && marker <= 0xFE) {
            data += (data[0] << 8) | data[1];
        }

        if (out->val2 != 0 && valid) {
            break;
        }
    }
    return 1;
}

/* The work area size for a frame of the described size. */
s32 THPDec_8032FD40(THPDec_8032FD40_Data* data, u16 num)
{
    (void) num;
    if (data->val2 != 4) {
        return 0;
    }
    return data->val0 + (s32) sizeof(HostThp) + 16;
}

static int read_dqt(HostThp* t, const uint8_t** pp)
{
    const uint8_t* p = *pp;
    int len = (p[0] << 8) | p[1];
    const uint8_t* end = p + len;
    p += 2;
    while (p < end) {
        int pq = p[0] >> 4, tq = p[0] & 15;
        p++;
        if (tq > 3) {
            return THP_ERR_SYNTAX;
        }
        for (int i = 0; i < 64; i++) {
            if (pq) {
                t->quant[tq][zigzag[i]] = (uint16_t) ((p[0] << 8) | p[1]);
                p += 2;
            } else {
                t->quant[tq][zigzag[i]] = *p++;
            }
        }
        t->quant_valid |= 1 << tq;
    }
    *pp = end;
    return 0;
}

static int read_dht(HostThp* t, const uint8_t** pp)
{
    const uint8_t* p = *pp;
    int len = (p[0] << 8) | p[1];
    const uint8_t* end = p + len;
    p += 2;
    while (p < end) {
        int tc = p[0] >> 4, th = p[0] & 15;
        int counts[17], total = 0, code = 0, k = 0;
        HuffTab* h;
        if (tc > 1 || th > 3) {
            return THP_ERR_SYNTAX;
        }
        h = &t->huff[tc][th];
        p++;
        for (int i = 1; i <= 16; i++) {
            counts[i] = *p++;
            total += counts[i];
        }
        if (total > 256) {
            return THP_ERR_SYNTAX;
        }
        memcpy(h->vals, p, total);
        p += total;
        for (int i = 1; i <= 16; i++) {
            h->valptr[i] = k;
            h->mincode[i] = code;
            code += counts[i];
            k += counts[i];
            h->maxcode[i] = counts[i] ? code - 1 : -1;
            code <<= 1;
        }
        h->maxcode[17] = 0x7FFFFFFF;
        h->valid = 1;
    }
    *pp = end;
    return 0;
}

static int read_sof(HostThp* t, const uint8_t** pp)
{
    const uint8_t* p = *pp;
    int len = (p[0] << 8) | p[1];
    if (p[2] != 8) {
        return THP_ERR_PRECISION;
    }
    t->frame_h = (uint16_t) ((p[3] << 8) | p[4]);
    t->frame_w = (uint16_t) ((p[5] << 8) | p[6]);
    t->ncomp = p[7];
    if (t->ncomp != 3) {
        return THP_ERR_COMPONENTS;
    }
    for (int i = 0; i < 3; i++) {
        t->comp[i].id = p[8 + i * 3];
        t->comp[i].h = p[9 + i * 3] >> 4;
        t->comp[i].v = p[9 + i * 3] & 15;
        t->comp[i].tq = p[10 + i * 3] & 3;
    }
    if (t->comp[0].h != 2 || t->comp[0].v != 2 || t->comp[1].h != 1 ||
        t->comp[1].v != 1 || t->comp[2].h != 1 || t->comp[2].v != 1)
    {
        return THP_ERR_SAMPLING;
    }
    *pp = p + len;
    return 0;
}

static int read_sos(HostThp* t, const uint8_t** pp)
{
    const uint8_t* p = *pp;
    int len = (p[0] << 8) | p[1];
    if (p[2] != 3) {
        return THP_ERR_COMPONENTS;
    }
    for (int i = 0; i < 3; i++) {
        t->comp[i].td = (p[4 + i * 2] >> 4) & 3;
        t->comp[i].ta = p[4 + i * 2] & 3;
    }
    *pp = p + len;
    return 0;
}

/*
 * Reads the headers of one compressed frame into the work area. On a frame it
 * cannot read, *status_out is the error code and the work area is marked so
 * the decode functions leave the planes as they were.
 */
THPFileInfo* THPVideoDecode(void* header, void* status_out, THPFileInfo* work,
                            void* data, THPDec_8032FD40_Data* desc)
{
    HostThp* t = work_state(work);
    const uint8_t* p = data;
    const uint16_t* size = header;
    u8* status = status_out;
    int err = 0;
    (void) desc;

    THPInit();
    memset(t, 0, sizeof(*t));
    t->magic = THP_MAGIC;
    t->width = size[0];
    t->height = size[1];

    for (;;) {
        uint8_t marker;
        if (*p++ != 0xFF) {
            err = THP_ERR_SYNTAX;
            break;
        }
        while (*p == 0xFF) {
            p++;
        }
        marker = *p++;
        if (marker == 0xD8) {
            continue;
        } else if (marker == 0xC4) {
            err = read_dht(t, &p);
        } else if (marker == 0xC0) {
            err = read_sof(t, &p);
        } else if (marker == 0xDB) {
            err = read_dqt(t, &p);
        } else if (marker == 0xDD) {
            t->restart_interval = (uint16_t) ((p[2] << 8) | p[3]);
            p += (p[0] << 8) | p[1];
        } else if (marker == 0xDA) {
            err = read_sos(t, &p);
            t->scan = p;
            if (err == 0) {
                *status = 0;
                return work;
            }
        } else if ((marker >= 0xE0 && marker <= 0xFE)) {
            p += (p[0] << 8) | p[1];
        } else {
            err = THP_ERR_MARKER;
        }
        if (err) {
            break;
        }
    }

    t->failed = 1;
    *status = (u8) err;
    return work;
}

static int get_bit(HostThp* t)
{
    /* THP scans are not byte-stuffed: every byte is entropy-coded data. */
    if (t->nbits == 0) {
        t->bits = *t->p++;
        t->nbits = 8;
    }
    t->nbits--;
    return (t->bits >> t->nbits) & 1;
}

static int get_bits(HostThp* t, int n)
{
    int v = 0;
    while (n-- > 0) {
        v = (v << 1) | get_bit(t);
    }
    return v;
}

static int huff_decode(HostThp* t, const HuffTab* h)
{
    int code = 0;
    for (int len = 1; len <= 16; len++) {
        code = (code << 1) | get_bit(t);
        if (h->maxcode[len] >= 0 && code <= h->maxcode[len] &&
            code >= h->mincode[len])
        {
            return h->vals[h->valptr[len] + code - h->mincode[len]];
        }
    }
    t->failed = 1;
    return 0;
}

static int extend(int v, int n)
{
    return n && v < (1 << (n - 1)) ? v - (1 << n) + 1 : v;
}

static void decode_block(HostThp* t, int ci, int* pred, const uint16_t* q,
                         float* out /* 64, dequantized, natural order */)
{
    const HuffTab* dc = &t->huff[0][t->comp[ci].td];
    const HuffTab* ac = &t->huff[1][t->comp[ci].ta];
    int s, k;

    memset(out, 0, 64 * sizeof(float));
    s = huff_decode(t, dc);
    if (s > 11) {
        t->failed = 1;
        return;
    }
    *pred += extend(get_bits(t, s), s);
    out[0] = (float) (*pred * q[0]);
    for (k = 1; k < 64;) {
        int rs = huff_decode(t, ac);
        int r = rs >> 4;
        s = rs & 15;
        if (s == 0) {
            if (r != 15) {
                break;
            }
            k += 16;
            continue;
        }
        k += r;
        if (k > 63) {
            t->failed = 1;
            return;
        }
        out[zigzag[k]] = (float) (extend(get_bits(t, s), s) * q[zigzag[k]]);
        k++;
    }
}

static uint8_t clamp8(float v)
{
    int i = (int) lrintf(v + 128.0f);
    return (uint8_t) (i < 0 ? 0 : i > 255 ? 255 : i);
}

/* Inverse DCT of a dequantized block, written into the I8 tiles of a plane. */
static void idct_store(const float* in, uint8_t* plane, int pw, int ph, int x0,
                       int y0)
{
    float tmp[64];
    uint8_t px[64];

    for (int row = 0; row < 8; row++) {
        const float* r = in + row * 8;
        for (int x = 0; x < 8; x++) {
            float s = 0;
            for (int u = 0; u < 8; u++) {
                s += r[u] * cos_table[x][u];
            }
            tmp[row * 8 + x] = s;
        }
    }
    for (int x = 0; x < 8; x++) {
        for (int y = 0; y < 8; y++) {
            float s = 0;
            for (int v = 0; v < 8; v++) {
                s += tmp[v * 8 + x] * cos_table[y][v];
            }
            px[y * 8 + x] = clamp8(s);
        }
    }
    for (int y = 0; y < 8; y++) {
        int yy = y0 + y;
        if (yy >= ph) {
            break;
        }
        for (int x = 0; x < 8; x++) {
            int xx = x0 + x;
            if (xx >= pw) {
                break;
            }
            plane[(((yy >> 2) * (pw >> 3)) + (xx >> 3)) * 32 + (yy & 3) * 8 +
                  (xx & 7)] = px[y * 8 + x];
        }
    }
}

static void decode_scan(THPFileInfo* work, uint8_t* ty, uint8_t* tu,
                        uint8_t* tv)
{
    HostThp* t;
    float blk[64];
    int pred[3] = {0, 0, 0};
    int mcus_x, mcus_y, pw, ph, count = 0;

    if (work == NULL) {
        return;
    }
    t = work_state(work);
    if (t->magic != THP_MAGIC || t->failed || t->scan == NULL) {
        return;
    }
    for (int i = 0; i < 3; i++) {
        if (!(t->quant_valid & (1 << t->comp[i].tq)) ||
            !t->huff[0][t->comp[i].td].valid ||
            !t->huff[1][t->comp[i].ta].valid)
        {
            return;
        }
    }

    pw = t->width;
    ph = t->height;
    mcus_x = (t->frame_w + 15) / 16;
    mcus_y = (t->frame_h + 15) / 16;
    t->p = t->scan;
    t->nbits = 0;

    for (int my = 0; my < mcus_y && !t->failed; my++) {
        for (int mx = 0; mx < mcus_x && !t->failed; mx++) {
            if (t->restart_interval && count == t->restart_interval) {
                /* A restart interval byte-aligns the stream. */
                t->nbits = 0;
                pred[0] = pred[1] = pred[2] = 0;
                count = 0;
            }
            for (int b = 0; b < 4; b++) {
                decode_block(t, 0, &pred[0], t->quant[t->comp[0].tq], blk);
                idct_store(blk, ty, pw, ph, mx * 16 + (b & 1) * 8,
                           my * 16 + (b >> 1) * 8);
            }
            decode_block(t, 1, &pred[1], t->quant[t->comp[1].tq], blk);
            idct_store(blk, tu, pw / 2, ph / 2, mx * 8, my * 8);
            decode_block(t, 2, &pred[2], t->quant[t->comp[2].tq], blk);
            idct_store(blk, tv, pw / 2, ph / 2, mx * 8, my * 8);
            count++;
        }
    }
}

void THPDec_80331340(THPFileInfo* info, void* y, void* u, void* v)
{
    decode_scan(info, y, u, v);
}

void THPDec_803313D0(THPFileInfo* info, void* y, void* u, void* v, u32 width)
{
    (void) width; /* the frame header carries it */
    decode_scan(info, y, u, v);
}
