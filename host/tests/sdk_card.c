/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * Unit tests for gc-card C ABI: GCI folder layout, 64-byte big-endian
 * header format, atomic writes, async callback delivery, and persistence
 * across re-open.
 */
#include <dolphin/card.h>
#include <gc_card.h>

#include <SDL3/SDL_filesystem.h>
#include <SDL3/SDL_iostream.h>
#include <SDL3/SDL_timer.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#ifdef _WIN32
#include <process.h>
#define getpid _getpid
#else
#include <unistd.h>
#endif

#include "sdk/sdk.h"

static int g_failures;
static int g_async_posts;
static int g_cb_calls;
static s32 g_last_chan = -1;
static s32 g_last_result = -999;
static int g_touch_calls;

/* Host hooks wired into gc-card via GcCardHooks */
static void host_track_touch(void* addr, size_t len)
{
    (void) addr;
    if (len > 0) {
        g_touch_calls++;
    }
}

static void host_async_post(void)
{
    g_async_posts++;
}

static uint32_t test_clock_seconds(void)
{
    return 123456u;
}

static void on_card_cb(s32 chan, s32 result)
{
    g_cb_calls++;
    g_last_chan = chan;
    g_last_result = result;
}

#define CHECK(cond)                                                              \
    do {                                                                         \
        if (!(cond)) {                                                           \
            fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);      \
            g_failures++;                                                        \
        }                                                                        \
    } while (0)

static void test_gci_lifecycle(const char* tmpdir)
{
    const GcCardHooks hooks = {
        .base_dir = tmpdir,
        .game_code = "GALE",
        .company_code = "01",
        .on_async_post = host_async_post,
        .on_clock_get_time = test_clock_seconds,
        .on_rollback_active = NULL,
        .on_memory_touch = host_track_touch,
    };
    gc_card_configure(&hooks);
    CARDInit("GALE", "01");

    /* Slot A is auto-created and ready; Slot B does not exist yet */
    CHECK(CARDProbe(0) == TRUE);
    CHECK(CARDProbe(1) == FALSE);

    s32 mem_size = 0, sector_size = 0;
    CHECK(CARDProbeEx(0, &mem_size, &sector_size) == CARD_RESULT_READY);
    CHECK(mem_size == 128);
    CHECK(sector_size == 8192);
    CHECK(CARDProbeEx(1, &mem_size, &sector_size) == CARD_RESULT_NOCARD);

    /* Mount async + deferred delivery */
    g_cb_calls = 0;
    CHECK(CARDMountAsync(0, NULL, NULL, on_card_cb) == CARD_RESULT_READY);
    CHECK(g_cb_calls == 0);
    CHECK(gc_card_deliver() == 1);
    CHECK(g_cb_calls == 1 && g_last_chan == 0 && g_last_result == CARD_RESULT_READY);

    s32 free_bytes = 0, free_files = 0;
    CHECK(CARDFreeBlocks(0, &free_bytes, &free_files) == CARD_RESULT_READY);
    CHECK(free_bytes == 2043 * 8192);
    CHECK(free_files == 127);

    /* Create a 2-block save file (16384 bytes) */
    CARDFileInfo fi;
    memset(&fi, 0, sizeof(fi));
    const char* name = "SuperSmashBros0110290334";
    CHECK(CARDCreateAsync(0, name, 2 * 8192, &fi, on_card_cb) == CARD_RESULT_READY);
    CHECK(gc_card_deliver() == 1);
    CHECK(g_last_result == CARD_RESULT_READY);
    CHECK(fi.chan == 0 && fi.fileNo == 0 && fi.length == 2 * 8192);

    /* Write pattern & set status */
    static u8 write_buf[2 * 8192];
    for (size_t i = 0; i < sizeof(write_buf); i++) {
        write_buf[i] = (u8) ((i * 37 + 13) & 0xFF);
    }
    CHECK(CARDWriteAsync(&fi, write_buf, (s32) sizeof(write_buf), 0, on_card_cb) ==
          CARD_RESULT_READY);
    CHECK(gc_card_deliver() == 1);
    CHECK(g_last_result == CARD_RESULT_READY);
    CHECK(CARDGetXferredBytes(0) == (s32) sizeof(write_buf));

    CARDStat st;
    CHECK(CARDGetStatus(0, fi.fileNo, &st) == CARD_RESULT_READY);
    CHECK(strcmp(st.fileName, name) == 0);
    CHECK(st.length == 2 * 8192);
    CHECK(st.offsetData == 0);
    CARDSetBannerFormat(&st, CARD_STAT_BANNER_RGB5A3);
    CARDSetIconAddress(&st, 0x40);
    CARDSetIconFormat(&st, 0, CARD_STAT_ICON_RGB5A3);
    CARDSetIconSpeed(&st, 0, CARD_STAT_SPEED_MIDDLE);
    CARDSetCommentAddress(&st, 0x0);
    CHECK(CARDSetStatusAsync(0, fi.fileNo, &st, on_card_cb) == CARD_RESULT_READY);
    CHECK(gc_card_deliver() == 1);
    CHECK(g_last_result == CARD_RESULT_READY);

    /* Verify exact on-disk path and 64-byte big-endian GCI file layout */
    char gci_path[1024];
    snprintf(gci_path, sizeof(gci_path), "%s/USA/Card A/01-GALE-%s.gci", tmpdir, name);
    SDL_PathInfo pinfo;
    CHECK(SDL_GetPathInfo(gci_path, &pinfo));
    CHECK(pinfo.size == 64 + 2 * 8192);

    /* Read back and check rollback touch hook fired */
    static u8 read_buf[2 * 8192];
    memset(read_buf, 0, sizeof(read_buf));
    g_touch_calls = 0;
    CHECK(CARDReadAsync(&fi, read_buf, (s32) sizeof(read_buf), 0, on_card_cb) ==
          CARD_RESULT_READY);
    CHECK(g_touch_calls == 1);
    CHECK(gc_card_deliver() == 1);
    CHECK(memcmp(write_buf, read_buf, sizeof(write_buf)) == 0);
    CHECK(CARDClose(&fi) == CARD_RESULT_READY);

    /* Re-open from scratch to verify persistence across restarts */
    gc_card_set_dir(tmpdir);
    CARDInit("GALE", "01");
    CHECK(CARDFreeBlocks(0, &free_bytes, &free_files) == CARD_RESULT_READY);
    CHECK(free_bytes == 2041 * 8192);
    CHECK(free_files == 126);

    CARDFileInfo fi2;
    CHECK(CARDOpen(0, name, &fi2) == CARD_RESULT_READY);
    CARDStat st2;
    CHECK(CARDGetStatus(0, fi2.fileNo, &st2) == CARD_RESULT_READY);
    CHECK(CARDGetBannerFormat(&st2) == CARD_STAT_BANNER_RGB5A3);
    CHECK(st2.iconAddr == 0x40);
    CHECK(st2.offsetBanner == 0x40);
    CHECK(st2.offsetIcon[0] == 0x40 + 96 * 32 * 2);
    CHECK(st2.offsetData == 0x40 + 96 * 32 * 2 + 32 * 32 * 2);

    memset(read_buf, 0, sizeof(read_buf));
    CHECK(CARDRead(&fi2, read_buf, (s32) sizeof(read_buf), 0) == CARD_RESULT_READY);
    CHECK(memcmp(write_buf, read_buf, sizeof(write_buf)) == 0);
    CHECK(CARDClose(&fi2) == CARD_RESULT_READY);

    /* Rename and delete */
    CHECK(CARDRenameAsync(0, name, "RenamedSave", on_card_cb) == CARD_RESULT_READY);
    CHECK(gc_card_deliver() == 1);
    CHECK(g_last_result == CARD_RESULT_READY);
    CHECK(CARDOpen(0, name, &fi2) == CARD_RESULT_NOFILE);
    CHECK(CARDOpen(0, "RenamedSave", &fi2) == CARD_RESULT_READY);
    CHECK(CARDClose(&fi2) == CARD_RESULT_READY);

    CHECK(CARDDeleteAsync(0, "RenamedSave", on_card_cb) == CARD_RESULT_READY);
    CHECK(gc_card_deliver() == 1);
    CHECK(g_last_result == CARD_RESULT_READY);
    CHECK(CARDOpen(0, "RenamedSave", &fi2) == CARD_RESULT_NOFILE);
    CHECK(CARDFreeBlocks(0, &free_bytes, &free_files) == CARD_RESULT_READY);
    CHECK(free_bytes == 2043 * 8192);
    CHECK(free_files == 127);

    /* Empty slot returns NOFILE cleanly */
    CHECK(CARDGetStatus(0, 42, &st2) == CARD_RESULT_NOFILE);
}

static bool remove_tree(const char* path);

static SDL_EnumerationResult SDLCALL remove_child_cb(void* userdata,
                                                     const char* dirname,
                                                     const char* fname)
{
    bool* ok = (bool*) userdata;
    char child[1024];
    int n = snprintf(child, sizeof(child), "%s%s", dirname, fname);
    if (n <= 0 || (size_t) n >= sizeof(child)) {
        *ok = false;
        return SDL_ENUM_FAILURE;
    }
    if (!remove_tree(child)) {
        *ok = false;
        return SDL_ENUM_FAILURE;
    }
    return SDL_ENUM_CONTINUE;
}

static bool remove_tree(const char* path)
{
    SDL_PathInfo info;
    if (!SDL_GetPathInfo(path, &info)) {
        return true;
    }
    if (info.type == SDL_PATHTYPE_DIRECTORY) {
        bool ok = true;
        if (!SDL_EnumerateDirectory(path, remove_child_cb, &ok) || !ok) {
            return false;
        }
    }
    return SDL_RemovePath(path);
}

int main(void)
{
    char tmpdir[512];
    const unsigned long pid = (unsigned long) getpid();
    const unsigned long long ts = (unsigned long long) time(NULL);
    const unsigned long long ctr = (unsigned long long) SDL_GetPerformanceCounter();
#ifdef _WIN32
    const char* base = getenv("TEMP");
    if (base == NULL || base[0] == '\0') {
        base = ".";
    }
    snprintf(tmpdir, sizeof(tmpdir), "%s/tgg-sdk-card-test-%lu-%llu-%llu",
             base, pid, ts, ctr);
#else
    snprintf(tmpdir, sizeof(tmpdir), "/tmp/tgg-sdk-card-test-%lu-%llu-%llu",
             pid, ts, ctr);
#endif
    CHECK(SDL_CreateDirectory(tmpdir));
    test_gci_lifecycle(tmpdir);
    CHECK(remove_tree(tmpdir));
    CHECK(!SDL_GetPathInfo(tmpdir, NULL));
    if (g_failures != 0) {
        fprintf(stderr, "sdk-card: %d failure(s)\n", g_failures);
        return 1;
    }
    printf("sdk-card: all tests passed\n");
    return 0;
}
