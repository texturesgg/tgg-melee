/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * Saving the simulation's state for rollback by what changed. A frame writes
 * about 120 of the state's 8,700 pages, so instead of copying 34 MB before
 * every frame, the pages are kept read-only; the first write to one after a
 * save faults, the page's old contents go into a log under the save's mark,
 * and the page is made writable until the next save. Restoring to a save
 * copies back, newest first, every page logged since its mark.
 *
 * Only pages wholly inside the state are watched, so nothing else ever
 * faults. The bytes of the state that share a page with something else (the
 * ends of the game's .data and .bss, the small regions: TGG_STATE variables,
 * the sound voices) are copied whole at each save instead. Archive copies are
 * allocated a page at a time (archives.c) and are watched from the save after
 * they are made; a state saved before a copy existed never uses it.
 *
 * Every page is HOST_PAGE_SIZE (platform.h). Writes from other threads (the disc thread, a GX
 * callback) fault and are logged the same way; a lock keeps the log whole. A
 * system call can't fault on a read-only page (it fails instead), so a disc
 * or memory card read has its destination logged and made writable when it
 * is posted (host_track_touch).
 */
#include <limits.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#include <windows.h>
#else
#include <unistd.h>
#endif

#include "host.h"
#include "platform.h"
#include "tgg_mods.h"

#define PAGE HOST_PAGE_SIZE
#define LOG_PAGES (128u * 1024 * 1024 / PAGE) /* 128 MB of reserved log, used a page at a time */

typedef struct Run {
    uintptr_t start, end; /* page-aligned */
} Run;

typedef struct Piece {
    uint8_t* ptr;
    size_t len;
} Piece;

typedef struct Entry {
    uint64_t seq;
    uintptr_t page; /* 0 once its region is gone */
    uint32_t slot;  /* in the log's pages */
} Entry;

struct HostTrackSave {
    uint64_t mark;
    uint8_t* pieces;
    size_t len, cap;
    /* An undo save's: the pages written since the save before it */
    int undo;
    uintptr_t* kept;
    int n_kept, cap_kept;
};

static struct {
    int available; /* the platform can watch pages */
    _Atomic int active;
    int restoring;
    int bypass; /* nesting depth while tracking is suspended (snapshot load) */
    atomic_flag lock;
    uint64_t seq;
    /* What is watched, sorted, and the pieces copied whole */
    Run* runs;
    int n_runs, cap_runs;
    Piece* pieces;
    int n_pieces, cap_pieces;
    /* Archive copies, and the ones made since the last save, which are
     * watched from the next save on */
    Run* copies;
    int n_copies, cap_copies;
    Run* pending;
    int n_pending, cap_pending;
    /* Pages made writable since the last save (pre-allocated outside signal context) */
    uintptr_t* dirty;
    int n_dirty, cap_dirty;
    /* The log: entries oldest first, and their pages in a ring */
    Entry* entries;
    uint32_t first, count, cap_entries;
    uint8_t* log;
    uint32_t log_head; /* the next free page slot */
    _Atomic uint64_t faults;
} tk = { .lock = ATOMIC_FLAG_INIT };

static void lock(void)
{
    while (atomic_flag_test_and_set_explicit(&tk.lock, memory_order_acquire)) {
    }
}

static void unlock(void)
{
    atomic_flag_clear_explicit(&tk.lock, memory_order_release);
}

static void* grow(void* p, int* cap, size_t size)
{
    *cap = *cap != 0 ? *cap * 2 : 256;
    p = realloc(p, (size_t) *cap * size);
    if (p == NULL) {
        abort();
    }
    return p;
}

static int watched(uintptr_t addr)
{
    int lo = 0, hi = tk.n_runs;
    while (lo < hi) {
        const int mid = (lo + hi) / 2;
        if (addr < tk.runs[mid].start) {
            hi = mid;
        } else if (addr >= tk.runs[mid].end) {
            lo = mid + 1;
        } else {
            return 1;
        }
    }
    return 0;
}

static void write_err_async_safe(const char* msg, size_t len)
{
#ifdef _WIN32
    DWORD written;
    HANDLE h = GetStdHandle(STD_ERROR_HANDLE);
    if (h != INVALID_HANDLE_VALUE && h != NULL) {
        WriteFile(h, msg, (DWORD) len, &written, NULL);
    }
#else
    const ssize_t unused = write(STDERR_FILENO, msg, len);
    (void) unused;
#endif
}

static int watched_pages(void)
{
    size_t pages = 0;
    for (int i = 0; i < tk.n_runs; i++) {
        pages += (size_t) (tk.runs[i].end - tk.runs[i].start) / PAGE;
    }
    return pages > (size_t) INT_MAX ? INT_MAX : (int) pages;
}

/* Pre-allocate tk.dirty outside any signal handler so on_fault/log_page never
 * calls realloc(). Under the lock. */
static void ensure_dirty_cap(int need)
{
    if (need <= tk.cap_dirty) {
        return;
    }
    int cap = tk.cap_dirty != 0 ? tk.cap_dirty : (int) LOG_PAGES;
    while (cap < need) {
        if (cap > INT_MAX / 2) {
            abort();
        }
        cap *= 2;
    }
    uintptr_t* p = realloc(tk.dirty, (size_t) cap * sizeof(*tk.dirty));
    if (p == NULL) {
        abort();
    }
    tk.dirty = p;
    tk.cap_dirty = cap;
}

static bool is_dirty(uintptr_t page)
{
    for (int i = 0; i < tk.n_dirty; i++) {
        if (tk.dirty[i] == page) {
            return true;
        }
    }
    return false;
}

/* Under the lock (and async-signal-safe: zero heap allocation or stdio):
 * copy the page's old contents into the log and make the page writable. */
static void log_page(uintptr_t page)
{
    if (!tk.restoring) {
        if (tk.count == tk.cap_entries) {
            static const char msg[] = "rollback: the page log is full\n";
            write_err_async_safe(msg, sizeof(msg) - 1);
            abort();
        }
        Entry* e = &tk.entries[(tk.first + tk.count) % tk.cap_entries];
        e->seq = tk.seq;
        e->page = page;
        e->slot = tk.log_head;
        tk.log_head = (tk.log_head + 1) % LOG_PAGES;
        tk.count++;
        memcpy(tk.log + (size_t) e->slot * PAGE, (const void*) page, PAGE);
        atomic_fetch_add_explicit(&tk.faults, 1, memory_order_relaxed);
    }
    if (tk.n_dirty >= tk.cap_dirty) {
        static const char msg[] = "rollback: the dirty page list is full\n";
        write_err_async_safe(msg, sizeof(msg) - 1);
        abort();
    }
    host_pages_protect((void*) page, PAGE, true);
    tk.dirty[tk.n_dirty++] = page;
}

static bool on_fault(void* addr)
{
    const uintptr_t a = (uintptr_t) addr;
    lock();
    const int ours =
        atomic_load_explicit(&tk.active, memory_order_relaxed) && tk.bypass == 0 && watched(a);
    if (ours) {
        const uintptr_t page = a & ~(uintptr_t) (PAGE - 1);
        if (!is_dirty(page)) {
            log_page(page);
        } else {
            /* Another thread just logged and unprotected this page while we faulted. */
            host_pages_protect((void*) page, PAGE, true);
        }
    }
    unlock();
    return ours;
}

void host_track_touch(void* ptr, size_t len)
{
    if (!atomic_load_explicit(&tk.active, memory_order_acquire) || len == 0) {
        return;
    }
    const uintptr_t start = (uintptr_t) ptr & ~(uintptr_t) (PAGE - 1);
    const uintptr_t end = (uintptr_t) ptr + len;
    lock();
    if (!atomic_load_explicit(&tk.active, memory_order_relaxed) || tk.bypass > 0) {
        unlock();
        return;
    }
    for (uintptr_t page = start; page < end && page >= start; page += PAGE) {
        if (watched(page) && !is_dirty(page)) {
            log_page(page);
        }
    }
    unlock();
}

/* Adds a region: its whole pages are watched, its other bytes copied */
static void add_region(uint8_t* ptr, size_t len, void* user)
{
    (void) user;
    const uintptr_t start = ((uintptr_t) ptr + PAGE - 1) & ~(uintptr_t) (PAGE - 1);
    const uintptr_t end = ((uintptr_t) ptr + len) & ~(uintptr_t) (PAGE - 1);
    if (start < end) {
        if (tk.n_runs == tk.cap_runs) {
            tk.runs = grow(tk.runs, &tk.cap_runs, sizeof(*tk.runs));
        }
        tk.runs[tk.n_runs++] = (Run) { start, end };
        if ((uintptr_t) ptr < start) {
            add_region(ptr, start - (uintptr_t) ptr, NULL);
        }
        if (end < (uintptr_t) ptr + len) {
            add_region((uint8_t*) end, (uintptr_t) ptr + len - end, NULL);
        }
        return;
    }
    if (tk.n_pieces == tk.cap_pieces) {
        tk.pieces = grow(tk.pieces, &tk.cap_pieces, sizeof(*tk.pieces));
    }
    tk.pieces[tk.n_pieces++] = (Piece) { ptr, len };
}

static int by_start(const void* a, const void* b)
{
    const uintptr_t x = ((const Run*) a)->start, y = ((const Run*) b)->start;
    return x < y ? -1 : x > y;
}

/* The fixed regions and the archive copies, as runs and pieces; then every
 * run read-only (unless bypassed). Under the lock. */
static void rebuild(void)
{
    for (int i = 0; i < tk.n_runs; i++) {
        host_pages_protect((void*) tk.runs[i].start, tk.runs[i].end - tk.runs[i].start, true);
    }
    tk.n_runs = 0;
    tk.n_pieces = 0;
    host_state_each_fixed(add_region, NULL);
    for (int i = 0; i < tk.n_copies; i++) {
        add_region((uint8_t*) tk.copies[i].start, tk.copies[i].end - tk.copies[i].start, NULL);
    }
    qsort(tk.runs, (size_t) tk.n_runs, sizeof(*tk.runs), by_start);
    ensure_dirty_cap(watched_pages());
    if (tk.bypass == 0) {
        for (int i = 0; i < tk.n_runs; i++) {
            host_pages_protect((void*) tk.runs[i].start, tk.runs[i].end - tk.runs[i].start, false);
        }
    }
    tk.n_dirty = 0;
    tk.n_pending = 0;
}

void host_track_copy_added(void* ptr, size_t len)
{
    lock();
    if (tk.n_copies == tk.cap_copies) {
        tk.copies = grow(tk.copies, &tk.cap_copies, sizeof(*tk.copies));
    }
    tk.copies[tk.n_copies++] = (Run) { (uintptr_t) ptr, (uintptr_t) ptr + len };
    if (atomic_load_explicit(&tk.active, memory_order_relaxed)) {
        if (tk.n_pending == tk.cap_pending) {
            tk.pending = grow(tk.pending, &tk.cap_pending, sizeof(*tk.pending));
        }
        tk.pending[tk.n_pending++] = (Run) { (uintptr_t) ptr, (uintptr_t) ptr + len };
    }
    unlock();
}

void host_track_copy_removed(void* ptr)
{
    lock();
    const uintptr_t start = (uintptr_t) ptr;
    uintptr_t end = start;
    for (int i = 0; i < tk.n_copies; i++) {
        if (tk.copies[i].start == start) {
            end = tk.copies[i].end;
            tk.copies[i] = tk.copies[--tk.n_copies];
            break;
        }
    }
    const size_t len = end - start;
    for (int i = 0; i < tk.n_pending; i++) {
        if (tk.pending[i].start == start) {
            tk.pending[i] = tk.pending[--tk.n_pending];
            break;
        }
    }
    if (atomic_load_explicit(&tk.active, memory_order_relaxed) && len != 0) {
        /* Its pages leave the watch now: writable, and out of the log */
        host_pages_protect(ptr, len, true);
        for (int i = 0; i < tk.n_runs; i++) {
            if (tk.runs[i].start >= start && tk.runs[i].end <= end) {
                tk.runs[i] = tk.runs[--tk.n_runs];
                i--;
            }
        }
        qsort(tk.runs, (size_t) tk.n_runs, sizeof(*tk.runs), by_start);
        for (uint32_t i = 0; i < tk.count; i++) {
            Entry* e = &tk.entries[(tk.first + i) % tk.cap_entries];
            if (e->page >= start && e->page < end) {
                e->page = 0;
            }
        }
        for (int i = 0; i < tk.n_dirty; i++) {
            if (tk.dirty[i] >= start && tk.dirty[i] < end) {
                tk.dirty[i--] = tk.dirty[--tk.n_dirty];
            }
        }
    }
    unlock();
}

bool host_track_begin(void)
{
    if (!tk.available) {
        static int tried;
        if (!tried) {
            tried = 1;
            tk.available = host_write_faults_install(on_fault);
            if (tk.available) {
                tk.log = host_aligned_alloc(PAGE, (size_t) LOG_PAGES * PAGE);
                tk.cap_entries = LOG_PAGES;
                tk.entries = calloc(tk.cap_entries, sizeof(*tk.entries));
                tk.cap_dirty = (int) LOG_PAGES;
                tk.dirty = malloc((size_t) tk.cap_dirty * sizeof(*tk.dirty));
                if (tk.log == NULL || tk.entries == NULL || tk.dirty == NULL) {
                    host_aligned_free(tk.log);
                    free(tk.entries);
                    free(tk.dirty);
                    tk.log = NULL;
                    tk.entries = NULL;
                    tk.dirty = NULL;
                    tk.cap_entries = 0;
                    tk.cap_dirty = 0;
                    tk.available = 0;
                }
            }
        }
        if (!tk.available) {
            return false;
        }
    }
    lock();
    tk.first = tk.count = tk.log_head = 0;
    tk.bypass = 0;
    rebuild();
    atomic_store_explicit(&tk.active, 1, memory_order_release);
    unlock();
    return true;
}

bool host_track_active(void)
{
    return atomic_load_explicit(&tk.active, memory_order_acquire) != 0;
}

void host_track_end(void)
{
    if (!atomic_load_explicit(&tk.active, memory_order_acquire)) {
        return;
    }
    lock();
    if (atomic_load_explicit(&tk.active, memory_order_relaxed)) {
        for (int i = 0; i < tk.n_runs; i++) {
            host_pages_protect((void*) tk.runs[i].start, tk.runs[i].end - tk.runs[i].start, true);
        }
        tk.n_runs = 0;
        tk.n_dirty = 0;
        tk.first = tk.count = tk.log_head = 0;
        tk.bypass = 0;
        atomic_store_explicit(&tk.active, 0, memory_order_release);
    }
    unlock();
}

void host_track_bypass(bool on)
{
    if (!atomic_load_explicit(&tk.active, memory_order_acquire)) {
        return;
    }
    lock();
    if (atomic_load_explicit(&tk.active, memory_order_relaxed)) {
        if (on) {
            if (tk.bypass++ == 0) {
                for (int i = 0; i < tk.n_runs; i++) {
                    host_pages_protect((void*) tk.runs[i].start,
                                       tk.runs[i].end - tk.runs[i].start, true);
                }
                tk.n_dirty = 0;
            }
        } else if (tk.bypass > 0 && --tk.bypass == 0) {
            for (int i = 0; i < tk.n_runs; i++) {
                host_pages_protect((void*) tk.runs[i].start,
                                   tk.runs[i].end - tk.runs[i].start, false);
            }
            tk.n_dirty = 0;
        }
    }
    unlock();
}

void host_track_reset(void)
{
    if (!atomic_load_explicit(&tk.active, memory_order_acquire)) {
        return;
    }
    lock();
    if (atomic_load_explicit(&tk.active, memory_order_relaxed)) {
        tk.first = tk.count = tk.log_head = 0;
        tk.seq++;
        rebuild();
    }
    unlock();
}

HostTrackSave* host_track_save_new(void)
{
    HostTrackSave* s = calloc(1, sizeof *s);
    if (s == NULL) {
        abort();
    }
    return s;
}

HostTrackSave* host_track_undo_new(void)
{
    HostTrackSave* s = host_track_save_new();
    s->undo = 1;
    return s;
}

void host_track_save(HostTrackSave* s)
{
    tgg_scripts_flush();
    lock();
    if (s->undo) {
        if (s->cap_kept < tk.n_dirty) {
            free(s->kept);
            s->cap_kept = tk.n_dirty;
            s->kept = malloc((size_t) s->cap_kept * sizeof(*s->kept));
            if (s->kept == NULL) {
                abort();
            }
        }
        memcpy(s->kept, tk.dirty, (size_t) tk.n_dirty * sizeof(*s->kept));
        s->n_kept = tk.n_dirty;
    }
    for (int i = 0; i < tk.n_dirty; i++) {
        host_pages_protect((void*) tk.dirty[i], PAGE, false);
    }
    tk.n_dirty = 0;
    if (tk.n_pending != 0) {
        const int before = tk.n_runs;
        for (int i = 0; i < tk.n_pending; i++) {
            add_region((uint8_t*) tk.pending[i].start, tk.pending[i].end - tk.pending[i].start, NULL);
        }
        ensure_dirty_cap(watched_pages());
        for (int i = before; i < tk.n_runs; i++) {
            host_pages_protect((void*) tk.runs[i].start, tk.runs[i].end - tk.runs[i].start, false);
        }
        qsort(tk.runs, (size_t) tk.n_runs, sizeof(*tk.runs), by_start);
        tk.n_pending = 0;
    }
    s->mark = ++tk.seq;
    size_t len = 0;
    for (int i = 0; i < tk.n_pieces; i++) {
        len += tk.pieces[i].len;
    }
    if (s->cap < len) {
        free(s->pieces);
        s->pieces = malloc(len);
        if (s->pieces == NULL) {
            abort();
        }
        s->cap = len;
    }
    s->len = len;
    uint8_t* at = s->pieces;
    for (int i = 0; i < tk.n_pieces; i++) {
        memcpy(at, tk.pieces[i].ptr, tk.pieces[i].len);
        at += tk.pieces[i].len;
    }
    unlock();
}

void host_track_restore(const HostTrackSave* s)
{
    lock();
    /* Nothing saved or restored since */
    const int newest = tk.seq == s->mark;
    tk.restoring = 1;
    while (tk.count > 0) {
        Entry* e = &tk.entries[(tk.first + tk.count - 1) % tk.cap_entries];
        if (e->seq < s->mark) {
            break;
        }
        if (e->page != 0) {
            host_pages_protect((void*) e->page, PAGE, true);
            memcpy((void*) e->page, tk.log + (size_t) e->slot * PAGE, PAGE);
            if (!is_dirty(e->page)) {
                ensure_dirty_cap(tk.n_dirty + 1);
                tk.dirty[tk.n_dirty++] = e->page;
            }
        }
        tk.log_head = e->slot;
        tk.count--;
    }
    tk.restoring = 0;
    /* What the restore wrote is the saved state: watched again, and what the
     * frames now run write is logged under a new mark */
    for (int i = 0; i < tk.n_dirty; i++) {
        host_pages_protect((void*) tk.dirty[i], PAGE, false);
    }
    tk.n_dirty = 0;
    tk.seq++;
    if (s->undo && newest) {
        /* The pages written between the save before and this one are logged
         * from that save on: writable again, as they were, so a frame held
         * for long doesn't log them again at every drawing it undoes */
        for (int i = 0; i < s->n_kept; i++) {
            if (watched(s->kept[i]) && !is_dirty(s->kept[i])) {
                host_pages_protect((void*) s->kept[i], PAGE, true);
                ensure_dirty_cap(tk.n_dirty + 1);
                tk.dirty[tk.n_dirty++] = s->kept[i];
            }
        }
    }
    /* The pieces, as they were at the save: the fixed regions' (archive copies
     * are whole pages), the same ones in the same order at every save */
    const uint8_t* at = s->pieces;
    for (int i = 0; i < tk.n_pieces && at < s->pieces + s->len; i++) {
        memcpy(tk.pieces[i].ptr, at, tk.pieces[i].len);
        at += tk.pieces[i].len;
    }
    unlock();
    tgg_scripts_restored();
}

void host_track_forget(const HostTrackSave* s)
{
    lock();
    while (tk.count > 0 && tk.entries[tk.first].seq < s->mark) {
        tk.first = (tk.first + 1) % tk.cap_entries;
        tk.count--;
    }
    unlock();
}

size_t host_track_bytes(const HostTrackSave* s)
{
    return s->len;
}

uint64_t host_track_faults(void)
{
    return atomic_load_explicit(&tk.faults, memory_order_relaxed);
}
