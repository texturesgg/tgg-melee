#ifndef SYSDOLPHIN_BASELIB_SPLINE_H
#define SYSDOLPHIN_BASELIB_SPLINE_H

#include <dat_macros.h>

#include <dolphin/mtx.h>

#include <dat_macros.h>

/// A spline of @c numcv knots. @c cv holds one control vertex per knot for
/// a type 0 (linear) spline, three per segment and one more for type 1
/// (Bezier), and two more than the knots for B-splines and cardinal splines
/// (types 2 and 3), which read four consecutive vertices per segment.
typedef struct HSD_Spline {
    /*  +0 */ u8 type;
    /*  +2 */ s16 numcv;
    /*  +4 */ f32 tension;
    /*  +8 */ Vec3* cv DAT_COUNT((type == 0) * numcv +
                                 (type == 1) * (3 * numcv - 2) +
                                 (type >= 2) * (numcv + 2));
    /*  +C */ f32 totalLength;
    /* +10 */ f32* segLength DAT_COUNT(numcv);
    /* +14 */ f32 (*segPoly)[5] DAT_COUNT(numcv - 1);
} HSD_Spline;

f32 splGetHelmite(f32, f32, f32, f32, f32, f32);
void splGetSplinePoint(Vec3*, HSD_Spline*, f32);
f32 splArcLengthGetParameter(HSD_Spline*, f32);
void splArcLengthPoint(Vec3*, HSD_Spline*, f32);

#endif
