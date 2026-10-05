/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Reads the disc's files through aurora's DVD API, outside the game. */
#include <dolphin/dvd.h>

#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "host.h"

typedef struct List {
    HostDiscFile* files;
    size_t count;
    size_t capacity;
} List;

static bool add(List* list, const char* path)
{
    if (list->count == list->capacity) {
        size_t capacity = list->capacity != 0 ? list->capacity * 2 : 1024;
        HostDiscFile* files = realloc(list->files, capacity * sizeof(*files));
        if (files == NULL) {
            return false;
        }
        list->files = files;
        list->capacity = capacity;
    }
    list->files[list->count].path = strdup(path);
    return list->files[list->count++].path != NULL;
}

static bool walk(List* list, const char* dir)
{
    DVDDir handle;
    if (!DVDOpenDir(dir, &handle)) {
        return false;
    }
    DVDDirEntry entry;
    while (DVDReadDir(&handle, &entry)) {
        if (entry.name == NULL) {
            continue;
        }
        size_t size = strlen(dir) + strlen(entry.name) + 2;
        char* path = malloc(size);
        if (path == NULL) {
            return false;
        }
        snprintf(path, size, "%s%s%s", dir, dir[1] == '\0' ? "" : "/",
                 entry.name);
        bool ok = entry.isDir ? walk(list, path) : add(list, path);
        free(path);
        if (!ok) {
            return false;
        }
    }
    DVDCloseDir(&handle);
    return true;
}

bool host_disc_list(HostDiscFile** files, size_t* count)
{
    List list = { 0 };
    if (!walk(&list, "/")) {
        for (size_t i = 0; i < list.count; i++) {
            free(list.files[i].path);
        }
        free(list.files);
        return false;
    }
    *files = list.files;
    *count = list.count;
    return true;
}

static pthread_mutex_t read_lock = PTHREAD_MUTEX_INITIALIZER;

uint8_t* host_disc_read(const char* path, size_t* size)
{
    pthread_mutex_lock(&read_lock);
    uint8_t* data = NULL;
    DVDFileInfo file;
    if (DVDOpen(path, &file)) {
        size_t length = file.length;
        /* The disc reads whole 32-byte units; the buffer has room for one */
        data = malloc(length + 32);
        if (data != NULL) {
            s32 got = length == 0 ? 0 : DVDReadPrio(&file, data, (s32) length, 0, 2);
            /* The read's completion is delivered to the game thread's next
             * interrupt check; deliver it now, before `file` goes away */
            aurora_dvd_deliver();
            if (got < (s32) length) {
                free(data);
                data = NULL;
            } else {
                *size = length;
            }
        }
        DVDClose(&file);
    }
    pthread_mutex_unlock(&read_lock);
    return data;
}
