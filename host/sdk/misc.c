/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * SDK and runtime symbols with nothing behind them on a PC: cache
 * maintenance, the debug link to a host PC (MCC/FIO), stack bounds and a
 * few tables. Adapted from melee-pc's src/pc/misc.c (GPL-3.0-or-later).
 */
#include <dolphin/gx.h>
#include <dolphin/mcc.h>
#include <dolphin/os.h>

/* The CPU and GPU share memory coherently here */
void DCFlushRange(void* addr, u32 nBytes)
{
    (void) addr;
    (void) nBytes;
}

void DCInvalidateRange(void* addr, u32 nBytes)
{
    (void) addr;
    (void) nBytes;
}

void DCStoreRange(void* addr, u32 nBytes)
{
    (void) addr;
    (void) nBytes;
}

/* Stack bounds, used only by the debug stack-usage report */
unsigned char _stack_end[1];
unsigned char _stack_addr[1];

/* MSL float.c: the +NaN and +INF bit patterns */
int MSL_TrigF_80400770[] = { 0x7FFFFFFF };
int MSL_TrigF_80400774[] = { 0x7F800000 };

/* GXFrameBuf.c's progressive-scan render mode */
GXRenderModeObj GXNtsc480Prog = {
    VI_TVMODE_NTSC_PROG,
    640,
    480,
    480,
    40,
    0,
    640,
    480,
    VI_XFBMODE_SF,
    0,
    0,
    { 6, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6 },
    { 0, 0, 21, 22, 21, 0, 0 },
};

/* The host-PC debug link over EXI: never connected */

int MCCInit(enum MCC_EXI exiChannel, u8 timeout, MCC_CBSysEvent callback)
{
    (void) exiChannel;
    (void) timeout;
    (void) callback;
    return 0;
}

void MCCExit(void) {}

int MCCEnumDevices(MCC_CBEnumDevices callback)
{
    (void) callback;
    return 0;
}

u8 MCCGetFreeBlocks(enum MCC_MODE mode)
{
    (void) mode;
    return 0;
}

u8 MCCGetLastError(void)
{
    return 0;
}

int MCCGetConnectionStatus(enum MCC_CHANNEL chID, enum MCC_CONNECT* connect)
{
    (void) chID;
    (void) connect;
    return 0;
}

int MCCOpen(enum MCC_CHANNEL chID, u8 blockSize, MCC_CBEvent callback)
{
    (void) chID;
    (void) blockSize;
    (void) callback;
    return 0;
}

int MCCClose(enum MCC_CHANNEL chID)
{
    (void) chID;
    return 0;
}

int MCCNotify(enum MCC_CHANNEL chID, u32 notify)
{
    (void) chID;
    (void) notify;
    return 0;
}

int MCCRead(enum MCC_CHANNEL chID, u32 offset, void* data, long size,
            enum MCC_SYNC_STATE async)
{
    (void) chID;
    (void) offset;
    (void) data;
    (void) size;
    (void) async;
    return 0;
}

int MCCWrite(enum MCC_CHANNEL chID, u32 offset, void* data, long size,
             enum MCC_SYNC_STATE async)
{
    (void) chID;
    (void) offset;
    (void) data;
    (void) size;
    (void) async;
    return 0;
}

int MCCStreamOpen(enum MCC_CHANNEL chID, u8 blockSize)
{
    (void) chID;
    (void) blockSize;
    return 0;
}

int FIOInit(enum MCC_EXI exiChannel, enum MCC_CHANNEL chID, u8 blockSize)
{
    (void) exiChannel;
    (void) chID;
    (void) blockSize;
    return 0;
}

void FIOExit(void) {}

int FIOQuery(void)
{
    return 0;
}

int FIOFopen(const char* filename, u32 mode)
{
    (void) filename;
    (void) mode;
    return -1;
}

int FIOFclose(int handle)
{
    (void) handle;
    return 0;
}

u32 FIOFwrite(int handle, void* data, u32 size)
{
    (void) handle;
    (void) data;
    (void) size;
    return 0;
}

/* The TEV clamp mode isn't in aurora's GX; the game only sets the default */
void GXSetTevClampMode(int stage, int mode)
{
    (void) stage;
    (void) mode;
}

/* Copy clamping and the FIFO tuning token have nothing to set in aurora */

void GXSetCopyClamp(GXFBClamp clamp)
{
    (void) clamp;
}

void GXSetMisc(GXMiscToken token, u32 val)
{
    (void) token;
    (void) val;
}
