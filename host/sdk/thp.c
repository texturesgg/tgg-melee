/* Melee's THP entry points over aurora's decoder.
 *
 * The game calls the SDK's older split interface: parse the header into a
 * context, size a work buffer, bind a frame to it (THPVideoDecode), then fill
 * the planes (THPDec_80331340 / THPDec_803313D0). aurora decodes a frame in
 * one call, THPVideoDecode(file, tileY, tileU, tileV, work), so the game's
 * THPVideoDecode is renamed melee_THPVideoDecode by host/dolphin/thp/thp.h
 * (aurora's keeps the SDK name) and only remembers the frame in the work
 * buffer; the plane-filling calls hand it to aurora.
 */
#include <string.h>

#include <dolphin/thp/thp.h>

/* aurora's decoder, dolphin/thp.h */
#undef THPVideoDecode
s32 THPVideoDecode(const void* file, void* tileY, void* tileU, void* tileV,
                   void* work);

typedef struct HostThp {
    const void* frame;
} HostThp;

/* Context for a frame; aurora reads everything from the frame itself. */
s32 THPDec_8032F8D4(u8* data, THPDec_8032FD40_Data* out)
{
    (void) data;
    memset(out, 0, sizeof(*out));
    return 1;
}

/* The work area size. */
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

static void decode(THPFileInfo* work, void* y, void* u, void* v)
{
    if (work != NULL && ((HostThp*) work)->frame != NULL) {
        THPVideoDecode(((HostThp*) work)->frame, y, u, v, NULL);
    }
}

void THPDec_80331340(THPFileInfo* info, void* y, void* u, void* v)
{
    decode(info, y, u, v);
}

void THPDec_803313D0(THPFileInfo* info, void* y, void* u, void* v, u32 width)
{
    (void) width; /* the frame header carries it */
    decode(info, y, u, v);
}
