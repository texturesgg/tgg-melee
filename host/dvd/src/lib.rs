// SPDX-License-Identifier: GPL-3.0-or-later
//! Host GameCube DVD subsystem backed directly by the `nod` Rust crate.
//!
//! Exports the Dolphin SDK `DVD*` C ABI and `tgg_dvd_*` host lifecycle
//! entry points, bundled into `libtgg_gfx.a` so `tgg-melee` links a single
//! Rust standard library with zero external `nod` shared library.

mod fst;

use std::cell::UnsafeCell;
use std::collections::{HashSet, VecDeque};
use std::ffi::{CStr, CString, c_char, c_int, c_void};
use std::fs::File;
use std::io::{Read, Seek, SeekFrom};
use std::path::PathBuf;
use std::sync::atomic::{AtomicI32, AtomicU32, Ordering};
use std::sync::{Arc, Condvar, LazyLock, Mutex, MutexGuard};
use std::thread::{self, JoinHandle};

unsafe extern "C" {
    fn malloc(size: usize) -> *mut c_void;
    fn free(ptr: *mut c_void);
}

use nod::common::PartitionKind;
use nod::read::{DiscOptions, DiscReader, OwnedFileReader, PartitionOptions, PartitionReader};

use crate::fst::{FstState, OverlaySpec};

// ---------------------------------------------------------------------------
// Dolphin SDK constants & C ABI structures (matching <dolphin/dvd.h>)
// ---------------------------------------------------------------------------

const DVD_RESULT_GOOD: i32 = 0;
const DVD_RESULT_FATAL_ERROR: i32 = -1;
const DVD_RESULT_IGNORED: i32 = -2;
const DVD_RESULT_CANCELED: i32 = -6;

const DVD_STATE_FATAL_ERROR: i32 = -1;
const DVD_STATE_END: i32 = 0;
const DVD_STATE_BUSY: i32 = 1;
const DVD_STATE_WAITING: i32 = 2;
const DVD_STATE_NO_DISK: i32 = 4;
const DVD_STATE_IGNORED: i32 = 9;
const DVD_STATE_CANCELED: i32 = 10;

const DVD_COMMAND_READ: u32 = 1;
const DVD_COMMAND_SEEK: u32 = 2;
const DVD_COMMAND_BSREAD: u32 = 4;
const DVD_COMMAND_INITSTREAM: u32 = 6;
const DVD_COMMAND_REQUEST_AUDIO_ERROR: u32 = 9;
const DVD_COMMAND_REQUEST_PLAY_ADDR: u32 = 10;
const DVD_COMMAND_REQUEST_START_ADDR: u32 = 11;
const DVD_COMMAND_REQUEST_LENGTH: u32 = 12;
const DVD_COMMAND_BS_CHANGE_DISK: u32 = 15;

const TRUE: c_int = 1;
const FALSE: c_int = 0;

pub type DVDCBCallback = unsafe extern "C" fn(result: i32, block: *mut DVDCommandBlock);
pub type DVDCallback = unsafe extern "C" fn(result: i32, file_info: *mut DVDFileInfo);

#[repr(C)]
#[derive(Copy, Clone)]
pub struct DVDDiskID {
    pub game_name: [u8; 4],
    pub company: [u8; 2],
    pub disk_number: u8,
    pub game_version: u8,
    pub streaming: u8,
    pub streaming_buf_size: u8,
    pub padding: [u8; 22],
}

impl Default for DVDDiskID {
    fn default() -> Self {
        Self {
            game_name: [0; 4],
            company: [0; 2],
            disk_number: 0,
            game_version: 0,
            streaming: 0,
            streaming_buf_size: 0,
            padding: [0; 22],
        }
    }
}

#[repr(C)]
pub struct DVDCommandBlock {
    pub next: *mut DVDCommandBlock,
    pub prev: *mut DVDCommandBlock,
    pub command: u32,
    pub state: AtomicI32,
    pub offset: u32,
    pub length: u32,
    pub addr: *mut c_void,
    pub curr_transfer_size: u32,
    pub transferred_size: AtomicU32,
    pub id: *mut DVDDiskID,
    pub callback: Option<DVDCBCallback>,
    pub user_data: *mut c_void,
}

#[repr(C)]
pub struct DVDFileInfo {
    pub cb: DVDCommandBlock,
    pub start_addr: u32,
    pub length: u32,
    pub callback: Option<DVDCallback>,
    pub handle: *mut c_void,
}

#[repr(C)]
pub struct DVDDir {
    pub entry_num: u32,
    pub location: u32,
    pub next: u32,
}

#[repr(C)]
pub struct DVDDirEntry {
    pub entry_num: u32,
    pub is_dir: c_int,
    pub name: *mut c_char,
}

#[repr(C)]
pub struct DVDDriveInfo {
    pub revision_level: u16,
    pub device_code: u16,
    pub release_date: u32,
    pub padding: [u8; 24],
}

#[repr(C)]
pub struct TggOverlayFile {
    pub disc_path: *const c_char,
    pub host_path: *const c_char,
    pub size: usize,
}

#[repr(C)]
pub struct TggDvdFile {
    pub path: *mut c_char,
}

pub type TggDvdTouchFn = unsafe extern "C" fn(addr: *mut c_void, len: usize);
pub type TggDvdAsyncPostFn = unsafe extern "C" fn();

// ---------------------------------------------------------------------------
// File handles (disc file vs host overlay file)
// ---------------------------------------------------------------------------

enum FileSource {
    Disc(OwnedFileReader),
    Overlay(File),
}

impl FileSource {
    fn read_at(&mut self, offset: u64, dst: &mut [u8]) -> std::io::Result<usize> {
        let (reader, pos): (&mut dyn Read, ()) = match self {
            FileSource::Disc(f) => {
                f.seek(SeekFrom::Start(offset))?;
                (f, ())
            }
            FileSource::Overlay(f) => {
                f.seek(SeekFrom::Start(offset))?;
                (f, ())
            }
        };
        let _ = pos;
        let mut total = 0usize;
        while total < dst.len() {
            match reader.read(&mut dst[total..]) {
                Ok(0) => break,
                Ok(n) => total += n,
                Err(ref e) if e.kind() == std::io::ErrorKind::Interrupted => continue,
                Err(e) => return Err(e),
            }
        }
        Ok(total)
    }

    fn seek_to(&mut self, offset: u64) -> std::io::Result<()> {
        match self {
            FileSource::Disc(f) => {
                f.seek(SeekFrom::Start(offset))?;
            }
            FileSource::Overlay(f) => {
                f.seek(SeekFrom::Start(offset))?;
            }
        }
        Ok(())
    }
}

struct OpenHandle {
    source: Mutex<FileSource>,
}

// ---------------------------------------------------------------------------
// Global state & async worker
// ---------------------------------------------------------------------------

struct Hooks {
    touch: Option<TggDvdTouchFn>,
    async_post: Option<TggDvdAsyncPostFn>,
}

struct DiscState {
    _disc: DiscReader,
    partition: Box<dyn PartitionReader>,
    raw_dol: Box<[u8]>,
    fst: FstState,
    auto_invalidation: c_int,
    auto_fatal: c_int,
}

struct WorkItem {
    block_ptr: usize,
    handle: Option<Arc<OpenHandle>>,
}

struct CompletedItem {
    callback: DVDCBCallback,
    result: i32,
    block_ptr: usize,
}

struct WorkerState {
    queue: VecDeque<WorkItem>,
    in_flight: Option<usize>,
    active_count: usize,
    canceled: HashSet<usize>,
    stop: bool,
}

struct DvdSubsystem {
    hooks: Mutex<Hooks>,
    disc: Mutex<Option<DiscState>>,
    // Synchronized storage whose stable address DVDGetCurrentDiskID() returns.
    disk_id_lock: Mutex<()>,
    disk_id: UnsafeCell<DVDDiskID>,
    worker_lock: Mutex<WorkerState>,
    worker_cv: Condvar,
    worker_thread: Mutex<Option<JoinHandle<()>>>,
    completed: Mutex<VecDeque<CompletedItem>>,
}

// Safety: raw pointers in WorkItem/CompletedItem are synchronized through the
// Dolphin DVD command block protocol (caller owns block until state reaches
// END/FATAL/CANCELED or DVDClose drains it). `disk_id` writes are serialized
// by `disk_id_lock`.
unsafe impl Send for DvdSubsystem {}
unsafe impl Sync for DvdSubsystem {}

static SUBSYSTEM: LazyLock<DvdSubsystem> = LazyLock::new(|| DvdSubsystem {
    hooks: Mutex::new(Hooks {
        touch: None,
        async_post: None,
    }),
    disc: Mutex::new(None),
    disk_id_lock: Mutex::new(()),
    disk_id: UnsafeCell::new(DVDDiskID::default()),
    worker_lock: Mutex::new(WorkerState {
        queue: VecDeque::new(),
        in_flight: None,
        active_count: 0,
        canceled: HashSet::new(),
        stop: false,
    }),
    worker_cv: Condvar::new(),
    worker_thread: Mutex::new(None),
    completed: Mutex::new(VecDeque::new()),
});

fn dvd() -> &'static DvdSubsystem {
    &SUBSYSTEM
}

fn lock_unpoisoned<T>(m: &Mutex<T>) -> MutexGuard<'_, T> {
    m.lock().unwrap_or_else(|e| e.into_inner())
}

fn wait_unpoisoned<'a, T>(cv: &Condvar, guard: MutexGuard<'a, T>) -> MutexGuard<'a, T> {
    cv.wait(guard).unwrap_or_else(|e| e.into_inner())
}

fn call_touch(addr: *mut c_void, len: usize) {
    if len == 0 || addr.is_null() {
        return;
    }
    if let Some(f) = lock_unpoisoned(&dvd().hooks).touch {
        unsafe { f(addr, len) };
    }
}

fn call_async_post() {
    if let Some(f) = lock_unpoisoned(&dvd().hooks).async_post {
        unsafe { f() };
    }
}

fn start_worker() -> bool {
    let sub = dvd();
    let mut handle_slot = lock_unpoisoned(&sub.worker_thread);
    if handle_slot.is_some() {
        return true;
    }
    {
        let mut ws = lock_unpoisoned(&sub.worker_lock);
        ws.stop = false;
    }
    match thread::Builder::new().name("tgg-dvd".into()).spawn(worker_loop) {
        Ok(join) => {
            *handle_slot = Some(join);
            true
        }
        Err(_) => false,
    }
}

fn stop_worker() {
    let sub = dvd();
    let join = lock_unpoisoned(&sub.worker_thread).take();
    {
        let mut ws = lock_unpoisoned(&sub.worker_lock);
        ws.stop = true;
        ws.queue.clear();
        ws.canceled.clear();
        sub.worker_cv.notify_all();
    }
    if let Some(j) = join {
        let _ = j.join();
    }
    lock_unpoisoned(&sub.completed).clear();
}

fn worker_loop() {
    let sub = dvd();
    loop {
        let item = {
            let mut ws = lock_unpoisoned(&sub.worker_lock);
            loop {
                if ws.stop {
                    return;
                }
                if let Some(next) = ws.queue.pop_front() {
                    if ws.canceled.remove(&next.block_ptr) {
                        // Already canceled while queued.
                        ws.active_count = ws.active_count.saturating_sub(1);
                        sub.worker_cv.notify_all();
                        continue;
                    }
                    ws.in_flight = Some(next.block_ptr);
                    break next;
                }
                ws = wait_unpoisoned(&sub.worker_cv, ws);
            }
        };

        let block = item.block_ptr as *mut DVDCommandBlock;
        let (cmd, addr, length, offset, cb) = unsafe {
            let b = &*block;
            b.state.store(DVD_STATE_BUSY, Ordering::Release);
            (b.command, b.addr, b.length, b.offset, b.callback)
        };

        let (result, transferred) = match cmd {
            DVD_COMMAND_READ | DVD_COMMAND_BSREAD => {
                if length == 0 {
                    (0, 0u32)
                } else if addr.is_null() {
                    (DVD_RESULT_FATAL_ERROR, 0u32)
                } else if let Some(handle) = &item.handle {
                    let dst = unsafe {
                        std::slice::from_raw_parts_mut(addr as *mut u8, length as usize)
                    };
                    let mut src = lock_unpoisoned(&handle.source);
                    match src.read_at(offset as u64, dst) {
                        Ok(n) => (n as i32, n as u32),
                        Err(_) => (DVD_RESULT_FATAL_ERROR, 0),
                    }
                } else {
                    (DVD_RESULT_FATAL_ERROR, 0)
                }
            }
            DVD_COMMAND_SEEK => {
                if let Some(handle) = &item.handle {
                    let mut src = lock_unpoisoned(&handle.source);
                    match src.seek_to(offset as u64) {
                        Ok(()) => (DVD_RESULT_GOOD, 0),
                        Err(_) => (DVD_RESULT_FATAL_ERROR, 0),
                    }
                } else {
                    (DVD_RESULT_FATAL_ERROR, 0)
                }
            }
            _ => (DVD_RESULT_IGNORED, 0),
        };

        // Publish final block state and enqueue any completion callback BEFORE
        // clearing in_flight / active_count and waking waiters. Otherwise a
        // waiter in DVDReadPrio or tgg_dvd_wait_idle could observe the old
        // DVD_STATE_BUSY or drop a stack-allocated DVDFileInfo before these
        // stores complete.
        {
            let mut ws = lock_unpoisoned(&sub.worker_lock);
            let was_canceled = ws.canceled.remove(&item.block_ptr);
            if !was_canceled {
                let final_state = if result == DVD_RESULT_CANCELED {
                    DVD_STATE_CANCELED
                } else if result == DVD_RESULT_IGNORED {
                    DVD_STATE_IGNORED
                } else if result >= 0 {
                    DVD_STATE_END
                } else {
                    DVD_STATE_FATAL_ERROR
                };
                unsafe {
                    (*block).transferred_size.store(transferred, Ordering::Relaxed);
                    (*block).state.store(final_state, Ordering::Release);
                }
                if let Some(callback) = cb {
                    lock_unpoisoned(&sub.completed).push_back(CompletedItem {
                        callback,
                        result,
                        block_ptr: item.block_ptr,
                    });
                    call_async_post();
                }
            }
            ws.in_flight = None;
            ws.active_count = ws.active_count.saturating_sub(1);
            sub.worker_cv.notify_all();
        }
    }
}

fn enqueue_command(
    block: *mut DVDCommandBlock,
    command: u32,
    addr: *mut c_void,
    length: u32,
    offset: u32,
    callback: Option<DVDCBCallback>,
    handle: Option<Arc<OpenHandle>>,
) {
    unsafe {
        let b = &mut *block;
        b.command = command;
        b.addr = addr;
        b.length = length;
        b.offset = offset;
        b.curr_transfer_size = length;
        b.transferred_size.store(0, Ordering::Relaxed);
        b.callback = callback;
        b.state.store(DVD_STATE_WAITING, Ordering::Release);
    }

    let sub = dvd();
    let mut ws = lock_unpoisoned(&sub.worker_lock);
    ws.canceled.remove(&(block as usize));
    ws.active_count += 1;
    ws.queue.push_back(WorkItem {
        block_ptr: block as usize,
        handle,
    });
    sub.worker_cv.notify_one();
}

fn wait_for_block(block: *const DVDCommandBlock) {
    let key = block as usize;
    let sub = dvd();
    let mut ws = lock_unpoisoned(&sub.worker_lock);
    while ws.in_flight == Some(key) || ws.queue.iter().any(|w| w.block_ptr == key) {
        ws = wait_unpoisoned(&sub.worker_cv, ws);
    }
}

fn retire_block(block: *mut DVDCommandBlock, mark_canceled: bool) {
    if block.is_null() {
        return;
    }
    let key = block as usize;
    let sub = dvd();
    {
        let mut ws = lock_unpoisoned(&sub.worker_lock);
        let before = ws.queue.len();
        ws.queue.retain(|w| w.block_ptr != key);
        let removed = before - ws.queue.len();
        ws.active_count = ws.active_count.saturating_sub(removed);
        if ws.in_flight == Some(key) {
            ws.canceled.insert(key);
            while ws.in_flight == Some(key) {
                ws = wait_unpoisoned(&sub.worker_cv, ws);
            }
        }
        ws.canceled.remove(&key);
        sub.worker_cv.notify_all();
    }
    lock_unpoisoned(&sub.completed).retain(|c| c.block_ptr != key);
    if mark_canceled {
        unsafe {
            (*block).state.store(DVD_STATE_CANCELED, Ordering::Release);
        }
    }
}

fn clone_file_handle(file_info: *const DVDFileInfo) -> Option<Arc<OpenHandle>> {
    let raw = unsafe { (*file_info).handle } as *const OpenHandle;
    if raw.is_null() {
        return None;
    }
    // Safety: `file_info.handle` holds an `Arc::into_raw` reference until `DVDClose`.
    unsafe {
        Arc::increment_strong_count(raw);
        Some(Arc::from_raw(raw))
    }
}

unsafe extern "C" fn cb_for_read_async(result: i32, block: *mut DVDCommandBlock) {
    let file_info = block as *mut DVDFileInfo; // cb is at offset 0 of DVDFileInfo
    if let Some(cb) = unsafe { (*file_info).callback } {
        unsafe { cb(result, file_info) };
    }
}

unsafe extern "C" fn cb_for_seek_async(result: i32, block: *mut DVDCommandBlock) {
    let file_info = block as *mut DVDFileInfo;
    if let Some(cb) = unsafe { (*file_info).callback } {
        unsafe { cb(result, file_info) };
    }
}

// ---------------------------------------------------------------------------
// Direct sync host file access (replaces host/disc.c)
// ---------------------------------------------------------------------------

fn collect_fst_files(fst: &FstState) -> Vec<CString> {
    let mut paths = Vec::new();
    for (idx, entry) in fst.entries.iter().enumerate() {
        if entry.is_dir || entry.name.as_bytes().is_empty() {
            continue;
        }
        if let Ok(cpath) = CString::new(fst.build_path(idx)) {
            paths.push(cpath);
        }
    }
    paths
}

unsafe fn write_c_file_list(
    paths: &[CString],
    out_files: *mut *mut TggDvdFile,
    out_count: *mut usize,
) -> bool {
    if paths.is_empty() {
        unsafe {
            *out_files = std::ptr::null_mut();
            *out_count = 0;
        }
        return true;
    }
    let Some(array_bytes) = paths.len().checked_mul(std::mem::size_of::<TggDvdFile>()) else {
        return false;
    };
    let arr = unsafe { malloc(array_bytes) as *mut TggDvdFile };
    if arr.is_null() {
        return false;
    }
    for (i, cpath) in paths.iter().enumerate() {
        let bytes = cpath.as_bytes_with_nul();
        let buf = unsafe { malloc(bytes.len()) as *mut c_char };
        if buf.is_null() {
            for j in 0..i {
                unsafe { free((*arr.add(j)).path as *mut c_void) };
            }
            unsafe { free(arr as *mut c_void) };
            return false;
        }
        unsafe {
            std::ptr::copy_nonoverlapping(bytes.as_ptr(), buf as *mut u8, bytes.len());
            (*arr.add(i)).path = buf;
        }
    }
    unsafe {
        *out_files = arr;
        *out_count = paths.len();
    }
    true
}

unsafe fn read_source_to_malloc(source: &mut FileSource, length: usize) -> *mut u8 {
    let alloc_len = length.max(1);
    let data = unsafe { malloc(alloc_len) as *mut u8 };
    if data.is_null() {
        return std::ptr::null_mut();
    }
    if length > 0 {
        let dst = unsafe { std::slice::from_raw_parts_mut(data, length) };
        match source.read_at(0, dst) {
            Ok(got) if got >= length => {}
            _ => {
                unsafe { free(data as *mut c_void) };
                return std::ptr::null_mut();
            }
        }
    }
    data
}

// ---------------------------------------------------------------------------
// Host lifecycle API (tgg_dvd_*)
// ---------------------------------------------------------------------------

#[unsafe(no_mangle)]
pub unsafe extern "C" fn tgg_dvd_set_hooks(
    touch: Option<TggDvdTouchFn>,
    async_post: Option<TggDvdAsyncPostFn>,
) {
    // Anchor direct sync exports in this CGU so staticlib bundling retains them.
    let _ = std::hint::black_box([
        tgg_dvd_list_files as *const () as usize,
        tgg_dvd_read_file as *const () as usize,
        host_disc_list as *const () as usize,
        host_disc_read as *const () as usize,
    ]);
    let mut h = lock_unpoisoned(&dvd().hooks);
    h.touch = touch;
    h.async_post = async_post;
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn tgg_dvd_open(disc_path: *const c_char) -> bool {
    if disc_path.is_null() {
        return false;
    }
    let path = match unsafe { CStr::from_ptr(disc_path) }.to_str() {
        Ok(s) => s,
        Err(_) => return false,
    };

    stop_worker();
    *lock_unpoisoned(&dvd().disc) = None;

    let disc_opts = DiscOptions {
        preloader_threads: 1,
        ..Default::default()
    };
    let disc = match DiscReader::new(path, &disc_opts) {
        Ok(d) => d,
        Err(_) => return false,
    };
    let part_opts = PartitionOptions::default();
    let mut partition = match disc.open_partition_kind(PartitionKind::Data, &part_opts) {
        Ok(p) => p,
        Err(_) => return false,
    };
    let meta = match partition.meta() {
        Ok(m) => m,
        Err(_) => return false,
    };
    let fst = match FstState::from_raw_fst(meta.raw_fst.as_ref()) {
        Ok(f) => f,
        Err(_) => return false,
    };

    let hdr = disc.header();
    let mut disk_id = DVDDiskID::default();
    disk_id.game_name.copy_from_slice(&hdr.game_id[..4]);
    disk_id.company.copy_from_slice(&hdr.game_id[4..6]);
    disk_id.disk_number = hdr.disc_num;
    disk_id.game_version = hdr.disc_version;
    disk_id.streaming = hdr.audio_streaming;
    disk_id.streaming_buf_size = hdr.audio_stream_buf_size;

    {
        let _guard = lock_unpoisoned(&dvd().disk_id_lock);
        unsafe { *dvd().disk_id.get() = disk_id };
    }

    let raw_dol: Box<[u8]> = meta.raw_dol.as_ref().to_vec().into_boxed_slice();
    *lock_unpoisoned(&dvd().disc) = Some(DiscState {
        _disc: disc,
        partition,
        raw_dol,
        fst,
        auto_invalidation: FALSE,
        auto_fatal: FALSE,
    });
    if !start_worker() {
        *lock_unpoisoned(&dvd().disc) = None;
        return false;
    }
    true
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn tgg_dvd_close() {
    stop_worker();
    *lock_unpoisoned(&dvd().disc) = None;
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn tgg_dvd_overlay_files(files: *const TggOverlayFile, count: usize) {
    let mut specs = Vec::with_capacity(count);
    if !files.is_null() && count > 0 {
        let slice = unsafe { std::slice::from_raw_parts(files, count) };
        for f in slice {
            if f.disc_path.is_null() || f.host_path.is_null() || f.size > u32::MAX as usize {
                continue;
            }
            let Ok(disc_path) = unsafe { CStr::from_ptr(f.disc_path) }.to_str() else {
                continue;
            };
            let Ok(host_path) = unsafe { CStr::from_ptr(f.host_path) }.to_str() else {
                continue;
            };
            specs.push(OverlaySpec {
                disc_path: disc_path.to_string(),
                host_path: PathBuf::from(host_path),
                size: f.size as u32,
            });
        }
    }
    if let Some(state) = &mut *lock_unpoisoned(&dvd().disc) {
        state.fst.rebuild(&specs);
    }
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn tgg_dvd_list_files(
    files: *mut *mut TggDvdFile,
    count: *mut usize,
) -> bool {
    if files.is_null() || count.is_null() {
        return false;
    }
    let paths = {
        let guard = lock_unpoisoned(&dvd().disc);
        let Some(state) = &*guard else {
            return false;
        };
        collect_fst_files(&state.fst)
    };
    unsafe { write_c_file_list(&paths, files, count) }
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn tgg_dvd_read_file(path: *const c_char, size: *mut usize) -> *mut u8 {
    if path.is_null() || size.is_null() {
        return std::ptr::null_mut();
    }
    let Ok(path_str) = unsafe { CStr::from_ptr(path) }.to_str() else {
        return std::ptr::null_mut();
    };

    enum PendingOpen {
        Overlay(PathBuf),
        Disc(OwnedFileReader),
    }

    let (pending, length) = {
        let guard = lock_unpoisoned(&dvd().disc);
        let Some(state) = &*guard else {
            return std::ptr::null_mut();
        };
        let Some(entrynum) = state.fst.path_to_entrynum(path_str) else {
            return std::ptr::null_mut();
        };
        let Some((_, entry)) = state.fst.entry_by_num(entrynum) else {
            return std::ptr::null_mut();
        };
        if entry.is_dir {
            return std::ptr::null_mut();
        }
        let length = entry.next_or_length as usize;
        let pending = if let Some(host_path) = &entry.overlay_path {
            PendingOpen::Overlay(host_path.clone())
        } else if let Some(node) = entry.disc_node {
            match state.partition.clone().into_open_file(node) {
                Ok(f) => PendingOpen::Disc(f),
                Err(_) => return std::ptr::null_mut(),
            }
        } else {
            return std::ptr::null_mut();
        };
        (pending, length)
    };

    let mut source = match pending {
        PendingOpen::Overlay(host_path) => match File::open(host_path) {
            Ok(f) => FileSource::Overlay(f),
            Err(_) => return std::ptr::null_mut(),
        },
        PendingOpen::Disc(f) => FileSource::Disc(f),
    };

    let data = unsafe { read_source_to_malloc(&mut source, length) };
    if !data.is_null() {
        unsafe { *size = length };
    }
    data
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn host_disc_list(
    files: *mut *mut TggDvdFile,
    count: *mut usize,
) -> bool {
    unsafe { tgg_dvd_list_files(files, count) }
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn host_disc_read(path: *const c_char, size: *mut usize) -> *mut u8 {
    unsafe { tgg_dvd_read_file(path, size) }
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn tgg_dvd_wait_idle() {
    let sub = dvd();
    let mut ws = lock_unpoisoned(&sub.worker_lock);
    while ws.active_count > 0 {
        ws = wait_unpoisoned(&sub.worker_cv, ws);
    }
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn tgg_dvd_deliver() -> c_int {
    let sub = dvd();
    let mut delivered = 0;
    loop {
        let next = lock_unpoisoned(&sub.completed).pop_front();
        match next {
            Some(done) => {
                delivered += 1;
                unsafe { (done.callback)(done.result, done.block_ptr as *mut DVDCommandBlock) };
            }
            None => return delivered,
        }
    }
}

// ---------------------------------------------------------------------------
// Dolphin SDK DVD API
// ---------------------------------------------------------------------------

#[unsafe(no_mangle)]
pub unsafe extern "C" fn DVDInit() {}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn DVDReset() {}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn DVDResetRequired() -> c_int {
    FALSE
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn DVDPause() {}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn DVDResume() {}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn DVDGetDriveStatus() -> i32 {
    if lock_unpoisoned(&dvd().disc).is_some() {
        DVD_STATE_END
    } else {
        DVD_STATE_NO_DISK
    }
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn DVDCheckDisk() -> c_int {
    if lock_unpoisoned(&dvd().disc).is_some() {
        TRUE
    } else {
        FALSE
    }
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn DVDGetCurrentDiskID() -> *mut DVDDiskID {
    let _guard = lock_unpoisoned(&dvd().disk_id_lock);
    dvd().disk_id.get()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn DVDGetDOLLocation(out_size: *mut i32) -> *const u8 {
    let guard = lock_unpoisoned(&dvd().disc);
    let Some(state) = &*guard else {
        if !out_size.is_null() {
            unsafe { *out_size = 0 };
        }
        return std::ptr::null();
    };
    if !out_size.is_null() {
        unsafe { *out_size = state.raw_dol.len() as i32 };
    }
    state.raw_dol.as_ptr()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn DVDGetCommandBlockStatus(block: *const DVDCommandBlock) -> i32 {
    if block.is_null() {
        return DVD_STATE_END;
    }
    unsafe { (*block).state.load(Ordering::Acquire) }
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn DVDGetFileInfoStatus(file_info: *const DVDFileInfo) -> i32 {
    if file_info.is_null() {
        return DVD_STATE_END;
    }
    unsafe { (*file_info).cb.state.load(Ordering::Acquire) }
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn DVDGetTransferredSize(file_info: *mut DVDFileInfo) -> i32 {
    if file_info.is_null() {
        return 0;
    }
    unsafe { (*file_info).cb.transferred_size.load(Ordering::Relaxed) as i32 }
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn DVDSetAutoInvalidation(auto_inval: c_int) -> c_int {
    let mut guard = lock_unpoisoned(&dvd().disc);
    if let Some(state) = &mut *guard {
        let prev = state.auto_invalidation;
        state.auto_invalidation = auto_inval;
        prev
    } else {
        FALSE
    }
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn DVDSetAutoFatalMessaging(enable: c_int) -> c_int {
    let mut guard = lock_unpoisoned(&dvd().disc);
    if let Some(state) = &mut *guard {
        let prev = state.auto_fatal;
        state.auto_fatal = enable;
        prev
    } else {
        FALSE
    }
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn DVDConvertPathToEntrynum(path_ptr: *const c_char) -> i32 {
    if path_ptr.is_null() {
        return -1;
    }
    let Ok(path) = unsafe { CStr::from_ptr(path_ptr) }.to_str() else {
        return -1;
    };
    let guard = lock_unpoisoned(&dvd().disc);
    let Some(state) = &*guard else {
        return -1;
    };
    state.fst.path_to_entrynum(path).unwrap_or(-1)
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn DVDConvertEntrynumToPath(
    entrynum: i32,
    path: *mut c_char,
    maxlen: u32,
) -> c_int {
    if path.is_null() || maxlen == 0 {
        return FALSE;
    }
    unsafe { *path = 0 };
    let guard = lock_unpoisoned(&dvd().disc);
    let Some(state) = &*guard else {
        return FALSE;
    };
    let Some((idx, _)) = state.fst.entry_by_num(entrynum) else {
        return FALSE;
    };
    let full = state.fst.build_path(idx);
    let bytes = full.as_bytes();
    let copy_len = bytes.len().min((maxlen - 1) as usize);
    unsafe {
        std::ptr::copy_nonoverlapping(bytes.as_ptr(), path as *mut u8, copy_len);
        *path.add(copy_len) = 0;
    }
    if bytes.len() < maxlen as usize {
        TRUE
    } else {
        FALSE
    }
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn DVDFastOpen(entrynum: i32, file_info: *mut DVDFileInfo) -> c_int {
    if file_info.is_null() {
        return FALSE;
    }
    let guard = lock_unpoisoned(&dvd().disc);
    let Some(state) = &*guard else {
        return FALSE;
    };
    let Some((_, entry)) = state.fst.entry_by_num(entrynum) else {
        return FALSE;
    };
    if entry.is_dir {
        return FALSE;
    }

    let source = if let Some(host_path) = &entry.overlay_path {
        match File::open(host_path) {
            Ok(f) => FileSource::Overlay(f),
            Err(_) => return FALSE,
        }
    } else if let Some(node) = entry.disc_node {
        match state.partition.clone().into_open_file(node) {
            Ok(f) => FileSource::Disc(f),
            Err(_) => return FALSE,
        }
    } else {
        return FALSE;
    };

    let arc = Arc::new(OpenHandle {
        source: Mutex::new(source),
    });
    unsafe {
        let fi = &mut *file_info;
        fi.start_addr = 0;
        fi.length = entry.next_or_length;
        fi.callback = None;
        fi.cb.transferred_size.store(0, Ordering::Relaxed);
        fi.cb.state.store(DVD_STATE_END, Ordering::Release);
        fi.handle = Arc::into_raw(arc) as *mut c_void;
    }
    TRUE
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn DVDOpen(file_name: *const c_char, file_info: *mut DVDFileInfo) -> c_int {
    let entrynum = unsafe { DVDConvertPathToEntrynum(file_name) };
    if entrynum < 0 {
        return FALSE;
    }
    unsafe { DVDFastOpen(entrynum, file_info) }
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn DVDClose(file_info: *mut DVDFileInfo) -> c_int {
    if file_info.is_null() {
        return FALSE;
    }
    unsafe {
        retire_block(&mut (*file_info).cb, false);
        let raw = (*file_info).handle as *const OpenHandle;
        (*file_info).handle = std::ptr::null_mut();
        if !raw.is_null() {
            drop(Arc::from_raw(raw));
        }
        (*file_info).cb.state.store(DVD_STATE_END, Ordering::Release);
    }
    TRUE
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn DVDReadAsyncPrio(
    file_info: *mut DVDFileInfo,
    addr: *mut c_void,
    length: i32,
    offset: i32,
    callback: Option<DVDCallback>,
    _prio: i32,
) -> c_int {
    if file_info.is_null() || addr.is_null() || length < 0 || offset < 0 {
        return FALSE;
    }
    call_touch(addr, length as usize);
    let handle = clone_file_handle(file_info);
    unsafe {
        (*file_info).callback = callback;
        let cb: Option<DVDCBCallback> = if callback.is_some() {
            Some(cb_for_read_async)
        } else {
            None
        };
        enqueue_command(
            &mut (*file_info).cb,
            DVD_COMMAND_READ,
            addr,
            length as u32,
            offset as u32,
            cb,
            handle,
        );
    }
    TRUE
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn DVDReadPrio(
    file_info: *mut DVDFileInfo,
    addr: *mut c_void,
    length: i32,
    offset: i32,
    prio: i32,
) -> i32 {
    if unsafe { DVDReadAsyncPrio(file_info, addr, length, offset, None, prio) } == FALSE {
        return DVD_RESULT_FATAL_ERROR;
    }
    unsafe {
        wait_for_block(&(*file_info).cb);
        let state = (*file_info).cb.state.load(Ordering::Acquire);
        if state == DVD_STATE_END {
            (*file_info).cb.transferred_size.load(Ordering::Relaxed) as i32
        } else if state == DVD_STATE_CANCELED {
            DVD_RESULT_CANCELED
        } else {
            DVD_RESULT_FATAL_ERROR
        }
    }
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn DVDSeekAsyncPrio(
    file_info: *mut DVDFileInfo,
    offset: i32,
    callback: Option<DVDCallback>,
    _prio: i32,
) -> c_int {
    if file_info.is_null() || offset < 0 {
        return FALSE;
    }
    let handle = clone_file_handle(file_info);
    unsafe {
        (*file_info).callback = callback;
        let cb: Option<DVDCBCallback> = if callback.is_some() {
            Some(cb_for_seek_async)
        } else {
            None
        };
        enqueue_command(
            &mut (*file_info).cb,
            DVD_COMMAND_SEEK,
            std::ptr::null_mut(),
            0,
            offset as u32,
            cb,
            handle,
        );
    }
    TRUE
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn DVDSeekPrio(file_info: *mut DVDFileInfo, offset: i32, prio: i32) -> i32 {
    if unsafe { DVDSeekAsyncPrio(file_info, offset, None, prio) } == FALSE {
        return DVD_RESULT_FATAL_ERROR;
    }
    unsafe {
        wait_for_block(&(*file_info).cb);
        let state = (*file_info).cb.state.load(Ordering::Acquire);
        if state == DVD_STATE_END {
            DVD_RESULT_GOOD
        } else if state == DVD_STATE_CANCELED {
            DVD_RESULT_CANCELED
        } else {
            DVD_RESULT_FATAL_ERROR
        }
    }
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn DVDGetCurrentDir(path: *mut c_char, maxlen: u32) -> c_int {
    if path.is_null() || maxlen == 0 {
        return FALSE;
    }
    let guard = lock_unpoisoned(&dvd().disc);
    let cur = guard
        .as_ref()
        .map(|s| s.fst.current_path.as_str())
        .unwrap_or("/");
    let bytes = cur.as_bytes();
    let copy_len = bytes.len().min((maxlen - 1) as usize);
    unsafe {
        std::ptr::copy_nonoverlapping(bytes.as_ptr(), path as *mut u8, copy_len);
        *path.add(copy_len) = 0;
    }
    TRUE
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn DVDChangeDir(dir_name: *const c_char) -> c_int {
    let entry_num = unsafe { DVDConvertPathToEntrynum(dir_name) };
    if entry_num < 0 {
        return FALSE;
    }
    let mut guard = lock_unpoisoned(&dvd().disc);
    let Some(state) = &mut *guard else {
        return FALSE;
    };
    let Some((idx, entry)) = state.fst.entry_by_num(entry_num) else {
        return FALSE;
    };
    if !entry.is_dir {
        return FALSE;
    }
    state.fst.current_dir = idx;
    state.fst.current_path = state.fst.build_path(idx);
    TRUE
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn DVDFastOpenDir(entrynum: i32, dir: *mut DVDDir) -> c_int {
    if dir.is_null() {
        return FALSE;
    }
    let guard = lock_unpoisoned(&dvd().disc);
    let Some(state) = &*guard else {
        return FALSE;
    };
    let Some((idx, entry)) = state.fst.entry_by_num(entrynum) else {
        return FALSE;
    };
    if !entry.is_dir {
        return FALSE;
    }
    unsafe {
        (*dir).entry_num = entrynum as u32;
        (*dir).location = (idx as u32) + 1;
        (*dir).next = entry.next_or_length;
    }
    TRUE
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn DVDOpenDir(dir_name: *const c_char, dir: *mut DVDDir) -> c_int {
    let entrynum = unsafe { DVDConvertPathToEntrynum(dir_name) };
    if entrynum < 0 {
        return FALSE;
    }
    unsafe { DVDFastOpenDir(entrynum, dir) }
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn DVDReadDir(dir: *mut DVDDir, dirent: *mut DVDDirEntry) -> c_int {
    if dir.is_null() || dirent.is_null() {
        return FALSE;
    }
    let guard = lock_unpoisoned(&dvd().disc);
    let Some(state) = &*guard else {
        return FALSE;
    };
    let loc = unsafe { (*dir).location } as usize;
    let next = unsafe { (*dir).next } as usize;
    if loc >= next || loc >= state.fst.entries.len() {
        return FALSE;
    }
    let entry = &state.fst.entries[loc];
    unsafe {
        (*dirent).entry_num = entry.entry_num as u32;
        (*dirent).is_dir = if entry.is_dir { TRUE } else { FALSE };
        (*dirent).name = if entry.name.as_bytes().is_empty() {
            std::ptr::null_mut()
        } else {
            entry.name.as_ptr() as *mut c_char
        };
        (*dir).location = if entry.is_dir {
            let n = entry.next_or_length as usize;
            if n > loc { n as u32 } else { (loc + 1) as u32 }
        } else {
            (loc + 1) as u32
        };
    }
    TRUE
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn DVDCloseDir(_dir: *mut DVDDir) -> c_int {
    TRUE
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn DVDRewindDir(dir: *mut DVDDir) {
    if dir.is_null() {
        return;
    }
    let guard = lock_unpoisoned(&dvd().disc);
    let Some(state) = &*guard else {
        return;
    };
    let entry_num = unsafe { (*dir).entry_num } as i32;
    if let Some((idx, _)) = state.fst.entry_by_num(entry_num) {
        unsafe { (*dir).location = (idx as u32) + 1 };
    }
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn DVDCancelAsync(
    block: *mut DVDCommandBlock,
    callback: Option<DVDCBCallback>,
) -> c_int {
    retire_block(block, true);
    if let Some(cb) = callback {
        unsafe { cb(DVD_RESULT_GOOD, block) };
    }
    TRUE
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn DVDCancel(block: *mut DVDCommandBlock) -> i32 {
    retire_block(block, true);
    DVD_RESULT_GOOD
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn DVDCancelAllAsync(callback: Option<DVDCBCallback>) -> c_int {
    let sub = dvd();
    {
        let mut ws = lock_unpoisoned(&sub.worker_lock);
        while let Some(w) = ws.queue.pop_front() {
            unsafe {
                (*(w.block_ptr as *mut DVDCommandBlock))
                    .state
                    .store(DVD_STATE_CANCELED, Ordering::Release);
            }
            ws.active_count = ws.active_count.saturating_sub(1);
        }
        if let Some(cur) = ws.in_flight {
            ws.canceled.insert(cur);
            while ws.in_flight == Some(cur) {
                ws = wait_unpoisoned(&sub.worker_cv, ws);
            }
            unsafe {
                (*(cur as *mut DVDCommandBlock))
                    .state
                    .store(DVD_STATE_CANCELED, Ordering::Release);
            }
        }
        sub.worker_cv.notify_all();
    }
    lock_unpoisoned(&sub.completed).clear();
    if let Some(cb) = callback {
        unsafe { cb(DVD_RESULT_CANCELED, std::ptr::null_mut()) };
    }
    TRUE
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn DVDCancelAll() -> i32 {
    unsafe { DVDCancelAllAsync(None) };
    DVD_RESULT_GOOD
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn DVDReadDiskID(
    block: *mut DVDCommandBlock,
    disk_id: *mut DVDDiskID,
    callback: Option<DVDCBCallback>,
) -> c_int {
    let id = {
        let _guard = lock_unpoisoned(&dvd().disk_id_lock);
        unsafe { *dvd().disk_id.get() }
    };
    if !disk_id.is_null() {
        unsafe { *disk_id = id };
    }
    if !block.is_null() {
        unsafe {
            (*block).transferred_size.store(0, Ordering::Relaxed);
            (*block).state.store(DVD_STATE_END, Ordering::Release);
        }
    }
    if let Some(cb) = callback {
        unsafe { cb(DVD_RESULT_GOOD, block) };
    }
    TRUE
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn DVDInquiryAsync(
    block: *mut DVDCommandBlock,
    info: *mut DVDDriveInfo,
    callback: Option<DVDCBCallback>,
) -> c_int {
    if !info.is_null() {
        unsafe { std::ptr::write_bytes(info, 0, 1) };
    }
    if !block.is_null() {
        unsafe {
            (*block).transferred_size.store(0, Ordering::Relaxed);
            (*block).state.store(DVD_STATE_END, Ordering::Release);
        }
    }
    if let Some(cb) = callback {
        unsafe { cb(DVD_RESULT_GOOD, block) };
    }
    TRUE
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn DVDInquiry(block: *mut DVDCommandBlock, info: *mut DVDDriveInfo) -> i32 {
    unsafe { DVDInquiryAsync(block, info, None) };
    DVD_RESULT_GOOD
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn DVDCompareDiskID(id1: *const DVDDiskID, id2: *const DVDDiskID) -> c_int {
    if id1.is_null() || id2.is_null() {
        return FALSE;
    }
    let a = unsafe { &*id1 };
    let b = unsafe { &*id2 };
    let eq = a.game_name == b.game_name
        && a.company == b.company
        && a.disk_number == b.disk_number
        && a.game_version == b.game_version;
    if eq { TRUE } else { FALSE }
}

// Immediate-complete stubs for legacy disc-streaming / disc-change commands
// that Melee does not use on PC.
fn complete_ignored(
    block: *mut DVDCommandBlock,
    cmd: u32,
    callback: Option<DVDCBCallback>,
) -> c_int {
    if block.is_null() {
        return FALSE;
    }
    unsafe {
        (*block).command = cmd;
        (*block).transferred_size.store(0, Ordering::Relaxed);
        (*block).state.store(DVD_STATE_IGNORED, Ordering::Release);
    }
    if let Some(cb) = callback {
        unsafe { cb(DVD_RESULT_IGNORED, block) };
    }
    TRUE
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn DVDPrepareStreamAbsAsync(
    block: *mut DVDCommandBlock,
    _length: u32,
    _offset: u32,
    callback: Option<DVDCBCallback>,
) -> c_int {
    complete_ignored(block, DVD_COMMAND_INITSTREAM, callback)
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn DVDPrepareStreamAsync(
    file_info: *mut DVDFileInfo,
    length: u32,
    offset: u32,
    callback: Option<DVDCallback>,
) -> c_int {
    if file_info.is_null() {
        return FALSE;
    }
    unsafe {
        (*file_info).callback = callback;
        DVDPrepareStreamAbsAsync(&mut (*file_info).cb, length, offset, Some(cb_for_read_async))
    }
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn DVDPrepareStream(
    _file_info: *mut DVDFileInfo,
    _length: u32,
    _offset: u32,
) -> i32 {
    DVD_RESULT_IGNORED
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn DVDCancelStreamAsync(
    block: *mut DVDCommandBlock,
    callback: Option<DVDCBCallback>,
) -> c_int {
    if !block.is_null() {
        unsafe { (*block).state.store(DVD_STATE_CANCELED, Ordering::Release) };
    }
    if let Some(cb) = callback {
        unsafe { cb(DVD_RESULT_CANCELED, block) };
    }
    TRUE
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn DVDCancelStream(block: *mut DVDCommandBlock) -> i32 {
    if !block.is_null() {
        unsafe { (*block).state.store(DVD_STATE_CANCELED, Ordering::Release) };
    }
    DVD_RESULT_GOOD
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn DVDStopStreamAtEndAsync(
    block: *mut DVDCommandBlock,
    callback: Option<DVDCBCallback>,
) -> c_int {
    if !block.is_null() {
        unsafe { (*block).state.store(DVD_STATE_END, Ordering::Release) };
    }
    if let Some(cb) = callback {
        unsafe { cb(DVD_RESULT_GOOD, block) };
    }
    TRUE
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn DVDStopStreamAtEnd(block: *mut DVDCommandBlock) -> i32 {
    if !block.is_null() {
        unsafe { (*block).state.store(DVD_STATE_END, Ordering::Release) };
    }
    DVD_RESULT_GOOD
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn DVDGetStreamErrorStatusAsync(
    block: *mut DVDCommandBlock,
    callback: Option<DVDCBCallback>,
) -> c_int {
    complete_ignored(block, DVD_COMMAND_REQUEST_AUDIO_ERROR, callback)
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn DVDGetStreamErrorStatus(_block: *mut DVDCommandBlock) -> i32 {
    DVD_RESULT_IGNORED
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn DVDGetStreamPlayAddrAsync(
    block: *mut DVDCommandBlock,
    callback: Option<DVDCBCallback>,
) -> c_int {
    complete_ignored(block, DVD_COMMAND_REQUEST_PLAY_ADDR, callback)
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn DVDGetStreamPlayAddr(_block: *mut DVDCommandBlock) -> i32 {
    0
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn DVDGetStreamStartAddrAsync(
    block: *mut DVDCommandBlock,
    callback: Option<DVDCBCallback>,
) -> c_int {
    complete_ignored(block, DVD_COMMAND_REQUEST_START_ADDR, callback)
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn DVDGetStreamStartAddr(_block: *mut DVDCommandBlock) -> i32 {
    0
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn DVDGetStreamLengthAsync(
    block: *mut DVDCommandBlock,
    callback: Option<DVDCBCallback>,
) -> c_int {
    complete_ignored(block, DVD_COMMAND_REQUEST_LENGTH, callback)
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn DVDGetStreamLength(_block: *mut DVDCommandBlock) -> i32 {
    0
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn DVDChangeDiskAsyncForBS(
    block: *mut DVDCommandBlock,
    callback: Option<DVDCBCallback>,
) -> c_int {
    complete_ignored(block, DVD_COMMAND_BS_CHANGE_DISK, callback)
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn DVDChangeDiskAsync(
    block: *mut DVDCommandBlock,
    _id: *mut DVDDiskID,
    callback: Option<DVDCBCallback>,
) -> c_int {
    complete_ignored(block, DVD_COMMAND_BS_CHANGE_DISK, callback)
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn DVDChangeDisk(_block: *mut DVDCommandBlock, _id: *mut DVDDiskID) -> i32 {
    DVD_RESULT_IGNORED
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn DVDStopMotorAsync(
    block: *mut DVDCommandBlock,
    callback: Option<DVDCBCallback>,
) -> c_int {
    if !block.is_null() {
        unsafe { (*block).state.store(DVD_STATE_END, Ordering::Release) };
    }
    if let Some(cb) = callback {
        unsafe { cb(DVD_RESULT_GOOD, block) };
    }
    TRUE
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn DVDStopMotor(_block: *mut DVDCommandBlock) -> i32 {
    DVD_RESULT_GOOD
}

#[cfg(test)]
mod tests {
    use super::*;
    use std::io::Write;

    #[test]
    fn sync_read_publishes_state_before_waking_waiter() {
        let mut path = std::env::temp_dir();
        path.push(format!("tgg-dvd-sync-test-{}.bin", std::process::id()));
        let payload: Vec<u8> = (0..1024u32).map(|i| (i.wrapping_mul(37) & 0xFF) as u8).collect();
        {
            let mut f = File::create(&path).unwrap();
            f.write_all(&payload).unwrap();
        }

        assert!(start_worker());
        let file = File::open(&path).unwrap();
        let handle = Arc::new(OpenHandle {
            source: Mutex::new(FileSource::Overlay(file)),
        });
        let mut buf = vec![0u8; payload.len()];

        let mut fi = DVDFileInfo {
            cb: DVDCommandBlock {
                next: std::ptr::null_mut(),
                prev: std::ptr::null_mut(),
                command: 0,
                state: AtomicI32::new(DVD_STATE_END),
                offset: 0,
                length: 0,
                addr: std::ptr::null_mut(),
                curr_transfer_size: 0,
                transferred_size: AtomicU32::new(0),
                id: std::ptr::null_mut(),
                callback: None,
                user_data: std::ptr::null_mut(),
            },
            start_addr: 0,
            length: payload.len() as u32,
            callback: None,
            handle: Arc::into_raw(handle) as *mut c_void,
        };

        for _ in 0..2000 {
            buf.fill(0);
            let got = unsafe {
                DVDReadPrio(
                    &mut fi,
                    buf.as_mut_ptr() as *mut c_void,
                    payload.len() as i32,
                    0,
                    2,
                )
            };
            assert_eq!(got, payload.len() as i32);
            assert_eq!(buf, payload);
        }

        unsafe {
            DVDClose(&mut fi);
        }
        stop_worker();
        let _ = std::fs::remove_file(&path);
    }

    #[test]
    fn direct_sync_helpers_null_guards_and_allocations() {
        unsafe {
            let mut out_files: *mut TggDvdFile = std::ptr::null_mut();
            let mut out_count: usize = 99;
            assert!(!tgg_dvd_list_files(std::ptr::null_mut(), &mut out_count));
            assert!(!tgg_dvd_list_files(&mut out_files, std::ptr::null_mut()));
            assert!(!host_disc_list(&mut out_files, &mut out_count));

            let mut size: usize = 99;
            assert!(tgg_dvd_read_file(std::ptr::null(), &mut size).is_null());
            assert!(tgg_dvd_read_file(c"/PlFxNr.dat".as_ptr(), std::ptr::null_mut()).is_null());
            assert!(host_disc_read(c"/PlFxNr.dat".as_ptr(), &mut size).is_null());

            // Test C file list allocation and cleanup.
            let sample = vec![
                CString::new("/PlFxNr.dat").unwrap(),
                CString::new("/audio/bgm.hps").unwrap(),
            ];
            assert!(write_c_file_list(&sample, &mut out_files, &mut out_count));
            assert_eq!(out_count, 2);
            assert!(!out_files.is_null());
            let p0 = CStr::from_ptr((*out_files.add(0)).path).to_str().unwrap();
            let p1 = CStr::from_ptr((*out_files.add(1)).path).to_str().unwrap();
            assert_eq!(p0, "/PlFxNr.dat");
            assert_eq!(p1, "/audio/bgm.hps");
            for i in 0..out_count {
                free((*out_files.add(i)).path as *mut c_void);
            }
            free(out_files as *mut c_void);

            // Empty list succeeds with NULL pointer and 0 count.
            assert!(write_c_file_list(&[], &mut out_files, &mut out_count));
            assert!(out_files.is_null());
            assert_eq!(out_count, 0);

            // Direct overlay file read to malloc buffer (including 0-byte file).
            let mut path = std::env::temp_dir();
            path.push(format!("tgg-dvd-direct-test-{}.bin", std::process::id()));
            let payload = b"melee-direct-read-test";
            std::fs::write(&path, payload).unwrap();
            let mut src = FileSource::Overlay(File::open(&path).unwrap());
            let ptr = read_source_to_malloc(&mut src, payload.len());
            assert!(!ptr.is_null());
            assert_eq!(std::slice::from_raw_parts(ptr, payload.len()), payload);
            free(ptr as *mut c_void);

            let empty_ptr = read_source_to_malloc(&mut src, 0);
            assert!(!empty_ptr.is_null());
            free(empty_ptr as *mut c_void);

            // Short read fails cleanly and frees buffer.
            let short_ptr = read_source_to_malloc(&mut src, payload.len() + 16);
            assert!(short_ptr.is_null());
            let _ = std::fs::remove_file(&path);
        }
    }

    #[test]
    fn public_disk_id_pointer_is_synchronized() {
        unsafe {
            let ptr = DVDGetCurrentDiskID();
            assert!(!ptr.is_null());
            let mut copy = DVDDiskID::default();
            assert_eq!(DVDReadDiskID(std::ptr::null_mut(), &mut copy, None), TRUE);
            assert_eq!(copy.game_name, (*ptr).game_name);
        }
    }
}
