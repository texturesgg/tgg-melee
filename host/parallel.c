/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Runs independent jobs on every CPU. */
#include <pthread.h>
#include <stdatomic.h>
#include <stdlib.h>
#include <unistd.h>

#include "host.h"

typedef struct Job {
    size_t count;
    atomic_size_t next;
    void (*fn)(size_t, void*);
    void* user;
} Job;

static void* worker(void* arg)
{
    Job* job = arg;
    for (;;) {
        size_t index = atomic_fetch_add(&job->next, 1);
        if (index >= job->count) {
            return NULL;
        }
        job->fn(index, job->user);
    }
}

void host_parallel(size_t count, void (*fn)(size_t, void*), void* user)
{
    size_t threads = (size_t) sysconf(_SC_NPROCESSORS_ONLN);
    const char* env = getenv("TGG_THREADS");
    if (env != NULL && atoi(env) > 0) {
        threads = (size_t) atoi(env);
    }
    if (threads < 1) {
        threads = 1;
    }
    if (threads > count) {
        threads = count;
    }
    Job job = { .count = count, .fn = fn, .user = user };
    atomic_init(&job.next, 0);

    /* The conversion walks deeply nested data; give each thread room */
    pthread_attr_t attr;
    pthread_attr_init(&attr);
    pthread_attr_setstacksize(&attr, 64u << 20);
    pthread_t pool[256];
    size_t started = 0;
    for (; started + 1 < threads && started < 256; started++) {
        if (pthread_create(&pool[started], &attr, worker, &job) != 0) {
            break;
        }
    }
    pthread_attr_destroy(&attr);
    worker(&job);
    for (size_t i = 0; i < started; i++) {
        pthread_join(pool[i], NULL);
    }
}
