/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * Unit tests for host/track.c + platform write-fault handling (POSIX SIGSEGV/SIGBUS
 * and Windows VEH + VirtualProtect):
 *   - basic CoW save/restore across multiple pages and unaligned pieces
 *   - zero-alloc fault handling (>256 pages faulted in one frame)
 *   - host_track_bypass() and host_track_reset() (snapshot load path)
 *   - host_track_touch(), host_track_copy_added/removed(), undo saves
 */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "host.h"
#include "platform.h"

static int g_failures;
static int g_flush_calls;
static int g_restored_calls;

#define CHECK(cond)                                                                                \
    do {                                                                                           \
        if (!(cond)) {                                                                             \
            fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);                        \
            g_failures++;                                                                          \
        }                                                                                          \
    } while (0)

/* Simulated fixed state: 600 whole pages + unaligned head/tail piece */
#define TEST_PAGES 600u
static uint8_t* g_fixed_region;
static size_t g_fixed_len;

void host_state_each_fixed(void (*fn)(uint8_t* ptr, size_t len, void* user), void* user)
{
    /* Pass pointer offset by 17 bytes so add_region exercises head/tail pieces
     * in addition to whole pages. */
    fn(g_fixed_region + 17, g_fixed_len - 34, user);
}

void tgg_scripts_flush(void)
{
    g_flush_calls++;
}

void tgg_scripts_restored(void)
{
    g_restored_calls++;
}

static uint8_t* page_ptr(unsigned idx)
{
    /* First whole page starts at g_fixed_region + HOST_PAGE_SIZE */
    return g_fixed_region + (size_t) (idx + 1) * HOST_PAGE_SIZE;
}

static void test_cow_save_restore_and_stress(void)
{
    CHECK(host_track_begin());
    CHECK(host_track_active());

    HostTrackSave* s0 = host_track_save_new();
    HostTrackSave* s1 = host_track_save_new();

    host_track_save(s0);
    const uint64_t faults_before = host_track_faults();

    /* Fault 500 distinct pages (> old initial 256 dirty cap) in one frame */
    for (unsigned i = 0; i < 500; i++) {
        page_ptr(i)[0] = (uint8_t) (i ^ 0x5Au);
        page_ptr(i)[HOST_PAGE_SIZE - 1] = (uint8_t) (i + 1u);
    }
    /* Also mutate unaligned head piece */
    g_fixed_region[17] = 0xAA;

    CHECK(host_track_faults() == faults_before + 500);

    host_track_save(s1);
    /* Mutate a subset after s1 */
    for (unsigned i = 0; i < 10; i++) {
        page_ptr(i)[0] = 0xFF;
    }
    g_fixed_region[17] = 0xBB;
    CHECK(host_track_faults() == faults_before + 510);

    /* Restore to s1 */
    host_track_restore(s1);
    CHECK(g_fixed_region[17] == 0xAA);
    for (unsigned i = 0; i < 10; i++) {
        CHECK(page_ptr(i)[0] == (uint8_t) (i ^ 0x5Au));
    }

    /* Restore to s0 */
    host_track_restore(s0);
    CHECK(g_fixed_region[17] == 0x11);
    for (unsigned i = 0; i < 500; i++) {
        CHECK(page_ptr(i)[0] == 0x22);
        CHECK(page_ptr(i)[HOST_PAGE_SIZE - 1] == 0x22);
    }

    host_track_forget(s0);
    free(s0);
    free(s1);
    host_track_end();
    CHECK(!host_track_active());
}

static void test_bypass_and_reset(void)
{
    memset(g_fixed_region, 0x33, g_fixed_len);
    CHECK(host_track_begin());

    HostTrackSave* s0 = host_track_save_new();
    host_track_save(s0);

    /* Simulate 8 repeated snapshot loads (previously ~4 loads of full state
     * would fill LOG_PAGES and abort, and every load faulted every page). */
    for (int load = 0; load < 8; load++) {
        /* Dirty some pages before the snapshot load */
        for (unsigned i = 0; i < 50; i++) {
            page_ptr(i)[0] = (uint8_t) (0x40 + load);
        }
        const uint64_t before_bypass = host_track_faults();

        /* Nestable bypass, matching snapshot.c + host_snapshot_put() */
        host_track_bypass(true);
        host_track_bypass(true);
        for (unsigned i = 0; i < 500; i++) {
            memset(page_ptr(i), (uint8_t) (0x80 + load), HOST_PAGE_SIZE);
        }
        host_track_bypass(false);

        /* Reset log & watch set while outer bypass is still active */
        host_track_reset();
        host_track_bypass(false);

        /* Zero faults during the bypassed bulk overwrite */
        CHECK(host_track_faults() == before_bypass);
    }

    /* After reset + bypass off, tracking must still catch new writes and restore them */
    HostTrackSave* post = host_track_save_new();
    host_track_save(post);
    const uint64_t f0 = host_track_faults();
    page_ptr(5)[42] = 0xEE;
    CHECK(host_track_faults() == f0 + 1);
    host_track_restore(post);
    CHECK(page_ptr(5)[42] == 0x87);

    /* Forgetting an old pre-reset save must NOT drop post-reset log entries */
    page_ptr(6)[0] = 0xDD;
    host_track_forget(s0);
    host_track_restore(post);
    CHECK(page_ptr(6)[0] == 0x87);

    free(s0);
    free(post);
    host_track_end();
}

static void test_touch_copy_and_undo(void)
{
    memset(g_fixed_region, 0x55, g_fixed_len);
    CHECK(host_track_begin());

    HostTrackSave* s0 = host_track_save_new();
    HostTrackSave* undo = host_track_undo_new();

    /* Dynamic archive copy */
    uint8_t* copy = host_aligned_alloc(HOST_PAGE_SIZE, 2u * HOST_PAGE_SIZE);
    CHECK(copy != NULL);
    memset(copy, 0x77, 2u * HOST_PAGE_SIZE);
    host_track_copy_added(copy, 2u * HOST_PAGE_SIZE);

    /* Save activates pending copy */
    host_track_save(s0);

    const uint64_t f0 = host_track_faults();
    /* Touch logs pages before write, so subsequent write does not fault again */
    host_track_touch(page_ptr(10), 2u * HOST_PAGE_SIZE);
    CHECK(host_track_faults() == f0 + 2);
    page_ptr(10)[0] = 0x99;
    page_ptr(11)[0] = 0x99;
    CHECK(host_track_faults() == f0 + 2);

    /* Mutate watched archive copy */
    copy[100] = 0x12;
    CHECK(host_track_faults() == f0 + 3);

    /* Undo save (simulating held frame draw) */
    host_track_save(undo);
    page_ptr(20)[0] = 0xCC;
    host_track_restore(undo);
    CHECK(page_ptr(20)[0] == 0x55);
    /* Previously dirty page stays writable without re-faulting */
    const uint64_t f_after_undo = host_track_faults();
    page_ptr(10)[1] = 0x88;
    CHECK(host_track_faults() == f_after_undo);

    /* Restore s0 reverts copy and touched pages */
    host_track_restore(s0);
    CHECK(page_ptr(10)[0] == 0x55);
    CHECK(copy[100] == 0x77);

    host_track_copy_removed(copy);
    /* Writing removed copy does not fault */
    const uint64_t f_removed = host_track_faults();
    copy[0] = 0x01;
    CHECK(host_track_faults() == f_removed);

    host_aligned_free(copy);
    free(s0);
    free(undo);
    host_track_end();
}

int main(void)
{
    g_fixed_len = (size_t) (TEST_PAGES + 2) * HOST_PAGE_SIZE;
    g_fixed_region = host_aligned_alloc(HOST_PAGE_SIZE, g_fixed_len);
    if (g_fixed_region == NULL) {
        fprintf(stderr, "alloc failed\n");
        return 1;
    }
    memset(g_fixed_region, 0x22, g_fixed_len);
    g_fixed_region[17] = 0x11;

    test_cow_save_restore_and_stress();
    test_bypass_and_reset();
    test_touch_copy_and_undo();

    host_aligned_free(g_fixed_region);
    if (g_failures != 0) {
        fprintf(stderr, "track tests: %d failures\n", g_failures);
        return 1;
    }
    printf("track tests: ok\n");
    return 0;
}
