/* SPDX-License-Identifier: GPL-3.0-or-later */
/* The player's files for mods (tgg/files.h): listing a folder, and where
 * Slippi keeps replays. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#include <windows.h>
#else
#include <dirent.h>
#include <sys/stat.h>
#endif

#include "host.h"
/* The port's own code: the API's declarations, without a mod's records */
#define TGG_RUNTIME 1
#include "tgg/files.h"

#ifdef _WIN32
static wchar_t* wide(const char* utf8)
{
    const int n = MultiByteToWideChar(CP_UTF8, 0, utf8, -1, NULL, 0);
    wchar_t* w = n > 0 ? malloc((size_t) n * sizeof *w) : NULL;
    if (w != NULL) {
        MultiByteToWideChar(CP_UTF8, 0, utf8, -1, w, n);
    }
    return w;
}

int tgg_dir_list(const char* path, void (*fn)(const tgg_dir_entry* entry, void* user), void* user)
{
    if (path == NULL || path[0] == '\0') {
        return -1;
    }
    char* pattern = malloc(strlen(path) + 3);
    if (pattern == NULL) {
        return -1;
    }
    sprintf(pattern, "%s\\*", path);
    wchar_t* wpattern = wide(pattern);
    free(pattern);
    WIN32_FIND_DATAW fd;
    HANDLE h = wpattern != NULL ? FindFirstFileW(wpattern, &fd) : INVALID_HANDLE_VALUE;
    free(wpattern);
    if (h == INVALID_HANDLE_VALUE) {
        return -1;
    }
    int count = 0;
    do {
        char name[MAX_PATH * 4];
        if (WideCharToMultiByte(CP_UTF8, 0, fd.cFileName, -1, name, sizeof name, NULL, NULL) <= 0 ||
            name[0] == '.')
        {
            continue;
        }
        const ULONGLONG t = (ULONGLONG) fd.ftLastWriteTime.dwHighDateTime << 32 |
                            fd.ftLastWriteTime.dwLowDateTime;
        const tgg_dir_entry e = {
            name,
            (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0,
            (uint64_t) fd.nFileSizeHigh << 32 | fd.nFileSizeLow,
            (int64_t) (t / 10000000ULL) - 11644473600LL,
        };
        if (fn != NULL) {
            fn(&e, user);
        }
        count++;
    } while (FindNextFileW(h, &fd));
    FindClose(h);
    return count;
}
#else
int tgg_dir_list(const char* path, void (*fn)(const tgg_dir_entry* entry, void* user), void* user)
{
    if (path == NULL || path[0] == '\0') {
        return -1;
    }
    DIR* dir = opendir(path);
    if (dir == NULL) {
        return -1;
    }
    int count = 0;
    char* full = NULL;
    size_t cap = 0;
    for (struct dirent* d = readdir(dir); d != NULL; d = readdir(dir)) {
        if (d->d_name[0] == '.') {
            continue;
        }
        const size_t need = strlen(path) + strlen(d->d_name) + 2;
        if (need > cap) {
            free(full);
            cap = need * 2;
            full = malloc(cap);
            if (full == NULL) {
                break;
            }
        }
        snprintf(full, cap, "%s/%s", path, d->d_name);
        struct stat st;
        if (stat(full, &st) != 0) {
            continue;
        }
        const tgg_dir_entry e = {
            d->d_name,
            S_ISDIR(st.st_mode),
            S_ISDIR(st.st_mode) ? 0 : (uint64_t) st.st_size,
            (int64_t) st.st_mtime,
        };
        if (fn != NULL) {
            fn(&e, user);
        }
        count++;
    }
    free(full);
    closedir(dir);
    return count;
}
#endif

int tgg_has_suffix(const char* name, const char* suffix)
{
    if (name == NULL || suffix == NULL) {
        return 0;
    }
    const size_t n = strlen(name), k = strlen(suffix);
    if (k > n) {
        return 0;
    }
    for (size_t i = 0; i < k; i++) {
        char a = name[n - k + i], b = suffix[i];
        a = (char) (a >= 'A' && a <= 'Z' ? a + 32 : a);
        b = (char) (b >= 'A' && b <= 'Z' ? b + 32 : b);
        if (a != b) {
            return 0;
        }
    }
    return 1;
}

int tgg_slippi_folders(const char** out, int max)
{
    if (out == NULL || max <= 0) {
        return 0;
    }
    static char* paths[2];
    static int n = -1;
    if (n < 0) {
        n = 0;
#ifdef _WIN32
        const char* profile = getenv("USERPROFILE");
        if (profile != NULL) {
            char* p = malloc(strlen(profile) + 32);
            if (p != NULL) {
                sprintf(p, "%s\\Documents\\Slippi", profile);
                paths[n++] = p;
            }
        }
#else
        const char* home = getenv("HOME");
        if (home != NULL) {
#ifdef __APPLE__
            char* p = malloc(strlen(home) + 32);
            if (p != NULL) {
                sprintf(p, "%s/Documents/Slippi", home);
                paths[n++] = p;
            }
#else
            char* p1 = malloc(strlen(home) + 32);
            if (p1 != NULL) {
                sprintf(p1, "%s/Slippi", home);
                paths[n++] = p1;
            }
            char* p2 = malloc(strlen(home) + 32);
            if (p2 != NULL) {
                sprintf(p2, "%s/Documents/Slippi", home);
                paths[n++] = p2;
            }
#endif
        }
#endif
    }
    int k = 0;
    for (; k < n && k < max; k++) {
        out[k] = paths[k];
    }
    return k;
}
