/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * The SDK's paired-single matrix and vector routines (aurora's psmtx.c)
 * against the console's results, for inputs where rounding each product on
 * its own (the plain C routines) gives other bits. The first case is worked
 * by hand; the others come from an exact model of the SDK's assembly:
 * rationals, rounded to float once per Gekko instruction, with frsqrte and
 * fres from their tables.
 */
#include <dolphin/mtx.h>

#include <stdint.h>
#include <stdio.h>
#include <string.h>

static int failures;

static float f(uint32_t bits)
{
    float v;
    memcpy(&v, &bits, sizeof(v));
    return v;
}

static void check(const char* what, const float* got, const uint32_t* want,
                  int n)
{
    for (int i = 0; i < n; i++) {
        uint32_t bits;
        memcpy(&bits, &got[i], sizeof(bits));
        if (bits != want[i]) {
            printf("%s[%d]: 0x%08X, want 0x%08X\n", what, i, bits, want[i]);
            failures++;
        }
    }
}

static void mtx(Mtx m, const uint32_t* bits)
{
    for (int i = 0; i < 12; i++) {
        m[i / 4][i % 4] = f(bits[i]);
    }
}

static void vec(Vec* v, const uint32_t* bits)
{
    v->x = f(bits[0]);
    v->y = f(bits[1]);
    v->z = f(bits[2]);
}

int main(void)
{
    {
        /* (1 + 2^-12)^2 - 1 is 2^-11 + 2^-24, which fmadds keeps; rounded
         * on its own the square is 1 + 2^-11 (a tie, to even) */
        const Vec a = { 1.0f + 0x1p-12f, 1.0f, 0.0f };
        const Vec b = { 1.0f + 0x1p-12f, -1.0f, 0.0f };
        const float got = PSVECDotProduct(&a, &b);
        check("dot by hand", &got, (const uint32_t[]) { 0x3A000400 }, 1);
    }
    {
        static const uint32_t a[12] = {
            0xBF34652F, 0xBFB2C3E6, 0x3F1A8E91, 0xBFDAE9A2,
            0x3E12F902, 0xBF0988D8, 0xBFE24DF7, 0x3CF3A773,
            0xBFECCD5E, 0xBE87E4C6, 0xBFDC3BE9, 0xBFD18E10,
        };
        static const uint32_t b[12] = {
            0xBE9A95AF, 0x3FA75929, 0xBFC09D08, 0xBF8DB39F,
            0x3F027DDB, 0x3FE53A1B, 0x3E9DE827, 0xBED39930,
            0x3FF3D7B6, 0xBFE82651, 0x3FB7892E, 0xBF5770AA,
        };
        static const uint32_t ab[12] = {
            0x3F26A790, 0xC0908E33, 0x3FBF6726, 0xBF5C6DFB,
            0xC06BDB76, 0x401BA7AB, 0xC03AAC52, 0x3FCA56A5,
            0xC036AF91, 0x3E67F30C, 0x3E70947D, 0x3FFBFA10,
        };
        Mtx ma, mb, out;
        mtx(ma, a);
        mtx(mb, b);
        PSMTXConcat(ma, mb, out);
        check("concat", &out[0][0], ab, 12);
        /* in place, as the game often calls it */
        PSMTXConcat(ma, mb, mb);
        check("concat in place", &mb[0][0], ab, 12);
    }
    {
        static const uint32_t m[12] = {
            0x3EAF3B0F, 0xBE3FC1BD, 0xBF4D09E1, 0x3F96B8E8,
            0x3F4BC532, 0xBF8305C8, 0x3E986B75, 0x3DCE68E6,
            0x3FC01206, 0x3F6AF3B5, 0xBF5926D8, 0x3FF5D97A,
        };
        static const uint32_t v[3] = { 0xBFC38CE2, 0xBEA7AF39, 0x3F83A7FA };
        Mtx mm;
        Vec vv, out;
        mtx(mm, m);
        vec(&vv, v);
        PSMTXMultVec(mm, &vv, &out);
        check("multvec", &out.x,
              (const uint32_t[]) { 0xBDDCD3B0, 0xBEF29844, 0xBFC5BC31 }, 3);
    }
    {
        static const uint32_t a[3] = { 0xBFBDC71E, 0xBF8138A1, 0xBEDF55C3 };
        static const uint32_t b[3] = { 0x3FBE2B05, 0xBFD6BE0C, 0xBE5020DF };
        Vec va, vb, out;
        vec(&va, a);
        vec(&vb, b);
        const float dot = PSVECDotProduct(&va, &vb);
        check("dot", &dot, (const uint32_t[]) { 0xBED73EA9 }, 1);
        PSVECCrossProduct(&va, &vb, &out);
        check("cross", &out.x,
              (const uint32_t[]) { 0xBF06D030, 0xBF730C41, 0x407F2F15 }, 3);
    }
    {
        /* frsqrte's estimate times itself: rounding the multiplier to 26
         * bits first, as the Gekko does, makes the length 0x402778C1;
         * without it, 0x402778C2 */
        static const uint32_t v[3] = { 0xBFE95FEC, 0x3EEA9008, 0xBFE8FD98 };
        Vec vv, out;
        vec(&vv, v);
        const float mag = PSVECMag(&vv);
        check("mag", &mag, (const uint32_t[]) { 0x402778C1 }, 1);
        PSVECNormalize(&vv, &out);
        check("normalize", &out.x,
              (const uint32_t[]) { 0xBF325EC4, 0x3E334733, 0xBF32139D }, 3);

        /* PSVECSquareDistance computes fmaf(dx, dx, dy*dy) + dz*dz:
         * dx = 1 + 2^-23, dy = 2^-12, dz = 0 gives 0x3F800003 fused vs
         * 0x3F800002 unfused. */
        const Vec sqa = { 1.0f + 0x1p-23f, 0x1p-12f, 0.0f };
        const Vec sqb = { 0.0f, 0.0f, 0.0f };
        const float sqd = PSVECSquareDistance(&sqa, &sqb);
        check("sqdist by hand", &sqd, (const uint32_t[]) { 0x3F800003 }, 1);

        /* Permuting v so (dx, dy, dz) = (v.z, v.x, v.y) gives the same
         * squared length as PSVECMag(&vv); 26-bit frC rounding yields
         * 0x402778C1 instead of 0x402778C2. */
        const Vec pa = { vv.z, vv.x, vv.y };
        const Vec pb = { 0.0f, 0.0f, 0.0f };
        const float dist = PSVECDistance(&pa, &pb);
        check("dist", &dist, (const uint32_t[]) { 0x402778C1 }, 1);

        /* Zero distance matches fsel(r, r, s) * s == 0.0f */
        const float zdist = PSVECDistance(&pa, &pa);
        check("dist zero", &zdist, (const uint32_t[]) { 0x00000000 }, 1);
    }
    {
        static const uint32_t m[12] = {
            0x3FBA5C2C, 0xBF62E597, 0xBEAD7905, 0xBF109E4B,
            0x3FC4B4EC, 0x3FEA5BBF, 0xBFB2BA7F, 0xBFA5C6CA,
            0xBF893CF3, 0xBF88882C, 0xBD765EE1, 0x3EB68662,
        };
        static const uint32_t inv[12] = {
            0x3ED4DC8F, 0xBDA3FFC1, 0xBEF73FDC, 0x3E9B4AAF,
            0xBED3883A, 0x3DEFFD24, 0xBEC9403A, 0x3D6F9BE2,
            0xBDAC656D, 0xBF2690D3, 0xBF8600B6, 0xBF045AFB,
        };
        Mtx mm, out;
        mtx(mm, m);
        if (PSMTXInverse(mm, out) != 1) {
            printf("inverse: singular\n");
            failures++;
        }
        check("inverse", &out[0][0], inv, 12);
    }
    {
        static const uint32_t q[4] = { 0xBF72F28D, 0xBFFDE771, 0xBEA5FF60,
                                       0xBF05E264 };
        static const uint32_t m[12] = {
            0xBF0CB40D, 0x3F283431, 0x3F041560, 0x00000000,
            0x3F498113, 0x3F1D3D52, 0x3D66A46D, 0x00000000,
            0xBE8F5022, 0x3EDFC746, 0xBF5AD1E7, 0x00000000,
        };
        const Quaternion qq = { f(q[0]), f(q[1]), f(q[2]), f(q[3]) };
        Mtx out;
        PSMTXQuat(out, &qq);
        check("quat", &out[0][0], m, 12);
    }

    if (failures == 0) {
        printf("sdk_mtx: ok\n");
    }
    return failures != 0;
}
