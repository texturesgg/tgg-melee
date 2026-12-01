// SPDX-License-Identifier: GPL-3.0-or-later
//! In-tree Rust GX frontend + renderer for `tgg-melee` (`-DTGG_GFX=own`).

pub mod gx_api;
pub mod render;
pub mod state;
pub mod tex;
pub mod types;
pub mod vtx;

// When bundled with tgg-convert into a single staticlib, keep every exported
// tgg_convert_* symbol reachable so rustc/LLVM retains the converter's CGU.
#[cfg(feature = "bundle-convert")]
#[repr(transparent)]
struct SyncPtr(*const ());

#[cfg(feature = "bundle-convert")]
unsafe impl Sync for SyncPtr {}

#[cfg(feature = "bundle-convert")]
#[used]
static KEEP_CONVERT_SYMBOLS: [SyncPtr; 15] = [
    SyncPtr(tgg_convert::tgg_convert_open as *const ()),
    SyncPtr(tgg_convert::tgg_convert_close as *const ()),
    SyncPtr(tgg_convert::tgg_convert_version as *const ()),
    SyncPtr(tgg_convert::tgg_convert_fingerprint as *const ()),
    SyncPtr(tgg_convert::tgg_convert_file as *const ()),
    SyncPtr(tgg_convert::tgg_convert_is_archive_name as *const ()),
    SyncPtr(tgg_convert::tgg_hash as *const ()),
    SyncPtr(tgg_convert::tgg_sha256_hex as *const ()),
    SyncPtr(tgg_convert::tgg_pack_new as *const ()),
    SyncPtr(tgg_convert::tgg_pack_free as *const ()),
    SyncPtr(tgg_convert::tgg_pack_add as *const ()),
    SyncPtr(tgg_convert::tgg_pack_count as *const ()),
    SyncPtr(tgg_convert::tgg_pack_write as *const ()),
    SyncPtr(tgg_convert::tgg_costume_check as *const ()),
    SyncPtr(tgg_convert::tgg_looks_check as *const ()),
];

#[cfg(test)]
mod tests {
    use crate::state::*;
    use crate::types::*;
    use crate::vtx;

    #[test]
    fn project_perspective_center() {
        let mut st = GxState::default();
        let proj = [
            [1.0, 0.0, 0.0, 0.0],
            [0.0, 1.0, 0.0, 0.0],
            [0.0, 0.0, -1.0, -1.0],
            [0.0, 0.0, -1.0, 0.0],
        ];
        st.set_projection(&proj, GX_PERSPECTIVE);
        st.set_viewport_jitter(0.0, 0.0, 640.0, 480.0, 0.0, 1.0, 1);
        let mut pm = [0.0f32; 7];
        let mut vp = [0.0f32; 6];
        st.get_projectionv(&mut pm);
        st.get_viewportv(&mut vp);

        let mv = [[1.0, 0.0, 0.0, 0.0], [0.0, 1.0, 0.0, 0.0], [0.0, 0.0, 1.0, 0.0]];
        let (sx, sy, _sz) = gx_project(0.0, 0.0, -5.0, &mv, &pm, &vp);
        assert!((sx - 320.0).abs() < 1e-4);
        assert!((sy - 240.0).abs() < 1e-4);
    }

    #[test]
    fn tex_buffer_size_matches_dolphin() {
        assert_eq!(gx_get_tex_buffer_size(64, 64, GX_TF_CMPR, false, 0), 2048);
        assert_eq!(gx_get_tex_buffer_size(64, 64, GX_TF_RGBA8, false, 0), 16384);
        assert_eq!(gx_get_tex_buffer_size(64, 64, GX_TF_RGB565, false, 0), 8192);
        assert_eq!(gx_get_tex_buffer_size(64, 64, GX_TF_I4, false, 0), 2048);
        assert_eq!(gx_get_tex_buffer_size(64, 64, GX_TF_I8, false, 0), 4096);
        // 8x8 RGBA8 with 4 mip levels: 8x8(256) + 4x4(64) + 2x2(64) + 1x1(64) = 448
        assert_eq!(gx_get_tex_buffer_size(8, 8, GX_TF_RGBA8, true, 4), 448);
    }

    #[test]
    fn display_list_decodes_indexed_and_direct_vertices() {
        let mut st = GxState::default();
        st.clear_vtx_desc();
        st.set_vtx_desc(GX_VA_POS, GX_INDEX16);
        st.set_vtx_desc(GX_VA_CLR0, GX_DIRECT);
        st.vat[0][GX_VA_POS as usize] = VtxAttrFmt {
            cnt: GX_POS_XYZ,
            ty: GX_F32,
            frac: 0,
        };
        st.vat[0][GX_VA_CLR0 as usize] = VtxAttrFmt {
            cnt: GX_CLR_RGBA,
            ty: GX_RGBA8,
            frac: 0,
        };

        // Two big-endian f32x3 positions
        let mut pos_arr = Vec::new();
        for f in [1.0f32, 2.0, 3.0, -4.0, 5.5, 6.0] {
            pos_arr.extend_from_slice(&f.to_be_bytes());
        }
        st.set_array(
            GX_VA_POS,
            pos_arr.as_ptr().cast(),
            pos_arr.len() as u32,
            12,
            false,
        );

        // Display list: GX_TRIANGLES (0x90) | fmt 0, 2 verts, followed by NOP padding
        let mut dl = vec![0x90, 0x00, 0x02];
        // vert 0: idx 0, RGBA(255, 0, 128, 255)
        dl.extend_from_slice(&0u16.to_be_bytes());
        dl.extend_from_slice(&[255, 0, 128, 255]);
        // vert 1: idx 1, RGBA(0, 255, 0, 255)
        dl.extend_from_slice(&1u16.to_be_bytes());
        dl.extend_from_slice(&[0, 255, 0, 255]);
        // padding
        dl.extend_from_slice(&[0x00, 0x00, 0x00]);

        unsafe { vtx::call_display_list(&mut st, &dl, true) };
        assert_eq!(st.draws_this_frame, 1);
        assert_eq!(st.decoded_scratch.len(), 2);
        assert_eq!(st.decoded_scratch[0].pos, [1.0, 2.0, 3.0]);
        assert_eq!(st.decoded_scratch[1].pos, [-4.0, 5.5, 6.0]);
        assert!((st.decoded_scratch[0].clr[0][0] - 1.0).abs() < 1e-6);
        assert!((st.decoded_scratch[1].clr[0][1] - 1.0).abs() < 1e-6);
    }

    #[test]
    fn tex_decode_i4_i8_replicates_alpha() {
        let mut raw_i4 = vec![0u8; 32];
        raw_i4[0] = 0xF0;
        let rgba = crate::tex::decode_level(&raw_i4, 8, 8, GX_TF_I4, None);
        assert_eq!(&rgba[0..4], &[255, 255, 255, 255]);
        assert_eq!(&rgba[4..8], &[0, 0, 0, 0]);

        let mut raw_i8 = vec![0u8; 32];
        raw_i8[0] = 0x80;
        let rgba8 = crate::tex::decode_level(&raw_i8, 8, 4, GX_TF_I8, None);
        assert_eq!(&rgba8[0..4], &[128, 128, 128, 128]);
    }

    #[test]
    fn fog_adj_table_perspective() {
        let proj = [
            [1.5, 0.0, 0.0, 0.0],
            [0.0, 2.0, 0.0, 0.0],
            [0.0, 0.0, -1.01, -0.2],
            [0.0, 0.0, -1.0, 0.0],
        ];
        let mut tbl = GXFogAdjTable::default();
        gx_init_fog_adj_table(&mut tbl, 640, &proj);
        assert!(tbl.r[0] >= 256);
        assert!(tbl.r[9] > tbl.r[0]);
    }
}
