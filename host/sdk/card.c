/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * Dolphin CARD API backed by GCI folders on the host filesystem.
 *
 * Saves live at <data>/<region>/<Card A|Card B>/<maker>-<game>-<filename>.gci,
 * matching Dolphin's GCI-folder format (64-byte big-endian CARDDir header
 * followed by blockCount * 8192 payload bytes). Writes write the whole file to
 * a temporary sibling and atomically rename it into place.
 */
#include <dolphin/card.h>
#include <dolphin/os.h>

#include <SDL3/SDL_filesystem.h>
#include <SDL3/SDL_iostream.h>
#include <pthread.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "host.h"
#include "sdk/sdk.h"

enum {
    CARD_BLOCK_SIZE = 8192,
    CARD_HEADER_SIZE = 64,
    CARD_SIZE_MBIT = 128, /* 16 MB = 2048 blocks (2043 usable after 5 system blocks) */
    CARD_MBIT_TO_BLOCKS = 16,
    CARD_TOTAL_USABLE_BLOCKS = CARD_SIZE_MBIT * CARD_MBIT_TO_BLOCKS - CARD_NUM_SYSTEM_BLOCK,
};

typedef struct GciHeader {
    u8 game_name[4];
    u8 company[2];
    u8 pad0;
    u8 banner_format;
    char file_name[CARD_FILENAME_MAX];
    u32 time;
    u32 icon_addr;
    u16 icon_format;
    u16 icon_speed;
    u8 permission;
    u8 copy_times;
    u16 start_block;
    u16 block_count;
    u8 pad1[2];
    u32 comment_addr;
} GciHeader;

typedef struct GciEntry {
    GciHeader hdr;
    size_t file_size;
    char disk_name[64];
    bool deleted;
    bool opened;
    bool dirty;
    u8* image; /* buffered whole-file image while dirty */
} GciEntry;

typedef struct CardSlot {
    char folder_path[1056];
    char game[5];
    char maker[3];
    s32 error;
    s32 xferred;
    u16 encoding;
    GciEntry entries[CARD_MAX_FILE];
    int count;
} CardSlot;

typedef struct CardCompletion {
    CARDCallback callback;
    s32 chan;
    s32 result;
} CardCompletion;

static CardSlot g_slots[CARD_NUM_CHANS];
static bool g_initialized;
static bool g_fast_mode;
static char g_override_base_dir[1024];

static pthread_mutex_t g_comp_mutex = PTHREAD_MUTEX_INITIALIZER;
static CardCompletion* g_comps;
static size_t g_comp_head;
static size_t g_comp_tail;
static size_t g_comp_cap;

static u16 rd_be16(const u8* p)
{
    return (u16) ((u16) p[0] << 8 | p[1]);
}

static u32 rd_be32(const u8* p)
{
    return (u32) p[0] << 24 | (u32) p[1] << 16 | (u32) p[2] << 8 | p[3];
}

static void wr_be16(u8* p, u16 v)
{
    p[0] = (u8) (v >> 8);
    p[1] = (u8) v;
}

static void wr_be32(u8* p, u32 v)
{
    p[0] = (u8) (v >> 24);
    p[1] = (u8) (v >> 16);
    p[2] = (u8) (v >> 8);
    p[3] = (u8) v;
}

static void decode_gci_header(const u8 raw[CARD_HEADER_SIZE], GciHeader* h)
{
    memset(h, 0, sizeof(*h));
    memcpy(h->game_name, raw + 0x00, 4);
    memcpy(h->company, raw + 0x04, 2);
    h->pad0 = raw[0x06];
    h->banner_format = raw[0x07];
    memcpy(h->file_name, raw + 0x08, CARD_FILENAME_MAX);
    h->time = rd_be32(raw + 0x28);
    h->icon_addr = rd_be32(raw + 0x2C);
    h->icon_format = rd_be16(raw + 0x30);
    h->icon_speed = rd_be16(raw + 0x32);
    h->permission = raw[0x34];
    h->copy_times = raw[0x35];
    h->start_block = rd_be16(raw + 0x36);
    h->block_count = rd_be16(raw + 0x38);
    h->pad1[0] = raw[0x3A];
    h->pad1[1] = raw[0x3B];
    h->comment_addr = rd_be32(raw + 0x3C);
}

static void encode_gci_header(const GciHeader* h, u8 raw[CARD_HEADER_SIZE])
{
    memset(raw, 0, CARD_HEADER_SIZE);
    memcpy(raw + 0x00, h->game_name, 4);
    memcpy(raw + 0x04, h->company, 2);
    raw[0x06] = h->pad0;
    raw[0x07] = h->banner_format;
    memcpy(raw + 0x08, h->file_name, CARD_FILENAME_MAX);
    wr_be32(raw + 0x28, h->time);
    wr_be32(raw + 0x2C, h->icon_addr);
    wr_be16(raw + 0x30, h->icon_format);
    wr_be16(raw + 0x32, h->icon_speed);
    raw[0x34] = h->permission;
    raw[0x35] = h->copy_times;
    wr_be16(raw + 0x36, h->start_block);
    wr_be16(raw + 0x38, h->block_count);
    raw[0x3A] = h->pad1[0];
    raw[0x3B] = h->pad1[1];
    wr_be32(raw + 0x3C, h->comment_addr);
}

static const char* region_for_game(const char* game)
{
    if (game == NULL || strlen(game) != 4) {
        return "USA";
    }
    switch (game[3]) {
    case 'P':
        return "EUR";
    case 'J':
        return "JAP";
    default:
        return "USA";
    }
}

static bool format_gci_filename(const char game[4], const char maker[2],
                                const char* filename, size_t filename_len,
                                char out[64])
{
    if (filename_len == 0 || filename_len > CARD_FILENAME_MAX) {
        return false;
    }
    for (int i = 0; i < 4; i++) {
        if (game[i] == '\0') {
            return false;
        }
    }
    for (int i = 0; i < 2; i++) {
        if (maker[i] == '\0') {
            return false;
        }
    }
    for (size_t i = 0; i < filename_len; i++) {
        if (filename[i] == '\0') {
            return false;
        }
    }

    size_t pos = 0;
    out[pos++] = maker[0];
    out[pos++] = maker[1];
    out[pos++] = '-';
    for (int i = 0; i < 4; i++) {
        out[pos++] = game[i];
    }
    out[pos++] = '-';
    for (size_t i = 0; i < filename_len; i++) {
        out[pos++] = filename[i];
    }
    for (size_t i = 0; i < pos; i++) {
        unsigned char c = (unsigned char) out[i];
        if (c < 32 || strchr("<>:\"/\\|?*", (int) c) != NULL) {
            out[i] = '_';
        }
    }
    memcpy(out + pos, ".gci", 5);
    return true;
}

static bool join_path(char* dst, size_t cap, const char* dir, const char* name)
{
    int n = snprintf(dst, cap, "%s/%s", dir, name);
    return n > 0 && (size_t) n < cap;
}

static bool path_exists(const char* path)
{
    SDL_PathInfo info;
    return SDL_GetPathInfo(path, &info);
}

static bool path_is_dir(const char* path)
{
    SDL_PathInfo info;
    return SDL_GetPathInfo(path, &info) && info.type == SDL_PATHTYPE_DIRECTORY;
}

static bool create_dirs_recursive(const char* path)
{
    if (path == NULL || path[0] == '\0') {
        return false;
    }
    if (path_is_dir(path)) {
        return true;
    }
    char buf[1152];
    int n = snprintf(buf, sizeof(buf), "%s", path);
    if (n <= 0 || (size_t) n >= sizeof(buf)) {
        return false;
    }
    for (char* p = buf + 1; *p != '\0'; p++) {
        if (*p == '/' || *p == '\\') {
            /* Skip Windows drive root like "C:/" */
            if (p == buf + 2 && buf[1] == ':') {
                continue;
            }
            char saved = *p;
            *p = '\0';
            if (buf[0] != '\0' && !path_is_dir(buf)) {
                SDL_CreateDirectory(buf);
            }
            *p = saved;
        }
    }
    return path_is_dir(buf) || SDL_CreateDirectory(buf);
}

static bool read_whole_file(const char* path, u8** out_buf, size_t* out_size)
{
    SDL_IOStream* io = SDL_IOFromFile(path, "rb");
    if (io == NULL) {
        return false;
    }
    Sint64 sz = SDL_GetIOSize(io);
    if (sz < 0) {
        SDL_CloseIO(io);
        return false;
    }
    u8* buf = malloc((size_t) sz + 1);
    if (buf == NULL) {
        SDL_CloseIO(io);
        return false;
    }
    size_t got = 0;
    while (got < (size_t) sz) {
        size_t n = SDL_ReadIO(io, buf + got, (size_t) sz - got);
        if (n == 0) {
            break;
        }
        got += n;
    }
    SDL_CloseIO(io);
    if (got != (size_t) sz) {
        free(buf);
        return false;
    }
    *out_buf = buf;
    *out_size = (size_t) sz;
    return true;
}

static bool write_file_atomic(const char* path, const u8* data, size_t size)
{
    char tmp[1088];
    int n = snprintf(tmp, sizeof(tmp), "%s.tmp", path);
    if (n <= 0 || (size_t) n >= sizeof(tmp)) {
        return false;
    }
    SDL_IOStream* io = SDL_IOFromFile(tmp, "wb");
    if (io == NULL) {
        return false;
    }
    size_t written = 0;
    while (written < size) {
        size_t chunk = SDL_WriteIO(io, data + written, size - written);
        if (chunk == 0) {
            SDL_CloseIO(io);
            SDL_RemovePath(tmp);
            return false;
        }
        written += chunk;
    }
    if (!SDL_CloseIO(io)) {
        SDL_RemovePath(tmp);
        return false;
    }
    if (!SDL_RenamePath(tmp, path)) {
        SDL_RemovePath(tmp);
        return false;
    }
    return true;
}

static void defer_callback(CARDCallback cb, s32 chan, s32 result)
{
    if (cb == NULL) {
        return;
    }
    pthread_mutex_lock(&g_comp_mutex);
    size_t queued = g_comp_tail - g_comp_head;
    if (g_comp_tail == g_comp_cap) {
        if (g_comp_head > 0) {
            memmove(g_comps, g_comps + g_comp_head, queued * sizeof(*g_comps));
            g_comp_head = 0;
            g_comp_tail = queued;
        } else {
            size_t new_cap = g_comp_cap != 0 ? g_comp_cap * 2 : 16;
            CardCompletion* next = realloc(g_comps, new_cap * sizeof(*next));
            if (next != NULL) {
                g_comps = next;
                g_comp_cap = new_cap;
            }
        }
    }
    if (g_comp_tail < g_comp_cap) {
        g_comps[g_comp_tail++] = (CardCompletion) { cb, chan, result };
    }
    pthread_mutex_unlock(&g_comp_mutex);
    host_async_post();
}

int tgg_card_deliver(void)
{
    int delivered = 0;
    for (;;) {
        CardCompletion c;
        pthread_mutex_lock(&g_comp_mutex);
        if (g_comp_head == g_comp_tail) {
            g_comp_head = 0;
            g_comp_tail = 0;
            pthread_mutex_unlock(&g_comp_mutex);
            return delivered;
        }
        c = g_comps[g_comp_head++];
        pthread_mutex_unlock(&g_comp_mutex);
        delivered++;
        c.callback(c.chan, c.result);
    }
}

void tgg_card_set_base_dir(const char* dir)
{
    if (dir == NULL) {
        g_override_base_dir[0] = '\0';
    } else {
        snprintf(g_override_base_dir, sizeof(g_override_base_dir), "%s", dir);
    }
    /* Reset state so tests can re-init against a fresh temp directory */
    for (int i = 0; i < CARD_NUM_CHANS; i++) {
        for (int j = 0; j < g_slots[i].count; j++) {
            free(g_slots[i].entries[j].image);
        }
    }
    memset(g_slots, 0, sizeof(g_slots));
    g_initialized = false;
}

static void slot_clear(CardSlot* slot)
{
    for (int i = 0; i < slot->count; i++) {
        free(slot->entries[i].image);
        slot->entries[i].image = NULL;
    }
    slot->count = 0;
    slot->error = CARD_RESULT_NOCARD;
}

static SDL_EnumerationResult SDLCALL scan_gci_cb(void* userdata, const char* dirname,
                                                 const char* fname)
{
    CardSlot* slot = (CardSlot*) userdata;
    size_t flen = strlen(fname);
    if (flen < 13 || flen >= sizeof(slot->entries[0].disk_name) ||
        strcmp(fname + flen - 4, ".gci") != 0 || fname[2] != '-' || fname[7] != '-')
    {
        return SDL_ENUM_CONTINUE;
    }

    char full[1088];
    if (!join_path(full, sizeof(full), dirname, fname)) {
        return SDL_ENUM_CONTINUE;
    }
    SDL_PathInfo info;
    if (!SDL_GetPathInfo(full, &info) || info.type != SDL_PATHTYPE_FILE) {
        return SDL_ENUM_CONTINUE;
    }

    SDL_IOStream* io = SDL_IOFromFile(full, "rb");
    if (io == NULL) {
        return SDL_ENUM_CONTINUE;
    }
    u8 raw_hdr[CARD_HEADER_SIZE];
    size_t got = SDL_ReadIO(io, raw_hdr, CARD_HEADER_SIZE);
    SDL_CloseIO(io);
    if (got != CARD_HEADER_SIZE) {
        return SDL_ENUM_CONTINUE;
    }

    GciHeader hdr;
    decode_gci_header(raw_hdr, &hdr);

    size_t name_len = 0;
    while (name_len < CARD_FILENAME_MAX && hdr.file_name[name_len] != '\0') {
        name_len++;
    }
    char canonical[64];
    if (!format_gci_filename((const char*) hdr.game_name, (const char*) hdr.company,
                             hdr.file_name, name_len, canonical) ||
        strcmp(canonical, fname) != 0)
    {
        return SDL_ENUM_CONTINUE;
    }

    if (hdr.block_count == 0 ||
        (Uint64) info.size != CARD_HEADER_SIZE + (Uint64) hdr.block_count * CARD_BLOCK_SIZE)
    {
        return SDL_ENUM_CONTINUE;
    }
    if (slot->count >= CARD_MAX_FILE) {
        slot->error = CARD_RESULT_BROKEN;
        return SDL_ENUM_FAILURE;
    }

    GciEntry* e = &slot->entries[slot->count++];
    memset(e, 0, sizeof(*e));
    e->hdr = hdr;
    e->file_size = (size_t) info.size;
    snprintf(e->disk_name, sizeof(e->disk_name), "%s", fname);
    return SDL_ENUM_CONTINUE;
}

static bool slot_open(CardSlot* slot)
{
    slot_clear(slot);
    if (slot->folder_path[0] == '\0' || !path_is_dir(slot->folder_path)) {
        slot->error = CARD_RESULT_NOCARD;
        return false;
    }
    slot->error = CARD_RESULT_READY;
    if (!SDL_EnumerateDirectory(slot->folder_path, scan_gci_cb, slot)) {
        if (slot->error == CARD_RESULT_READY) {
            slot->error = CARD_RESULT_IOERROR;
        }
        return false;
    }
    return slot->error == CARD_RESULT_READY;
}

static GciEntry* slot_get_file(CardSlot* slot, s32 file_no)
{
    if (slot->error != CARD_RESULT_READY || file_no < 0 || file_no >= slot->count) {
        return NULL;
    }
    if (slot->entries[file_no].deleted) {
        return NULL;
    }
    return &slot->entries[file_no];
}

static s32 slot_find_file(const CardSlot* slot, const char* name)
{
    if (name == NULL || strlen(name) > CARD_FILENAME_MAX) {
        return -1;
    }
    for (int i = 0; i < slot->count; i++) {
        const GciEntry* e = &slot->entries[i];
        if (!e->deleted && memcmp(e->hdr.game_name, slot->game, 4) == 0 &&
            memcmp(e->hdr.company, slot->maker, 2) == 0 &&
            strncmp(e->hdr.file_name, name, CARD_FILENAME_MAX) == 0)
        {
            return i;
        }
    }
    return -1;
}

static s32 slot_commit(CardSlot* slot)
{
    if (slot->error != CARD_RESULT_READY) {
        return slot->error;
    }
    for (int i = 0; i < slot->count; i++) {
        GciEntry* e = &slot->entries[i];
        if (e->deleted || !e->dirty) {
            continue;
        }
        char full[1088];
        if (!join_path(full, sizeof(full), slot->folder_path, e->disk_name)) {
            return CARD_RESULT_IOERROR;
        }
        if (e->image == NULL) {
            size_t sz = 0;
            if (!read_whole_file(full, &e->image, &sz) || sz != e->file_size) {
                free(e->image);
                e->image = NULL;
                return CARD_RESULT_IOERROR;
            }
        }
        encode_gci_header(&e->hdr, e->image);
        bool ok = write_file_atomic(full, e->image, e->file_size);
        free(e->image);
        e->image = NULL;
        if (!ok) {
            return CARD_RESULT_IOERROR;
        }
        e->dirty = false;
    }
    return CARD_RESULT_READY;
}

static u32 banner_size(u8 fmt)
{
    switch (fmt & CARD_STAT_BANNER_MASK) {
    case CARD_STAT_BANNER_C8:
        return 96 * 32;
    case CARD_STAT_BANNER_RGB5A3:
        return 96 * 32 * 2;
    default:
        return 0;
    }
}

static u32 tlut_size(u8 fmt)
{
    return (fmt & CARD_STAT_BANNER_MASK) == CARD_STAT_BANNER_C8 ? 512 : 0;
}

static u32 icon_size(u16 fmt)
{
    switch (fmt & CARD_STAT_ICON_MASK) {
    case CARD_STAT_ICON_C8:
        return 32 * 32;
    case CARD_STAT_ICON_RGB5A3:
        return 32 * 32 * 2;
    default:
        return 0;
    }
}

/* ------------------------------------------------------------------------- */
/* Dolphin CARD API                                                          */
/* ------------------------------------------------------------------------- */

void CARDInit(const char* game, const char* maker)
{
    if (g_initialized) {
        return;
    }
    g_initialized = true;

    const char* base = g_override_base_dir[0] != '\0' ? g_override_base_dir : host_data_dir();
    const char* region = region_for_game(game);

    bool any_loaded = false;
    for (int i = 0; i < CARD_NUM_CHANS; i++) {
        CardSlot* slot = &g_slots[i];
        slot_clear(slot);
        if (game != NULL && strlen(game) == 4) {
            memcpy(slot->game, game, 4);
            slot->game[4] = '\0';
        }
        if (maker != NULL && strlen(maker) == 2) {
            memcpy(slot->maker, maker, 2);
            slot->maker[2] = '\0';
        }
        snprintf(slot->folder_path, sizeof(slot->folder_path), "%s/%s/Card %c",
                 base, region, i == 0 ? 'A' : 'B');
        if (slot_open(slot)) {
            any_loaded = true;
        }
    }

    /* Ensure Slot A exists on fresh installs so Melee always has a card ready. */
    if (!any_loaded && !path_exists(g_slots[0].folder_path)) {
        if (create_dirs_recursive(g_slots[0].folder_path)) {
            slot_open(&g_slots[0]);
        }
    }
}

void CARDSetGameAndMaker(s32 chan, const char* game, const char* maker)
{
    if (chan < 0 || chan >= CARD_NUM_CHANS) {
        return;
    }
    if (game != NULL && strlen(game) == 4) {
        memcpy(g_slots[chan].game, game, 4);
        g_slots[chan].game[4] = '\0';
    }
    if (maker != NULL && strlen(maker) == 2) {
        memcpy(g_slots[chan].maker, maker, 2);
        g_slots[chan].maker[2] = '\0';
    }
}

BOOL CARDGetFastMode(void)
{
    return g_fast_mode ? TRUE : FALSE;
}

BOOL CARDSetFastMode(BOOL enable)
{
    BOOL prev = g_fast_mode ? TRUE : FALSE;
    g_fast_mode = enable != 0;
    return prev;
}

int CARDProbe(s32 chan)
{
    if (chan < 0 || chan >= CARD_NUM_CHANS) {
        return CARD_RESULT_FATAL_ERROR;
    }
    return path_is_dir(g_slots[chan].folder_path) ? TRUE : FALSE;
}

s32 CARDProbeEx(s32 chan, s32* memSize, s32* sectorSize)
{
    if (chan < 0 || chan >= CARD_NUM_CHANS) {
        return CARD_RESULT_FATAL_ERROR;
    }
    if (!path_is_dir(g_slots[chan].folder_path)) {
        if (memSize != NULL) {
            *memSize = 0;
        }
        if (sectorSize != NULL) {
            *sectorSize = 0;
        }
        return CARD_RESULT_NOCARD;
    }
    if (memSize != NULL) {
        *memSize = CARD_SIZE_MBIT;
    }
    if (sectorSize != NULL) {
        *sectorSize = CARD_BLOCK_SIZE;
    }
    return CARD_RESULT_READY;
}

s32 CARDMount(s32 chan, void* workArea, CARDCallback detachCallback)
{
    (void) workArea;
    (void) detachCallback;
    if (chan < 0 || chan >= CARD_NUM_CHANS) {
        return CARD_RESULT_FATAL_ERROR;
    }
    if (!path_is_dir(g_slots[chan].folder_path)) {
        g_slots[chan].error = CARD_RESULT_NOCARD;
        return CARD_RESULT_NOCARD;
    }
    if (g_slots[chan].error == CARD_RESULT_NOCARD) {
        slot_open(&g_slots[chan]);
    }
    return g_slots[chan].error;
}

s32 CARDMountAsync(s32 chan, void* workArea, CARDCallback detachCallback,
                   CARDCallback attachCallback)
{
    (void) workArea;
    (void) detachCallback;
    if (chan < 0 || chan >= CARD_NUM_CHANS) {
        return CARD_RESULT_FATAL_ERROR;
    }
    if (g_slots[chan].error == CARD_RESULT_NOCARD && path_is_dir(g_slots[chan].folder_path)) {
        slot_open(&g_slots[chan]);
    }
    defer_callback(attachCallback, chan, g_slots[chan].error);
    return CARD_RESULT_READY;
}

s32 CARDUnmount(s32 chan)
{
    if (chan < 0 || chan >= CARD_NUM_CHANS) {
        return CARD_RESULT_FATAL_ERROR;
    }
    return CARD_RESULT_READY;
}

s32 CARDCheck(s32 chan)
{
    if (chan < 0 || chan >= CARD_NUM_CHANS) {
        return CARD_RESULT_FATAL_ERROR;
    }
    return g_slots[chan].error;
}

s32 CARDCheckAsync(s32 chan, CARDCallback callback)
{
    s32 res = CARDCheck(chan);
    if (res != CARD_RESULT_FATAL_ERROR) {
        defer_callback(callback, chan, res);
    }
    return res;
}

s32 CARDCheckEx(s32 chan, s32* xferBytes)
{
    (void) xferBytes;
    return CARDCheck(chan);
}

s32 CARDCheckExAsync(s32 chan, s32* xferBytes, CARDCallback callback)
{
    (void) xferBytes;
    return CARDCheckAsync(chan, callback);
}

s32 CARDGetResultCode(s32 chan)
{
    return CARDCheck(chan);
}

s32 CARDGetSectorSize(s32 chan, u32* size)
{
    if (chan < 0 || chan >= CARD_NUM_CHANS) {
        return CARD_RESULT_FATAL_ERROR;
    }
    if (size != NULL) {
        *size = CARD_BLOCK_SIZE;
    }
    return CARD_RESULT_READY;
}

s32 CARDGetEncoding(s32 chan, u16* encode)
{
    if (chan < 0 || chan >= CARD_NUM_CHANS) {
        return CARD_RESULT_FATAL_ERROR;
    }
    if (encode != NULL) {
        *encode = g_slots[chan].encoding;
    }
    return CARD_RESULT_READY;
}

s32 CARDGetSerialNo(s32 chan, u64* serialNo)
{
    if (chan < 0 || chan >= CARD_NUM_CHANS) {
        return CARD_RESULT_FATAL_ERROR;
    }
    if (serialNo != NULL) {
        *serialNo = 0;
    }
    return CARD_RESULT_READY;
}

s32 CARDGetXferredBytes(s32 chan)
{
    if (chan < 0 || chan >= CARD_NUM_CHANS) {
        return CARD_RESULT_FATAL_ERROR;
    }
    return g_slots[chan].xferred;
}

s32 CARDFreeBlocks(s32 chan, s32* byteNotUsed, s32* filesNotUsed)
{
    if (chan < 0 || chan >= CARD_NUM_CHANS) {
        return CARD_RESULT_FATAL_ERROR;
    }
    CardSlot* slot = &g_slots[chan];
    if (slot->error != CARD_RESULT_READY) {
        return slot->error;
    }
    s32 bytes = CARD_TOTAL_USABLE_BLOCKS * CARD_BLOCK_SIZE;
    s32 files = CARD_MAX_FILE;
    for (int i = 0; i < slot->count; i++) {
        if (!slot->entries[i].deleted) {
            bytes -= (s32) slot->entries[i].hdr.block_count * CARD_BLOCK_SIZE;
            files--;
        }
    }
    if (bytes < 0) {
        bytes = 0;
    }
    if (byteNotUsed != NULL) {
        *byteNotUsed = bytes;
    }
    if (filesNotUsed != NULL) {
        *filesNotUsed = files;
    }
    return CARD_RESULT_READY;
}

s32 CARDFormat(s32 chan)
{
    if (chan < 0 || chan >= CARD_NUM_CHANS) {
        return CARD_RESULT_FATAL_ERROR;
    }
    CardSlot* slot = &g_slots[chan];
    if (slot->folder_path[0] == '\0' || !create_dirs_recursive(slot->folder_path)) {
        return CARD_RESULT_IOERROR;
    }
    slot_open(slot);
    return slot->error;
}

s32 CARDFormatAsync(s32 chan, CARDCallback callback)
{
    s32 res = CARDFormat(chan);
    if (chan >= 0 && chan < CARD_NUM_CHANS) {
        defer_callback(callback, chan, res);
    }
    return res;
}

s32 CARDFastOpen(s32 chan, s32 fileNo, CARDFileInfo* fileInfo)
{
    if (chan < 0 || chan >= CARD_NUM_CHANS || fileInfo == NULL) {
        return CARD_RESULT_FATAL_ERROR;
    }
    CardSlot* slot = &g_slots[chan];
    if (slot->error != CARD_RESULT_READY) {
        return slot->error;
    }
    GciEntry* e = slot_get_file(slot, fileNo);
    if (e == NULL) {
        return CARD_RESULT_NOFILE;
    }
    e->opened = true;
    fileInfo->chan = chan;
    fileInfo->fileNo = fileNo;
    fileInfo->offset = 0;
    fileInfo->length = (s32) (e->hdr.block_count * CARD_BLOCK_SIZE);
    fileInfo->iBlock = e->hdr.start_block;
    return CARD_RESULT_READY;
}

s32 CARDOpen(s32 chan, const char* fileName, CARDFileInfo* fileInfo)
{
    if (chan < 0 || chan >= CARD_NUM_CHANS || fileName == NULL || fileInfo == NULL) {
        return CARD_RESULT_FATAL_ERROR;
    }
    CardSlot* slot = &g_slots[chan];
    if (slot->error != CARD_RESULT_READY) {
        return slot->error;
    }
    s32 idx = slot_find_file(slot, fileName);
    if (idx < 0) {
        return CARD_RESULT_NOFILE;
    }
    return CARDFastOpen(chan, idx, fileInfo);
}

s32 CARDClose(CARDFileInfo* fileInfo)
{
    if (fileInfo == NULL || fileInfo->chan < 0 || fileInfo->chan >= CARD_NUM_CHANS) {
        return CARD_RESULT_FATAL_ERROR;
    }
    GciEntry* e = slot_get_file(&g_slots[fileInfo->chan], fileInfo->fileNo);
    if (e == NULL || !e->opened) {
        return CARD_RESULT_NOFILE;
    }
    e->opened = false;
    return CARD_RESULT_READY;
}

s32 CARDCreate(s32 chan, const char* fileName, u32 size, CARDFileInfo* fileInfo)
{
    if (chan < 0 || chan >= CARD_NUM_CHANS || fileName == NULL || fileInfo == NULL) {
        return CARD_RESULT_FATAL_ERROR;
    }
    CardSlot* slot = &g_slots[chan];
    if (slot->error != CARD_RESULT_READY) {
        return slot->error;
    }
    size_t name_len = strlen(fileName);
    if (name_len > CARD_FILENAME_MAX) {
        return CARD_RESULT_NAMETOOLONG;
    }
    if (name_len == 0 || size == 0 || (size % CARD_BLOCK_SIZE) != 0) {
        return CARD_RESULT_FATAL_ERROR;
    }
    if (slot_find_file(slot, fileName) >= 0) {
        return CARD_RESULT_EXIST;
    }

    s32 free_bytes = 0, free_files = 0;
    CARDFreeBlocks(chan, &free_bytes, &free_files);
    if (free_files <= 0) {
        return CARD_RESULT_NOENT;
    }
    if (size > (u32) free_bytes) {
        return CARD_RESULT_INSSPACE;
    }

    char disk_name[64];
    if (!format_gci_filename(slot->game, slot->maker, fileName, name_len, disk_name)) {
        return CARD_RESULT_FATAL_ERROR;
    }
    char full[1088];
    if (!join_path(full, sizeof(full), slot->folder_path, disk_name)) {
        return CARD_RESULT_IOERROR;
    }
    if (path_exists(full)) {
        return CARD_RESULT_EXIST;
    }

    GciHeader hdr;
    memset(&hdr, 0, sizeof(hdr));
    memcpy(hdr.game_name, slot->game, 4);
    memcpy(hdr.company, slot->maker, 2);
    memcpy(hdr.file_name, fileName, name_len);
    hdr.time = (u32) OSTicksToSeconds(OSGetTime());
    hdr.icon_addr = UINT32_MAX;
    hdr.icon_speed = 1;
    hdr.permission = CARD_ATTR_PUBLIC;
    hdr.start_block = CARD_NUM_SYSTEM_BLOCK;
    hdr.block_count = (u16) (size / CARD_BLOCK_SIZE);
    hdr.comment_addr = UINT32_MAX;

    size_t total = CARD_HEADER_SIZE + size;
    u8* buf = calloc(1, total);
    if (buf == NULL) {
        return CARD_RESULT_IOERROR;
    }
    encode_gci_header(&hdr, buf);
    bool ok = write_file_atomic(full, buf, total);
    free(buf);
    if (!ok) {
        return CARD_RESULT_IOERROR;
    }

    int idx = -1;
    for (int i = 0; i < slot->count; i++) {
        if (slot->entries[i].deleted) {
            idx = i;
            break;
        }
    }
    if (idx < 0) {
        idx = slot->count++;
    }
    GciEntry* e = &slot->entries[idx];
    memset(e, 0, sizeof(*e));
    e->hdr = hdr;
    e->file_size = total;
    snprintf(e->disk_name, sizeof(e->disk_name), "%s", disk_name);
    e->opened = true;

    fileInfo->chan = chan;
    fileInfo->fileNo = idx;
    fileInfo->offset = 0;
    fileInfo->length = (s32) size;
    fileInfo->iBlock = hdr.start_block;
    return CARD_RESULT_READY;
}

s32 CARDCreateAsync(s32 chan, const char* fileName, u32 size, CARDFileInfo* fileInfo,
                    CARDCallback callback)
{
    s32 res = CARDCreate(chan, fileName, size, fileInfo);
    if (chan >= 0 && chan < CARD_NUM_CHANS) {
        defer_callback(callback, chan, res);
    }
    return res;
}

s32 CARDFastDelete(s32 chan, s32 fileNo)
{
    if (chan < 0 || chan >= CARD_NUM_CHANS) {
        return CARD_RESULT_FATAL_ERROR;
    }
    CardSlot* slot = &g_slots[chan];
    GciEntry* e = slot_get_file(slot, fileNo);
    if (e == NULL) {
        return slot->error == CARD_RESULT_READY ? CARD_RESULT_NOFILE : slot->error;
    }
    char src[1088], del_dir[1088], dst[1152];
    if (!join_path(src, sizeof(src), slot->folder_path, e->disk_name) ||
        !join_path(del_dir, sizeof(del_dir), slot->folder_path, "_deleted") ||
        !join_path(dst, sizeof(dst), del_dir, e->disk_name))
    {
        return CARD_RESULT_IOERROR;
    }
    if (!SDL_CreateDirectory(del_dir) || !SDL_RenamePath(src, dst)) {
        if (!SDL_RemovePath(src)) {
            return CARD_RESULT_IOERROR;
        }
    }
    free(e->image);
    e->image = NULL;
    e->opened = false;
    e->dirty = false;
    e->deleted = true;
    return CARD_RESULT_READY;
}

s32 CARDFastDeleteAsync(s32 chan, s32 fileNo, CARDCallback callback)
{
    s32 res = CARDFastDelete(chan, fileNo);
    if (chan >= 0 && chan < CARD_NUM_CHANS) {
        defer_callback(callback, chan, res);
    }
    return res;
}

s32 CARDDelete(s32 chan, const char* fileName)
{
    if (chan < 0 || chan >= CARD_NUM_CHANS || fileName == NULL) {
        return CARD_RESULT_FATAL_ERROR;
    }
    CardSlot* slot = &g_slots[chan];
    if (slot->error != CARD_RESULT_READY) {
        return slot->error;
    }
    s32 idx = slot_find_file(slot, fileName);
    if (idx < 0) {
        return CARD_RESULT_NOFILE;
    }
    return CARDFastDelete(chan, idx);
}

s32 CARDDeleteAsync(s32 chan, const char* fileName, CARDCallback callback)
{
    s32 res = CARDDelete(chan, fileName);
    if (chan >= 0 && chan < CARD_NUM_CHANS) {
        defer_callback(callback, chan, res);
    }
    return res;
}

s32 CARDRename(s32 chan, const char* oldName, const char* newName)
{
    if (chan < 0 || chan >= CARD_NUM_CHANS || oldName == NULL || newName == NULL) {
        return CARD_RESULT_FATAL_ERROR;
    }
    CardSlot* slot = &g_slots[chan];
    if (slot->error != CARD_RESULT_READY) {
        return slot->error;
    }
    size_t new_len = strlen(newName);
    if (new_len > CARD_FILENAME_MAX) {
        return CARD_RESULT_NAMETOOLONG;
    }
    s32 idx = slot_find_file(slot, oldName);
    if (idx < 0) {
        return CARD_RESULT_NOFILE;
    }
    if (slot_find_file(slot, newName) >= 0) {
        return CARD_RESULT_EXIST;
    }

    char new_disk[64];
    if (!format_gci_filename(slot->game, slot->maker, newName, new_len, new_disk)) {
        return CARD_RESULT_FATAL_ERROR;
    }
    GciEntry* e = &slot->entries[idx];
    char src[1088], dst[1088];
    if (!join_path(src, sizeof(src), slot->folder_path, e->disk_name) ||
        !join_path(dst, sizeof(dst), slot->folder_path, new_disk))
    {
        return CARD_RESULT_IOERROR;
    }
    if (strcmp(src, dst) != 0 && path_exists(dst)) {
        return CARD_RESULT_EXIST;
    }

    u8* contents = NULL;
    size_t sz = 0;
    if (!read_whole_file(src, &contents, &sz) || sz != e->file_size) {
        free(contents);
        return CARD_RESULT_IOERROR;
    }
    GciHeader next_hdr = e->hdr;
    memset(next_hdr.file_name, 0, sizeof(next_hdr.file_name));
    memcpy(next_hdr.file_name, newName, new_len);
    encode_gci_header(&next_hdr, contents);
    bool ok = write_file_atomic(dst, contents, sz);
    free(contents);
    if (!ok) {
        return CARD_RESULT_IOERROR;
    }
    if (strcmp(src, dst) != 0) {
        SDL_RemovePath(src);
    }
    e->hdr = next_hdr;
    snprintf(e->disk_name, sizeof(e->disk_name), "%s", new_disk);
    e->dirty = false;
    return CARD_RESULT_READY;
}

s32 CARDRenameAsync(s32 chan, const char* oldName, const char* newName, CARDCallback callback)
{
    s32 res = CARDRename(chan, oldName, newName);
    if (chan >= 0 && chan < CARD_NUM_CHANS) {
        defer_callback(callback, chan, res);
    }
    return res;
}

s32 CARDGetStatus(s32 chan, s32 fileNo, CARDStat* stat)
{
    if (chan < 0 || chan >= CARD_NUM_CHANS || stat == NULL) {
        return CARD_RESULT_FATAL_ERROR;
    }
    CardSlot* slot = &g_slots[chan];
    GciEntry* e = slot_get_file(slot, fileNo);
    if (e == NULL) {
        return slot->error == CARD_RESULT_READY ? CARD_RESULT_NOFILE : slot->error;
    }
    const GciHeader* h = &e->hdr;
    memset(stat, 0, sizeof(*stat));
    memcpy(stat->fileName, h->file_name, CARD_FILENAME_MAX);
    stat->length = (u32) h->block_count * CARD_BLOCK_SIZE;
    stat->time = h->time;
    memcpy(stat->gameName, h->game_name, 4);
    memcpy(stat->company, h->company, 2);
    stat->bannerFormat = h->banner_format;
    stat->iconAddr = h->icon_addr;
    stat->iconFormat = h->icon_format;
    stat->iconSpeed = h->icon_speed;
    stat->commentAddr = h->comment_addr;

    if (h->icon_addr == UINT32_MAX) {
        stat->offsetBanner = UINT32_MAX;
        stat->offsetBannerTlut = UINT32_MAX;
        for (int i = 0; i < CARD_ICON_MAX; i++) {
            stat->offsetIcon[i] = UINT32_MAX;
        }
        stat->offsetIconTlut = UINT32_MAX;
        stat->offsetData =
            (h->comment_addr != UINT32_MAX &&
             h->comment_addr <= UINT32_MAX - CARD_COMMENT_SIZE)
                ? h->comment_addr + CARD_COMMENT_SIZE
                : 0;
    } else {
        u32 cur = h->icon_addr;
        stat->offsetBanner = cur;
        cur += banner_size(h->banner_format);
        stat->offsetBannerTlut = cur;
        cur += tlut_size(h->banner_format);
        bool palette = false;
        for (int i = 0; i < CARD_ICON_MAX; i++) {
            stat->offsetIcon[i] = cur;
            u16 fmt = CARDGetIconFormat(stat, i);
            if (fmt == CARD_STAT_ICON_C8) {
                palette = true;
            }
            cur += icon_size(fmt);
        }
        if (palette) {
            stat->offsetIconTlut = cur;
            cur += 512;
        } else {
            stat->offsetIconTlut = UINT32_MAX;
        }
        stat->offsetData = cur;
    }
    return CARD_RESULT_READY;
}

s32 CARDSetStatus(s32 chan, s32 fileNo, const CARDStat* stat)
{
    if (chan < 0 || chan >= CARD_NUM_CHANS || stat == NULL) {
        return CARD_RESULT_FATAL_ERROR;
    }
    CardSlot* slot = &g_slots[chan];
    GciEntry* e = slot_get_file(slot, fileNo);
    if (e == NULL) {
        return slot->error == CARD_RESULT_READY ? CARD_RESULT_NOFILE : slot->error;
    }
    e->hdr.banner_format = stat->bannerFormat;
    e->hdr.icon_addr = stat->iconAddr;
    e->hdr.icon_format = stat->iconFormat;
    e->hdr.icon_speed = stat->iconSpeed;
    e->hdr.comment_addr = stat->commentAddr;
    e->dirty = true;
    return slot_commit(slot);
}

s32 CARDSetStatusAsync(s32 chan, s32 fileNo, const CARDStat* stat, CARDCallback callback)
{
    s32 res = CARDSetStatus(chan, fileNo, stat);
    if (chan >= 0 && chan < CARD_NUM_CHANS) {
        defer_callback(callback, chan, res);
    }
    return res;
}

s32 CARDRead(const CARDFileInfo* fileInfo, void* addr, s32 length, s32 offset)
{
    if (fileInfo == NULL || addr == NULL || length < 0 || offset < 0 ||
        fileInfo->chan < 0 || fileInfo->chan >= CARD_NUM_CHANS)
    {
        return CARD_RESULT_FATAL_ERROR;
    }
    if (length > 0) {
        host_track_touch(addr, (size_t) length);
    }
    CardSlot* slot = &g_slots[fileInfo->chan];
    GciEntry* e = slot_get_file(slot, fileInfo->fileNo);
    if (e == NULL || !e->opened) {
        return CARD_RESULT_NOCARD;
    }
    size_t data_size = e->file_size - CARD_HEADER_SIZE;
    if ((size_t) offset > data_size || (size_t) length > data_size - (size_t) offset) {
        return CARD_RESULT_LIMIT;
    }
    if (e->image != NULL) {
        memcpy(addr, e->image + CARD_HEADER_SIZE + offset, (size_t) length);
        slot->xferred = length;
        return CARD_RESULT_READY;
    }
    char full[1088];
    if (!join_path(full, sizeof(full), slot->folder_path, e->disk_name)) {
        return CARD_RESULT_IOERROR;
    }
    SDL_IOStream* io = SDL_IOFromFile(full, "rb");
    if (io == NULL) {
        return CARD_RESULT_NOFILE;
    }
    if (SDL_SeekIO(io, (Sint64) CARD_HEADER_SIZE + offset, SDL_IO_SEEK_SET) < 0) {
        SDL_CloseIO(io);
        return CARD_RESULT_IOERROR;
    }
    size_t got = 0;
    while (got < (size_t) length) {
        size_t n = SDL_ReadIO(io, (u8*) addr + got, (size_t) length - got);
        if (n == 0) {
            break;
        }
        got += n;
    }
    SDL_CloseIO(io);
    if (got != (size_t) length) {
        return CARD_RESULT_IOERROR;
    }
    slot->xferred = length;
    return CARD_RESULT_READY;
}

s32 CARDReadAsync(const CARDFileInfo* fileInfo, void* addr, s32 length, s32 offset,
                  CARDCallback callback)
{
    s32 res = CARDRead(fileInfo, addr, length, offset);
    if (fileInfo != NULL && fileInfo->chan >= 0 && fileInfo->chan < CARD_NUM_CHANS) {
        defer_callback(callback, fileInfo->chan, res);
    }
    return res;
}

s32 CARDWrite(const CARDFileInfo* fileInfo, const void* addr, s32 length, s32 offset)
{
    if (fileInfo == NULL || addr == NULL || length < 0 || offset < 0 ||
        fileInfo->chan < 0 || fileInfo->chan >= CARD_NUM_CHANS)
    {
        return CARD_RESULT_FATAL_ERROR;
    }
    CardSlot* slot = &g_slots[fileInfo->chan];
    GciEntry* e = slot_get_file(slot, fileInfo->fileNo);
    if (e == NULL || !e->opened) {
        return CARD_RESULT_NOCARD;
    }
    size_t data_size = e->file_size - CARD_HEADER_SIZE;
    if ((size_t) offset > data_size || (size_t) length > data_size - (size_t) offset) {
        return CARD_RESULT_LIMIT;
    }
    if (e->image == NULL) {
        char full[1088];
        size_t sz = 0;
        if (!join_path(full, sizeof(full), slot->folder_path, e->disk_name) ||
            !read_whole_file(full, &e->image, &sz) || sz != e->file_size)
        {
            free(e->image);
            e->image = NULL;
            return CARD_RESULT_IOERROR;
        }
    }
    memcpy(e->image + CARD_HEADER_SIZE + offset, addr, (size_t) length);
    e->dirty = true;
    s32 res = slot_commit(slot);
    if (res == CARD_RESULT_READY) {
        slot->xferred = length;
    }
    return res;
}

s32 CARDWriteAsync(const CARDFileInfo* fileInfo, const void* addr, s32 length, s32 offset,
                   CARDCallback callback)
{
    s32 res = CARDWrite(fileInfo, addr, length, offset);
    if (fileInfo != NULL && fileInfo->chan >= 0 && fileInfo->chan < CARD_NUM_CHANS) {
        defer_callback(callback, fileInfo->chan, res);
    }
    return res;
}

s32 CARDCancel(CARDFileInfo* fileInfo)
{
    (void) fileInfo;
    return CARD_RESULT_READY;
}
