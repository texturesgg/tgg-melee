#include "sislib_font.h"

#ifdef TARGET_PC
/* sislib_font.inc is the debug font's pixel data, generated from the DOL by
 * the matching build and not in the decomp source. The port has no DOL, so
 * leave the atlas zeroed. */
TextGlyphTexture HSD_SisLib_FontAtlas[287] ATTRIBUTE_ALIGN(32);
#else
TextGlyphTexture HSD_SisLib_FontAtlas[] ATTRIBUTE_ALIGN(32) = {
#include <sysdolphin/baselib/sislib_font.inc>
};
#endif
