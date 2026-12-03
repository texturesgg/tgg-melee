// SPDX-License-Identifier: GPL-3.0-or-later
//! GX RGBA8 4x4 texture tiling FFI backed by `gx-texture`.

use std::slice;

use gx_texture::TextureFormat;

/// Returns the encoded GX `RGBA8` byte length for a `width x height` texture
/// (4x4 tiles, 64 bytes per tile), or 0 if dimensions are invalid or overflow.
#[unsafe(no_mangle)]
pub extern "C" fn tgg_gx_rgba8_size(width: u16, height: u16) -> usize {
    if width == 0 || height == 0 {
        return 0;
    }
    TextureFormat::Rgba8.data_size(width, height).unwrap_or(0)
}

/// Encodes row-major RGBA8 pixels (`width * height * 4` bytes, R/G/B/A order)
/// into GameCube GX `GX_TF_RGBA8` 4x4 tiles (32 bytes AR + 32 bytes GB per tile,
/// edge texels zero-padded to whole tiles).
///
/// Returns `true` on success, or `false` if pointers are null, dimensions are
/// zero, or `out_len` does not match [`tgg_gx_rgba8_size`].
#[unsafe(no_mangle)]
pub unsafe extern "C" fn tgg_gx_encode_rgba8(
    rgba: *const u8,
    width: u16,
    height: u16,
    out: *mut u8,
    out_len: usize,
) -> bool {
    if rgba.is_null() || out.is_null() || width == 0 || height == 0 {
        return false;
    }
    let Some(pixel_len) = usize::from(width)
        .checked_mul(usize::from(height))
        .and_then(|n| n.checked_mul(4))
    else {
        return false;
    };
    let expected_out = tgg_gx_rgba8_size(width, height);
    if expected_out == 0 || out_len != expected_out {
        return false;
    }
    let rgba_slice = unsafe { slice::from_raw_parts(rgba, pixel_len) };
    let out_slice = unsafe { slice::from_raw_parts_mut(out, out_len) };
    gx_texture::encode_into(
        rgba_slice,
        width,
        height,
        TextureFormat::Rgba8,
        None,
        out_slice,
    )
    .is_ok()
}

#[cfg(test)]
mod tests {
    use super::*;

    /// Exact reference port of the original hand-rolled C tiler from `host/registry.c`.
    fn reference_c_rgba8_tiler(rgba: &[u8], w: u32, h: u32) -> Vec<u8> {
        let tw = w.div_ceil(4);
        let th = h.div_ceil(4);
        let mut tiles = vec![0u8; (tw as usize) * (th as usize) * 64];
        for ty in 0..th {
            for tx in 0..tw {
                let t = ((ty * tw + tx) as usize) * 64;
                for k in 0..16u32 {
                    let x = tx * 4 + (k % 4);
                    let y = ty * 4 + (k / 4);
                    if x < w && y < h {
                        let p = ((y * w + x) as usize) * 4;
                        let k = k as usize;
                        tiles[t + k * 2] = rgba[p + 3];
                        tiles[t + k * 2 + 1] = rgba[p];
                        tiles[t + 32 + k * 2] = rgba[p + 1];
                        tiles[t + 32 + k * 2 + 1] = rgba[p + 2];
                    }
                }
            }
        }
        tiles
    }

    #[test]
    fn gx_rgba8_encode_matches_original_c_tiler_bit_for_bit() {
        let cases: &[(u16, u16)] = &[
            (1, 1),
            (3, 5),
            (4, 4),
            (5, 3),
            (7, 9),
            (16, 16),
            (24, 24),
            (64, 48),
            (127, 65),
        ];

        for &(w, h) in cases {
            let mut rgba = vec![0u8; usize::from(w) * usize::from(h) * 4];
            for (i, byte) in rgba.iter_mut().enumerate() {
                *byte = ((i.wrapping_mul(37)).wrapping_add(i >> 3) ^ 0xA5) as u8;
            }
            let expected = reference_c_rgba8_tiler(&rgba, u32::from(w), u32::from(h));
            let size = tgg_gx_rgba8_size(w, h);
            assert_eq!(size, expected.len(), "size mismatch for {w}x{h}");

            // Pre-fill output with non-zero sentinel bytes to prove padding texels are zeroed.
            let mut actual = vec![0xCCu8; size];
            let ok = unsafe {
                tgg_gx_encode_rgba8(rgba.as_ptr(), w, h, actual.as_mut_ptr(), actual.len())
            };
            assert!(ok, "encode failed for {w}x{h}");
            assert_eq!(actual, expected, "bit-for-bit mismatch for {w}x{h}");

            // Round-trip through gx-texture decoder.
            let decoded = gx_texture::decode(&actual, w, h, TextureFormat::Rgba8, None).unwrap();
            assert_eq!(decoded, rgba, "round-trip mismatch for {w}x{h}");
        }
    }

    #[test]
    fn gx_rgba8_ffi_guards_reject_invalid_inputs() {
        let rgba = [0u8; 64];
        let mut out = [0u8; 64];
        assert_eq!(tgg_gx_rgba8_size(0, 4), 0);
        assert_eq!(tgg_gx_rgba8_size(4, 0), 0);
        unsafe {
            assert!(!tgg_gx_encode_rgba8(
                std::ptr::null(),
                4,
                4,
                out.as_mut_ptr(),
                out.len()
            ));
            assert!(!tgg_gx_encode_rgba8(
                rgba.as_ptr(),
                4,
                4,
                std::ptr::null_mut(),
                64
            ));
            assert!(!tgg_gx_encode_rgba8(
                rgba.as_ptr(),
                0,
                4,
                out.as_mut_ptr(),
                out.len()
            ));
            assert!(!tgg_gx_encode_rgba8(
                rgba.as_ptr(),
                4,
                4,
                out.as_mut_ptr(),
                32
            ));
        }
    }
}
