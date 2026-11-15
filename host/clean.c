/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * The clean disc. The port plays the files of a clean NTSC 1.02 disc
 * (disc_files.inc), and a disc the player has edited for Dolphin, such as
 * skins installed into it, still works:
 *
 * - The first time the port sees a disc, it compares every file with the
 *   clean disc's, and keeps a copy of each clean costume, stage and effects
 *   file it finds (<data>/clean/<sha256>), the files skins replace. The
 *   result is cached by the disc image's size and time
 *   (<data>/disc-check.txt), so later starts skip the comparison.
 * - An edited file with a clean copy kept is served from the copy, through
 *   the disc overlay, so every read of it (the pack, the game) sees the clean
 *   file.
 * - An edited menu or trophy file is played as it is: it never reaches a
 *   match.
 * - Any other edited file is played as it is and counts toward the mod-set
 *   id (host_disc_add_counted), so netplay refuses a peer whose disc differs
 *   up front instead of desyncing.
 *
 * The overlay itself is here too: the clean copies, then the mods' files on
 * top (host_disc_overlay).
 */
#define _GNU_SOURCE
#include <aurora/dvd.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>

#include "host.h"
#include "convert/tgg_convert.h"
#include "tgg_mods.h"

typedef struct CleanFile {
    const char* path;
    uint32_t size;
    const char* sha256;
} CleanFile;

static const CleanFile clean_files[] = {
#include "disc_files.inc"
};
enum { CLEAN_COUNT = sizeof(clean_files) / sizeof(clean_files[0]) };

#define CHECK_FORMAT 1

/* The overlay */

static void* overlay_open(void* userdata)
{
    return fopen(userdata, "rb");
}

static void overlay_close(void* handle)
{
    fclose(handle);
}

static int64_t overlay_read(void* handle, uint8_t* buf, size_t len)
{
    size_t n = fread(buf, 1, len, handle);
    return n < len && ferror(handle) ? -1 : (int64_t) n;
}

static int64_t overlay_seek(void* handle, int64_t offset, int32_t whence)
{
    if (fseeko(handle, offset, whence) != 0) {
        return -1;
    }
    return ftello(handle);
}

/* The clean copies served in place of edited files */
static AuroraOverlayFile* clean_overlay;
static size_t clean_overlay_count;

/* Edited files played as they are that count: path and SHA-256 */
typedef struct Counted {
    const char* path;
    uint8_t sha256[32];
} Counted;
static Counted* counted;
static size_t counted_count;

void host_disc_overlay(const AuroraOverlayFile* files, size_t count)
{
    static bool callbacks_set;
    if (!callbacks_set) {
        const AuroraOverlayCallbacks callbacks = {
            .open = overlay_open,
            .close = overlay_close,
            .read = overlay_read,
            .seek = overlay_seek,
        };
        aurora_dvd_overlay_callbacks(&callbacks);
        callbacks_set = true;
    }
    AuroraOverlayFile* all = malloc((clean_overlay_count + count + 1) * sizeof(*all));
    size_t n = 0;
    for (size_t i = 0; i < clean_overlay_count; i++) {
        bool replaced = false; /* a mod's file wins over the clean copy */
        for (size_t j = 0; j < count && !replaced; j++) {
            replaced = strcasecmp(files[j].fileName, clean_overlay[i].fileName) == 0;
        }
        if (!replaced) {
            all[n++] = clean_overlay[i];
        }
    }
    if (count != 0) {
        memcpy(all + n, files, count * sizeof(*files));
    }
    aurora_dvd_overlay_files(all, n + count, NULL);
    free(all);
}

static void hex_bytes(const char* hex, uint8_t out[32])
{
    for (int i = 0; i < 32; i++) {
        unsigned byte = 0;
        sscanf(hex + 2 * i, "%2x", &byte);
        out[i] = (uint8_t) byte;
    }
}

/* The files skins replace, kept when clean: costumes (PlMrNr.dat), stages
 * (GrNBa.dat) and effects (EfMrData.dat), in the disc's root */
static bool kept_kind(const char* path)
{
    if (strchr(path + 1, '/') != NULL) {
        return false;
    }
    const char* name = path + 1;
    const size_t n = strlen(name);
    const bool costume = n == 10 && strncasecmp(name, "Pl", 2) == 0 &&
                         (strcasecmp(name + 6, ".dat") == 0 || strcasecmp(name + 6, ".usd") == 0);
    return costume || strncasecmp(name, "Gr", 2) == 0 || strncasecmp(name, "Ef", 2) == 0;
}

static char* clean_copy_path(const char* sha256)
{
    const char* data = host_data_dir();
    size_t size = strlen(data) + 80;
    char* path = malloc(size);
    snprintf(path, size, "%s/clean/%s", data, sha256);
    return path;
}

static bool write_file(const char* path, const uint8_t* bytes, size_t size)
{
    if (!host_mkdirs_for(path)) {
        return false;
    }
    char tmp[1024];
    snprintf(tmp, sizeof tmp, "%s.tmp", path);
    FILE* f = fopen(tmp, "wb");
    if (f == NULL) {
        return false;
    }
    bool ok = fwrite(bytes, 1, size, f) == size;
    ok = fclose(f) == 0 && ok;
    return ok && rename(tmp, path) == 0;
}

/* An edited file: what the comparison found */
typedef struct Edited {
    const CleanFile* clean;
    char sha256[65]; /* the disc's, or "" when the disc lacks the file */
} Edited;

/* Compare the disc with the clean one, keeping clean copies; or read the
 * last comparison of this image. Returns the edited files. */
static Edited* compare(const char* iso, size_t* out_count)
{
    struct stat st;
    char key[128] = "";
    if (stat(iso, &st) == 0) {
        snprintf(key, sizeof key, "format %d size %lld time %lld", CHECK_FORMAT,
                 (long long) st.st_size, (long long) st.st_mtime);
    }
    const char* data = host_data_dir();
    size_t size = strlen(data) + 32;
    char* cache = malloc(size);
    snprintf(cache, size, "%s/disc-check.txt", data);
    Edited* edited = calloc(CLEAN_COUNT, sizeof(*edited));
    size_t count = 0;

    /* The last comparison, when it was of this image */
    FILE* f = key[0] != '\0' ? fopen(cache, "r") : NULL;
    char line[512];
    if (f != NULL && fgets(line, sizeof line, f) != NULL &&
        strncmp(line, key, strlen(key)) == 0 && line[strlen(key)] == '\n')
    {
        while (fgets(line, sizeof line, f) != NULL) {
            char path[256], sha[65] = "";
            if (sscanf(line, "%255s %64s", path, sha) < 1) {
                continue;
            }
            for (size_t i = 0; i < CLEAN_COUNT; i++) {
                if (strcmp(clean_files[i].path, path) == 0) {
                    edited[count].clean = &clean_files[i];
                    snprintf(edited[count].sha256, 65, "%s", strcmp(sha, "-") == 0 ? "" : sha);
                    count++;
                    break;
                }
            }
        }
        fclose(f);
        free(cache);
        *out_count = count;
        return edited;
    }
    if (f != NULL) {
        fclose(f);
    }

    size_t kept = 0;
    for (size_t i = 0; i < CLEAN_COUNT; i++) {
        const CleanFile* c = &clean_files[i];
        size_t got = 0;
        uint8_t* bytes = host_disc_read(c->path, &got);
        char sha[65] = "";
        if (bytes != NULL) {
            tgg_sha256_hex(bytes, got, sha);
        }
        if (bytes == NULL || got != c->size || strcmp(sha, c->sha256) != 0) {
            edited[count].clean = c;
            snprintf(edited[count].sha256, 65, "%s", sha);
            count++;
        } else if (kept_kind(c->path)) {
            char* copy = clean_copy_path(c->sha256);
            struct stat have;
            if (stat(copy, &have) != 0 || (uint64_t) have.st_size != c->size) {
                kept += write_file(copy, bytes, got);
            }
            free(copy);
        }
        free(bytes);
    }
    if (kept != 0) {
        printf("disc: kept %zu clean costume, stage and effects files for when the disc "
               "changes\n", kept);
    }
    if (key[0] != '\0' && host_mkdirs_for(cache) && (f = fopen(cache, "w")) != NULL) {
        fprintf(f, "%s\n", key);
        for (size_t i = 0; i < count; i++) {
            fprintf(f, "%s %s\n", edited[i].clean->path,
                    edited[i].sha256[0] != '\0' ? edited[i].sha256 : "-");
        }
        fclose(f);
    }
    free(cache);
    *out_count = count;
    return edited;
}

void host_disc_clean(const char* iso)
{
    size_t count = 0;
    Edited* edited = compare(iso, &count);
    if (count == 0) {
        free(edited);
        return;
    }
    if (count == CLEAN_COUNT) {
        printf("disc: this isn't a Melee NTSC 1.02 disc, and tgg-melee needs one\n");
        free(edited);
        return;
    }
    clean_overlay = calloc(count, sizeof(*clean_overlay));
    counted = calloc(count, sizeof(*counted));
    size_t served = 0, menus = 0;
    char names[300] = "";
    for (size_t i = 0; i < count; i++) {
        const CleanFile* c = edited[i].clean;
        char* copy = clean_copy_path(c->sha256);
        struct stat have;
        if (stat(copy, &have) == 0 && (uint64_t) have.st_size == c->size) {
            clean_overlay[clean_overlay_count++] = (AuroraOverlayFile) {
                .fileName = c->path,
                .userData = copy, /* kept for the overlay's opens */
                .size = c->size,
            };
            served++;
            continue;
        }
        free(copy);
        if (host_free_path(c->path)) {
            menus++;
            continue;
        }
        if (edited[i].sha256[0] == '\0') {
            continue; /* missing: the game says so when it needs it */
        }
        counted[counted_count].path = c->path;
        hex_bytes(edited[i].sha256, counted[counted_count].sha256);
        counted_count++;
        const size_t at = strlen(names);
        if (at < sizeof names - 40) {
            snprintf(names + at, sizeof names - at, "%s%s", at > 0 ? ", " : "", c->path + 1);
        }
    }
    free(edited);
    printf("disc: %zu files differ from a clean NTSC 1.02 disc: %zu played from clean copies, "
           "%zu menu or trophy files played as they are, %zu counted for netplay%s%s\n",
           count, served, menus, counted_count, counted_count != 0 ? ": " : "", names);
    if (clean_overlay_count != 0) {
        host_disc_overlay(NULL, 0);
    }
}

void host_disc_add_counted(void)
{
    for (size_t i = 0; i < counted_count; i++) {
        tgg_mods_add_counted_file(counted[i].path, counted[i].sha256);
    }
}
