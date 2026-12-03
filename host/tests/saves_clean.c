/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * Unit tests for host/saves.c, host/clean.c, and host/paths.c:
 *   - saves.c: NUL-terminated buffer before strtoll, skip() recursion depth cap,
 *     explicit signed/unsigned GmStats round-trip, host_mkdirs_for() in write
 *   - clean.c: disc-check.txt CLEAN_COUNT overflow bound + duplicate filtering,
 *     no double-slash cache paths
 *   - paths.c: host_mkdirs("") guard + nested directory creation
 */
#include <melee/gm/types.h>
#include <melee/kind_table.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#ifndef _WIN32
#include <unistd.h>
#else
#include <direct.h>
#include <process.h>
#define getpid _getpid
#define rmdir _rmdir
#endif

#include "convert/tgg_convert.h"
#include "dvd/tgg_dvd.h"
#include "host.h"
#include "platform.h"
#define TGG_RUNTIME 1
#include "tgg/content.h"
#include "tgg/files.h"

static int g_failures;

#define CHECK(cond)                                                                                \
    do {                                                                                           \
        if (!(cond)) {                                                                             \
            fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);                        \
            g_failures++;                                                                          \
        }                                                                                          \
    } while (0)

/* ---- Stubs for saves.c, clean.c, paths.c ---- */

void host_state_add_extra(void* ptr, size_t len)
{
    (void) ptr;
    (void) len;
}

int tgg_content_character_count(void)
{
    return ChKind_Max + 2; /* one added fighter at ChKind_Max + 1 */
}

const char* tgg_content_character_id(int ckind)
{
    if (ckind == ChKind_Max + 1) {
        return "test.mod/added-fighter";
    }
    if (ckind == 0) {
        return "melee/mario";
    }
    return NULL;
}

int tgg_content_character_number(const char* id)
{
    if (strcmp(id, "test.mod/added-fighter") == 0) {
        return ChKind_Max + 1;
    }
    if (strcmp(id, "melee/mario") == 0) {
        return 0;
    }
    return -1;
}

uint32_t tgg_convert_version(void)
{
    return 1;
}

uint64_t tgg_convert_fingerprint(const TggConvert* ctx)
{
    (void) ctx;
    return 0x123456789abcdef0ull;
}

int tgg_dir_list(const char* dir, void (*fn)(const tgg_dir_entry* entry, void* user), void* user)
{
    (void) dir;
    (void) fn;
    (void) user;
    return 0;
}

static size_t g_overlay_calls;
void tgg_dvd_overlay_files(const TggOverlayFile* files, size_t count)
{
    (void) files;
    (void) count;
    g_overlay_calls++;
}

uint8_t* host_disc_read(const char* path, size_t* size)
{
    (void) path;
    *size = 0;
    return NULL;
}

bool host_free_path(const char* disc_path)
{
    (void) disc_path;
    return false;
}

void tgg_sha256_hex(const uint8_t* data, size_t len, char out[65])
{
    (void) data;
    (void) len;
    memset(out, '0', 64);
    out[64] = '\0';
}

static size_t g_counted_calls;
void tgg_mods_add_counted_file(const char* path, const uint8_t sha256[32])
{
    (void) path;
    (void) sha256;
    g_counted_calls++;
}

/* ---- Tests ---- */

static void test_paths(const char* tmpdir)
{
    /* Empty and NULL paths must not OOB-read */
    CHECK(!host_mkdirs(""));
    CHECK(!host_mkdirs(NULL));
    CHECK(!host_mkdirs_for(NULL));

    char nested[512];
    snprintf(nested, sizeof nested, "%s/a/b/c/file.txt", tmpdir);
    CHECK(host_mkdirs_for(nested));

    char dir[512];
    snprintf(dir, sizeof dir, "%s/a/b/c", tmpdir);
    struct stat st;
    CHECK(stat(dir, &st) == 0);
}

static void test_saves(const char* tmpdir)
{
    /* 1. Build a content-saves.json with:
     *    - negative signed GmStats (damage_dealt, walk_distance, coins_lost)
     *    - deeply nested unknown field (>64 levels) to test skip() depth guard
     *    - file ending immediately on a digit (no trailing newline) to test NUL termination */
    char save_path[512];
    snprintf(save_path, sizeof save_path, "%s/sub/nested/content-saves.json", tmpdir);
    CHECK(host_mkdirs_for(save_path));

    FILE* f = fopen(save_path, "wb");
    CHECK(f != NULL);
    if (f != NULL) {
        fprintf(f,
                "{\"fighters\":{\"test.mod/added-fighter\":{\"played\":true,"
                "\"stats\":{\"sd_count\":7,\"attacks_hit\":1234,\"damage_dealt\":-42,"
                "\"walk_distance\":-9999,\"coins_lost\":-5},"
                "\"play_time\":{\"0\":321}}},"
                "\"kos\":{\"test.mod/added-fighter\":{\"melee/mario\":4}},"
                "\"deep\":");
        for (int i = 0; i < 200; i++) {
            fputc('[', f);
        }
        fputc('1', f);
        for (int i = 0; i < 200; i++) {
            fputc(']', f);
        }
        /* No trailing whitespace/newline */
        fclose(f);
    }

    host_setenv("TGG_CONTENT_SAVES", save_path);
    host_saves_build();

    const int added = ChKind_Max + 1;
    struct GmStats* st = host_saves_stats(added);
    CHECK(st != NULL);
    if (st != NULL) {
        CHECK(st->sd_count == 7);
        CHECK(st->attacks_hit == 1234);
        CHECK(st->damage_dealt == -42);
        CHECK(st->walk_distance == -9999);
        CHECK(st->coins_lost == -5);
    }

    /* Delete the file and its parent subdir, then verify host_saves_write()
     * recreates the folder via host_mkdirs_for() and writes signed values. */
    remove(save_path);
    char nested_dir[512];
    snprintf(nested_dir, sizeof nested_dir, "%s/sub/nested", tmpdir);
    rmdir(nested_dir);

    host_saves_write();

    f = fopen(save_path, "rb");
    CHECK(f != NULL);
    if (f != NULL) {
        char buf[4096];
        const size_t n = fread(buf, 1, sizeof(buf) - 1, f);
        buf[n] = '\0';
        fclose(f);
        CHECK(strstr(buf, "\"damage_dealt\": -42") != NULL);
        CHECK(strstr(buf, "\"walk_distance\": -9999") != NULL);
        CHECK(strstr(buf, "\"coins_lost\": -5") != NULL);
        CHECK(strstr(buf, "\"sd_count\": 7") != NULL);
    }
}

static void test_clean_bounds(const char* tmpdir)
{
    /* Point XDG_DATA_HOME at our temp dir so host_data_dir() lives there */
    host_setenv("XDG_DATA_HOME", tmpdir);

    char iso_path[512];
    snprintf(iso_path, sizeof iso_path, "%s/fake.iso", tmpdir);
    FILE* iso = fopen(iso_path, "wb");
    CHECK(iso != NULL);
    if (iso != NULL) {
        fprintf(iso, "dummy-iso-bytes");
        fclose(iso);
    }

    struct stat st;
    CHECK(stat(iso_path, &st) == 0);

    /* Write a disc-check.txt matching fake.iso with >2000 lines (far past
     * CLEAN_COUNT ~1213) including repeated valid paths. */
    char cache_path[512];
    snprintf(cache_path, sizeof cache_path, "%sdisc-check.txt", host_data_dir());
    CHECK(host_mkdirs_for(cache_path));
    FILE* cache = fopen(cache_path, "wb");
    CHECK(cache != NULL);
    if (cache != NULL) {
        fprintf(cache, "format 1 size %lld time %lld\n", (long long) st.st_size,
                (long long) st.st_mtime);
        for (int i = 0; i < 2000; i++) {
            fprintf(cache, "/PlFx.dat "
                           "0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef\n");
        }
        fclose(cache);
    }

    /* Must not overflow edited[CLEAN_COUNT] and must deduplicate /PlFx.dat */
    host_disc_clean(iso_path);
    host_disc_add_counted();
    CHECK(g_counted_calls == 1);
}

static void cleanup_tmpdir(const char* tmpdir)
{
    char p[512];
    snprintf(p, sizeof p, "%s/a/b/c", tmpdir);
    rmdir(p);
    snprintf(p, sizeof p, "%s/a/b", tmpdir);
    rmdir(p);
    snprintf(p, sizeof p, "%s/a", tmpdir);
    rmdir(p);

    snprintf(p, sizeof p, "%s/sub/nested/content-saves.json", tmpdir);
    remove(p);
    snprintf(p, sizeof p, "%s/sub/nested", tmpdir);
    rmdir(p);
    snprintf(p, sizeof p, "%s/sub", tmpdir);
    rmdir(p);

    snprintf(p, sizeof p, "%s/fake.iso", tmpdir);
    remove(p);
    snprintf(p, sizeof p, "%s/tgg-melee/disc-check.txt", tmpdir);
    remove(p);
    snprintf(p, sizeof p, "%s/tgg-melee", tmpdir);
    rmdir(p);

    rmdir(tmpdir);
}

int main(void)
{
    const char* base = getenv("TMPDIR");
#ifdef _WIN32
    if (base == NULL || base[0] == '\0') {
        base = getenv("TEMP");
    }
#endif
    if (base == NULL || base[0] == '\0') {
        base = "/tmp";
    }
    char tmpdir[256];
    snprintf(tmpdir, sizeof tmpdir, "%s/tgg-saves-clean-test-%d", base, (int) getpid());
    CHECK(host_mkdirs(tmpdir));

    test_paths(tmpdir);
    test_saves(tmpdir);
    test_clean_bounds(tmpdir);
    cleanup_tmpdir(tmpdir);

    if (g_failures != 0) {
        fprintf(stderr, "saves_clean tests: %d failures\n", g_failures);
        return 1;
    }
    printf("saves_clean tests: ok\n");
    return 0;
}
