// SPDX-License-Identifier: GPL-3.0-or-later
//! GameCube GX texture & TLUT decoders + epoch-aware GPU texture cache.
//!
//! All formats decode to row-major RGBA8 (`width * height * 4` bytes).
//! Crucially, `GX_TF_I4` and `GX_TF_I8` replicate intensity into ALL four
//! channels `(I, I, I, I)` to match GameCube GX hardware (required for SIS
//! fonts, shadows, masks, and particles that sample `GX_CA_TEXA`).

use std::collections::HashMap;

use gx_texture::{DecodeOptions, IntensityAlpha, PaletteFormat, TextureFormat};

use crate::gpu_ffi::{tgg_gpu_tex_create, tgg_gpu_tex_destroy, tgg_gpu_tex_upload, TggGpu};
use crate::state::gx_get_tex_buffer_size;
use crate::types::*;

// GX TLUT formats (GXEnum.h)
pub const GX_TL_IA8: u32 = 0;
pub const GX_TL_RGB565: u32 = 1;
pub const GX_TL_RGB5A3: u32 = 2;

const GX_DECODE_OPTS: DecodeOptions =
    DecodeOptions::new().with_intensity_alpha(IntensityAlpha::Replicate);

fn gx_texture_format(fmt: u32) -> Option<TextureFormat> {
    match fmt {
        GX_TF_I4 | GX_CTF_R4 | GX_CTF_Z4 => Some(TextureFormat::I4),
        GX_TF_I8 | GX_TF_Z8 | GX_CTF_A8 | GX_CTF_R8 | GX_CTF_G8 | GX_CTF_B8 | GX_CTF_Z8M
        | GX_CTF_Z8L => Some(TextureFormat::I8),
        GX_TF_IA4 | GX_CTF_RA4 => Some(TextureFormat::Ia4),
        GX_TF_IA8 | GX_TF_Z16 | GX_CTF_RA8 | GX_CTF_RG8 | GX_CTF_GB8 | GX_CTF_Z16L => {
            Some(TextureFormat::Ia8)
        }
        GX_TF_RGB565 => Some(TextureFormat::Rgb565),
        GX_TF_RGB5A3 => Some(TextureFormat::Rgb5a3),
        GX_TF_RGBA8 | GX_TF_Z24X8 => Some(TextureFormat::Rgba8),
        GX_TF_C4 => Some(TextureFormat::Ci4),
        GX_TF_C8 => Some(TextureFormat::Ci8),
        GX_TF_C14X2 => Some(TextureFormat::Ci14x2),
        GX_TF_CMPR => Some(TextureFormat::Cmpr),
        _ => None,
    }
}

pub fn decode_tlut(raw: &[u8], fmt: u32, num_entries: usize) -> Vec<[u8; 4]> {
    let count = num_entries.min(raw.len() / 2);
    let Ok(pal_fmt) = PaletteFormat::from_gx(fmt) else {
        return vec![[255, 0, 255, 255]; count];
    };
    let mut out = vec![[0u8; 4]; count];
    let _ = gx_texture::decode_palette_into(raw, pal_fmt, &mut out);
    out
}

pub fn decode_level_into(
    data: &[u8],
    w: usize,
    h: usize,
    fmt: u32,
    pal: Option<&[[u8; 4]]>,
    out: &mut Vec<u8>,
) {
    let pixel_bytes = w.saturating_mul(h).saturating_mul(4);
    out.resize(pixel_bytes, 0);
    let Some(tex_fmt) = gx_texture_format(fmt) else {
        out.fill(255);
        return;
    };
    let (Ok(w16), Ok(h16)) = (u16::try_from(w), u16::try_from(h)) else {
        out.fill(0);
        return;
    };
    let pal_arg = if tex_fmt.is_paletted() {
        Some(pal.unwrap_or(&[]))
    } else {
        None
    };
    if gx_texture::decode_into(data, w16, h16, tex_fmt, pal_arg, GX_DECODE_OPTS, out).is_err() {
        out.fill(0);
    }
}

pub fn decode_level(
    data: &[u8],
    w: usize,
    h: usize,
    fmt: u32,
    pal: Option<&[[u8; 4]]>,
) -> Vec<u8> {
    let mut out = Vec::new();
    decode_level_into(data, w, h, fmt, pal, &mut out);
    out
}

pub fn is_paletted(fmt: u32) -> bool {
    gx_texture_format(fmt).is_some_and(TextureFormat::is_paletted)
}

/// Fast 4-lane 64-bit hash for detecting CPU mutations to GameCube texture
/// buffers after `GXInvalidateTexAll()`.
#[inline]
fn fast_hash_64(seed: u64, bytes: &[u8]) -> u64 {
    const P1: u64 = 0x9E37_79B1_85EB_CA87;
    const P2: u64 = 0xC2B2_AE3D_27D4_EB4F;
    const P3: u64 = 0x1656_67B1_9E37_79F9;
    const P4: u64 = 0x85EB_CA77_C2B2_AE63;
    const P5: u64 = 0x27D4_EB2F_1656_67C5;

    let mut s0 = seed ^ P1;
    let mut s1 = seed.wrapping_add(P2);
    let mut s2 = seed.wrapping_sub(P3);
    let mut s3 = seed ^ P4;

    let mut chunks = bytes.chunks_exact(32);
    for c in &mut chunks {
        let a = u64::from_ne_bytes([c[0], c[1], c[2], c[3], c[4], c[5], c[6], c[7]]);
        let b = u64::from_ne_bytes([c[8], c[9], c[10], c[11], c[12], c[13], c[14], c[15]]);
        let d = u64::from_ne_bytes([c[16], c[17], c[18], c[19], c[20], c[21], c[22], c[23]]);
        let e = u64::from_ne_bytes([c[24], c[25], c[26], c[27], c[28], c[29], c[30], c[31]]);
        s0 = (s0 ^ a.wrapping_mul(P2)).rotate_left(31).wrapping_mul(P1);
        s1 = (s1 ^ b.wrapping_mul(P2)).rotate_left(31).wrapping_mul(P1);
        s2 = (s2 ^ d.wrapping_mul(P2)).rotate_left(31).wrapping_mul(P1);
        s3 = (s3 ^ e.wrapping_mul(P2)).rotate_left(31).wrapping_mul(P1);
    }

    let mut h = s0
        .rotate_left(1)
        .wrapping_add(s1.rotate_left(7))
        .wrapping_add(s2.rotate_left(12))
        .wrapping_add(s3.rotate_left(18))
        ^ (bytes.len() as u64).wrapping_mul(P5);

    let mut rem = chunks.remainder().chunks_exact(8);
    for c in &mut rem {
        let v = u64::from_ne_bytes([c[0], c[1], c[2], c[3], c[4], c[5], c[6], c[7]]);
        h = (h ^ v.wrapping_mul(P2))
            .rotate_left(27)
            .wrapping_mul(P1)
            .wrapping_add(P4);
    }
    for &b in rem.remainder() {
        h = (h ^ (b as u64).wrapping_mul(P5))
            .rotate_left(11)
            .wrapping_mul(P1);
    }
    h ^= h >> 33;
    h = h.wrapping_mul(P2);
    h ^= h >> 29;
    h = h.wrapping_mul(P3);
    h ^= h >> 32;
    h
}

#[derive(Clone, Copy, Debug, PartialEq, Eq, Hash)]
struct TexKey {
    data_ptr: usize,
    width: u16,
    height: u16,
    format: u32,
    mips: u8,
    tlut_ptr: usize,
    tlut_fmt: u32,
    tlut_entries: u16,
}

struct CachedTex {
    gpu_id: u32,
    content_hash: u64,
    last_epoch: u64,
    last_frame: u64,
}

pub struct EfbCopyTex {
    pub gpu_id: u32,
    pub width: u32,
    pub height: u32,
    pub logical_w: u16,
    pub logical_h: u16,
    pub dst_fmt: u32,
    pub buf_bytes: usize,
    pub probe_bytes: usize,
    pub probe_hash: u64,
    pub last_epoch: u64,
    pub last_frame: u64,
}

pub struct TexCache {
    entries: HashMap<TexKey, CachedTex>,
    efb_copies: HashMap<usize, EfbCopyTex>,
    pending_destroys: Vec<u32>,
}

impl TexCache {
    pub fn new() -> Self {
        Self {
            entries: HashMap::with_capacity(512),
            efb_copies: HashMap::with_capacity(32),
            pending_destroys: Vec::with_capacity(16),
        }
    }

    /// Release textures whose destruction was deferred until after frame submission.
    pub fn flush_pending_destroys(&mut self, gpu: *mut TggGpu) {
        if self.pending_destroys.is_empty() {
            return;
        }
        if !gpu.is_null() {
            for id in self.pending_destroys.drain(..) {
                unsafe { tgg_gpu_tex_destroy(gpu, id) };
            }
        } else {
            self.pending_destroys.clear();
        }
    }

    pub fn clear(&mut self, gpu: *mut TggGpu) {
        self.flush_pending_destroys(gpu);
        if !gpu.is_null() {
            for e in self.entries.values() {
                unsafe { tgg_gpu_tex_destroy(gpu, e.gpu_id) };
            }
            for e in self.efb_copies.values() {
                unsafe { tgg_gpu_tex_destroy(gpu, e.gpu_id) };
            }
        }
        self.entries.clear();
        self.efb_copies.clear();
    }

    /// Ensure an EFB copy render-target texture exists for `dest_ptr` with `(w, h)`.
    ///
    /// Old textures replaced mid-frame are queued in `pending_destroys` so earlier
    /// ops in the same frame cannot reference a freed or recycled texture ID.
    pub unsafe fn get_or_create_efb_copy(
        &mut self,
        gpu: *mut TggGpu,
        dest_ptr: usize,
        w: u32,
        h: u32,
        logical_w: u16,
        logical_h: u16,
        dst_fmt: u32,
        epoch: u64,
        frame: u64,
    ) -> u32 {
        if dest_ptr == 0 || w == 0 || h == 0 || gpu.is_null() {
            return 0;
        }
        let buf_bytes =
            gx_get_tex_buffer_size(logical_w, logical_h, dst_fmt, false, 0) as usize;
        let probe_bytes = buf_bytes.min(256);
        let probe_hash = if probe_bytes > 0 {
            let raw = unsafe { std::slice::from_raw_parts(dest_ptr as *const u8, probe_bytes) };
            fast_hash_64(0xcbf29ce484222325, raw)
        } else {
            0
        };
        if let Some(existing) = self.efb_copies.get_mut(&dest_ptr) {
            if existing.width == w && existing.height == h {
                existing.logical_w = logical_w;
                existing.logical_h = logical_h;
                existing.dst_fmt = dst_fmt;
                existing.buf_bytes = buf_bytes;
                existing.probe_bytes = probe_bytes;
                existing.probe_hash = probe_hash;
                existing.last_epoch = epoch;
                existing.last_frame = frame;
                return existing.gpu_id;
            }
            let old_id = existing.gpu_id;
            self.pending_destroys.push(old_id);
        }
        let id = unsafe { tgg_gpu_tex_create(gpu, w, h, 1, true) };
        if id != 0 {
            self.efb_copies.insert(
                dest_ptr,
                EfbCopyTex {
                    gpu_id: id,
                    width: w,
                    height: h,
                    logical_w,
                    logical_h,
                    dst_fmt,
                    buf_bytes,
                    probe_bytes,
                    probe_hash,
                    last_epoch: epoch,
                    last_frame: frame,
                },
            );
        } else {
            self.efb_copies.remove(&dest_ptr);
        }
        id
    }

    /// Resolve a bound `TexObjRepr` + optional `TlutObjRepr` to a GPU texture handle.
    pub unsafe fn resolve(
        &mut self,
        gpu: *mut TggGpu,
        tex: &TexObjRepr,
        tluts: &[Option<TlutObjRepr>; 20],
        epoch: u64,
        frame: u64,
    ) -> u32 {
        if gpu.is_null() || tex.data.is_null() || tex.width == 0 || tex.height == 0 {
            return 0;
        }
        let data_ptr = tex.data as usize;

        // If an EFB copy wrote directly to this pointer, bind the GPU render target,
        // unless heap reuse changed the dimensions, format buffer size, or CPU bytes since the copy.
        let mut stale_efb_copy = false;
        if let Some(copy) = self.efb_copies.get_mut(&data_ptr) {
            let tex_buf_bytes =
                gx_get_tex_buffer_size(tex.width, tex.height, tex.format, false, 0) as usize;
            let dims_match = (tex.width == copy.logical_w && tex.height == copy.logical_h)
                || (tex.width as u32 == copy.width && tex.height as u32 == copy.height);
            let expected_bytes = if tex.width == copy.logical_w && tex.height == copy.logical_h {
                copy.buf_bytes
            } else {
                gx_get_tex_buffer_size(tex.width, tex.height, copy.dst_fmt, false, 0) as usize
            };
            if !dims_match || tex_buf_bytes != expected_bytes {
                stale_efb_copy = true;
            } else if copy.last_epoch != epoch {
                let probe_len = copy.probe_bytes.min(tex_buf_bytes);
                if probe_len > 0 {
                    let raw = unsafe {
                        std::slice::from_raw_parts(tex.data.cast::<u8>(), probe_len)
                    };
                    let h = fast_hash_64(0xcbf29ce484222325, raw);
                    if h != copy.probe_hash {
                        stale_efb_copy = true;
                    }
                }
                if !stale_efb_copy {
                    copy.last_epoch = epoch;
                }
            }
            if !stale_efb_copy {
                copy.last_frame = frame;
                return copy.gpu_id;
            }
        }
        if stale_efb_copy {
            if let Some(evicted) = self.efb_copies.remove(&data_ptr) {
                self.pending_destroys.push(evicted.gpu_id);
            }
        }

        let mut mips: u8 = 1;
        if tex.mipmap != 0 {
            let max_l = tex.max_lod.clamp(0.0, 10.0).floor() as u8;
            let mut dim_m = 1u8;
            let mut mw = tex.width;
            let mut mh = tex.height;
            while dim_m <= max_l && (mw > 1 || mh > 1) {
                mw = (mw >> 1).max(1);
                mh = (mh >> 1).max(1);
                dim_m += 1;
            }
            mips = dim_m;
        }

        let (tlut_ptr, tlut_fmt, tlut_entries) = if is_paletted(tex.format) {
            let slot = (tex.tlut as usize).min(tluts.len() - 1);
            if let Some(t) = tluts[slot] {
                (t.data as usize, t.format, t.num_entries)
            } else {
                (0, 0, 0)
            }
        } else {
            (0, 0, 0)
        };

        let key = TexKey {
            data_ptr,
            width: tex.width,
            height: tex.height,
            format: tex.format,
            mips,
            tlut_ptr,
            tlut_fmt,
            tlut_entries,
        };

        if let Some(cached) = self.entries.get_mut(&key) {
            cached.last_frame = frame;
            if cached.last_epoch == epoch {
                return cached.gpu_id;
            }
            // Epoch bumped: verify whether raw bytes actually changed
            let total_bytes = gx_get_tex_buffer_size(
                tex.width,
                tex.height,
                tex.format,
                mips > 1,
                mips,
            ) as usize;
            let raw = unsafe { std::slice::from_raw_parts(tex.data.cast::<u8>(), total_bytes) };
            let mut h = fast_hash_64(0xcbf29ce484222325, raw);
            if tlut_ptr != 0 && tlut_entries > 0 {
                let traw = unsafe {
                    std::slice::from_raw_parts(tlut_ptr as *const u8, tlut_entries as usize * 2)
                };
                h = fast_hash_64(h, traw);
            }
            cached.last_epoch = epoch;
            if h == cached.content_hash {
                return cached.gpu_id;
            }
            cached.content_hash = h;
            let gpu_id = cached.gpu_id;
            unsafe { upload_all_mips(gpu, gpu_id, tex, mips, tlut_ptr, tlut_fmt, tlut_entries) };
            return gpu_id;
        }

        // Cache miss: decode & upload
        let total_bytes = gx_get_tex_buffer_size(
            tex.width,
            tex.height,
            tex.format,
            mips > 1,
            mips,
        ) as usize;
        let raw = unsafe { std::slice::from_raw_parts(tex.data.cast::<u8>(), total_bytes) };
        let mut h = fast_hash_64(0xcbf29ce484222325, raw);
        if tlut_ptr != 0 && tlut_entries > 0 {
            let traw = unsafe {
                std::slice::from_raw_parts(tlut_ptr as *const u8, tlut_entries as usize * 2)
            };
            h = fast_hash_64(h, traw);
        }

        let gpu_id = unsafe {
            tgg_gpu_tex_create(gpu, tex.width as u32, tex.height as u32, mips as u32, false)
        };
        if gpu_id == 0 {
            return 0;
        }
        unsafe { upload_all_mips(gpu, gpu_id, tex, mips, tlut_ptr, tlut_fmt, tlut_entries) };
        self.entries.insert(
            key,
            CachedTex {
                gpu_id,
                content_hash: h,
                last_epoch: epoch,
                last_frame: frame,
            },
        );
        gpu_id
    }

    pub fn sweep_stale(&mut self, gpu: *mut TggGpu, frame: u64) {
        if frame < 600 || (frame % 60) != 0 {
            return;
        }
        let cutoff = frame - 600;
        self.entries.retain(|_, v| {
            if v.last_frame < cutoff {
                if !gpu.is_null() {
                    unsafe { tgg_gpu_tex_destroy(gpu, v.gpu_id) };
                }
                false
            } else {
                true
            }
        });
        self.efb_copies.retain(|_, v| {
            if v.last_frame < cutoff {
                if !gpu.is_null() {
                    unsafe { tgg_gpu_tex_destroy(gpu, v.gpu_id) };
                }
                false
            } else {
                true
            }
        });
    }
}

unsafe fn upload_all_mips(
    gpu: *mut TggGpu,
    gpu_id: u32,
    tex: &TexObjRepr,
    mips: u8,
    tlut_ptr: usize,
    tlut_fmt: u32,
    tlut_entries: u16,
) {
    let pal = if tlut_ptr != 0 && tlut_entries > 0 {
        let traw =
            unsafe { std::slice::from_raw_parts(tlut_ptr as *const u8, tlut_entries as usize * 2) };
        Some(decode_tlut(traw, tlut_fmt, tlut_entries as usize))
    } else {
        None
    };

    let mut offset = 0usize;
    let mut mw = tex.width as usize;
    let mut mh = tex.height as usize;
    let mut rgba = Vec::with_capacity(mw.saturating_mul(mh).saturating_mul(4));
    for mip in 0..mips {
        let lvl_bytes = gx_get_tex_buffer_size(mw as u16, mh as u16, tex.format, false, 0) as usize;
        let slice = unsafe {
            std::slice::from_raw_parts(tex.data.cast::<u8>().add(offset), lvl_bytes)
        };
        decode_level_into(slice, mw, mh, tex.format, pal.as_deref(), &mut rgba);
        unsafe {
            tgg_gpu_tex_upload(gpu, gpu_id, mip as u32, mw as u32, mh as u32, rgba.as_ptr());
        }
        offset += lvl_bytes;
        mw = (mw >> 1).max(1);
        mh = (mh >> 1).max(1);
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn efb_copy_lru_eviction_and_deferred_destroy() {
        let mut cache = TexCache::new();
        cache.efb_copies.insert(
            0x1000,
            EfbCopyTex {
                gpu_id: 42,
                width: 64,
                height: 64,
                logical_w: 64,
                logical_h: 64,
                dst_fmt: GX_TF_RGBA8,
                buf_bytes: 16384,
                probe_bytes: 0,
                probe_hash: 0,
                last_epoch: 1,
                last_frame: 10,
            },
        );
        // Too early to evict at frame 600 (last_frame = 10 >= 0).
        cache.sweep_stale(std::ptr::null_mut(), 600);
        assert!(cache.efb_copies.contains_key(&0x1000));
        // At frame 660 (cutoff = 60 > 10), stale EFB copy is evicted.
        cache.sweep_stale(std::ptr::null_mut(), 660);
        assert!(!cache.efb_copies.contains_key(&0x1000));

        // Deferred destroys flush cleanly even with null gpu handle.
        cache.pending_destroys.push(99);
        cache.flush_pending_destroys(std::ptr::null_mut());
        assert!(cache.pending_destroys.is_empty());
    }

    #[test]
    fn efb_copy_pointer_reuse_rgba8_to_i4_does_not_overread_and_evicts() {
        let mut cache = TexCache::new();
        let tluts: [Option<TlutObjRepr>; 20] = [None; 20];
        // Non-null sentinel GPU pointer (under #[cfg(test)], gpu_ffi stubs do not dereference it).
        let fake_gpu = std::ptr::dangling_mut::<TggGpu>();

        // Allocate an exact 8x8 I4 buffer (32 bytes). A previous 8x8 RGBA8 EFB copy at
        // the same address had buf_bytes = 256 and probe_bytes = 256.
        let i4_buf = vec![0xA5u8; 32];
        assert_eq!(gx_get_tex_buffer_size(8, 8, GX_TF_RGBA8, false, 0), 256);
        assert_eq!(gx_get_tex_buffer_size(8, 8, GX_TF_I4, false, 0), 32);

        let ptr = i4_buf.as_ptr() as usize;
        cache.efb_copies.insert(
            ptr,
            EfbCopyTex {
                gpu_id: 77,
                width: 8,
                height: 8,
                logical_w: 8,
                logical_h: 8,
                dst_fmt: GX_TF_RGBA8,
                buf_bytes: 256,
                probe_bytes: 256,
                probe_hash: fast_hash_64(0xcbf29ce484222325, &i4_buf),
                last_epoch: 1,
                last_frame: 1,
            },
        );

        let tex = TexObjRepr {
            data: i4_buf.as_ptr().cast(),
            width: 8,
            height: 8,
            format: GX_TF_I4,
            wrap_s: 0,
            wrap_t: 0,
            mipmap: 0,
            min_filt: 0,
            mag_filt: 0,
            bias_clamp: 0,
            do_edge_lod: 0,
            max_aniso: 0,
            min_lod: 0.0,
            max_lod: 0.0,
            lod_bias: 0.0,
            tlut: 0,
            version: 0,
            user_data: std::ptr::null_mut(),
        };

        // Resolving across an epoch bump must not read 256 bytes from the 32-byte I4 buffer,
        // and must evict the stale RGBA8 EFB copy (queuing gpu_id 77 for destruction).
        let resolved = unsafe { cache.resolve(fake_gpu, &tex, &tluts, 2, 2) };
        assert_ne!(resolved, 77);
        assert!(!cache.efb_copies.contains_key(&ptr));
        assert_eq!(cache.pending_destroys, vec![77]);

        // Compatible EFB copy reinterpretation (GX_CTF_R4 -> GX_TF_I4, same 32-byte buffer size)
        // with unchanged CPU bytes must still hit the cached EFB copy render target.
        cache.pending_destroys.clear();
        cache.efb_copies.insert(
            ptr,
            EfbCopyTex {
                gpu_id: 88,
                width: 8,
                height: 8,
                logical_w: 8,
                logical_h: 8,
                dst_fmt: GX_CTF_R4,
                buf_bytes: 32,
                probe_bytes: 32,
                probe_hash: fast_hash_64(0xcbf29ce484222325, &i4_buf),
                last_epoch: 2,
                last_frame: 2,
            },
        );
        let hit = unsafe { cache.resolve(fake_gpu, &tex, &tluts, 3, 3) };
        assert_eq!(hit, 88);
        assert!(cache.efb_copies.contains_key(&ptr));
        assert!(cache.pending_destroys.is_empty());
    }
}
