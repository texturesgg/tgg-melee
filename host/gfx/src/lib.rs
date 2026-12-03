// SPDX-License-Identifier: GPL-3.0-or-later
//! In-tree Rust GX frontend + SDL3 GPU renderer for `tgg-melee`.

pub mod gpu_ffi;
pub mod gx_api;
pub mod pack;
pub mod render;
pub mod state;
pub mod tex;
pub mod types;
pub mod ui2d;
pub mod vtx;

// Export the C99/Dolphin SDK ABIs of our standalone MIT GameCube/Melee crates
// directly in this staticlib crate so rustc/LLVM retains every symbol.
mod gc_mtx_abi {
    gc_mtx::export_c_api!();
}
mod gc_card_abi {
    gc_card::export_c_api!();
}
mod gc_iso_abi {
    gc_iso::export_c_api!();
}
mod melee_pack_abi {
    melee_pack::export_c_api!();
}
mod melee_replay_abi {
    melee_replay::export_c_api!();
}
mod melee_handoff_abi {
    melee_handoff::export_c_api!();
}

// When bundled with tgg-convert into a single staticlib, keep every exported
// tgg_convert_* symbol reachable so rustc/LLVM retains the converter's CGU.
#[cfg(any(
    feature = "bundle-convert",
    feature = "bundle-support",
    feature = "bundle-net"
))]
#[repr(transparent)]
struct SyncPtr(*const ());

#[cfg(any(
    feature = "bundle-convert",
    feature = "bundle-support",
    feature = "bundle-net"
))]
unsafe impl Sync for SyncPtr {}

#[cfg(feature = "bundle-convert")]
#[used]
static KEEP_CONVERT_SYMBOLS: [SyncPtr; 28] = [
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
    SyncPtr(tgg_convert::mep2::melee_status_server_bind as *const ()),
    SyncPtr(tgg_convert::mep2::melee_status_server_poll as *const ()),
    SyncPtr(tgg_convert::mep2::melee_status_server_observer_count as *const ()),
    SyncPtr(tgg_convert::mep2::melee_status_server_set_session as *const ()),
    SyncPtr(tgg_convert::mep2::melee_status_server_set_online as *const ()),
    SyncPtr(tgg_convert::mep2::melee_status_server_set_match as *const ()),
    SyncPtr(tgg_convert::mep2::melee_status_server_set_replay as *const ()),
    SyncPtr(tgg_convert::mep2::melee_status_server_emit_match_ended as *const ()),
    SyncPtr(tgg_convert::mep2::melee_status_server_emit_replay_saved as *const ()),
    SyncPtr(tgg_convert::mep2::melee_status_server_emit_restarting as *const ()),
    SyncPtr(tgg_convert::mep2::melee_status_server_set_custom as *const ()),
    SyncPtr(tgg_convert::mep2::melee_status_server_emit_custom as *const ()),
    SyncPtr(tgg_convert::mep2::melee_status_server_free as *const ()),
];

#[cfg(feature = "bundle-support")]
#[used]
static KEEP_SUPPORT_SYMBOLS: [SyncPtr; 33] = [
    SyncPtr(tgg_support::paths::tgg_support_types_path as *const ()),
    SyncPtr(tgg_support::paths::tgg_support_symbols_path as *const ()),
    SyncPtr(tgg_support::paths::tgg_support_pack_path as *const ()),
    SyncPtr(tgg_support::paths::tgg_support_pack_default as *const ()),
    SyncPtr(tgg_support::paths::tgg_support_packs_prune as *const ()),
    SyncPtr(tgg_support::paths::tgg_support_mods_dir as *const ()),
    SyncPtr(tgg_support::paths::tgg_support_cache_dir as *const ()),
    SyncPtr(tgg_support::paths::tgg_support_data_dir as *const ()),
    SyncPtr(tgg_support::paths::tgg_support_data_dir_no_slash as *const ()),
    SyncPtr(tgg_support::paths::tgg_support_settings_path as *const ()),
    SyncPtr(tgg_support::paths::tgg_support_prefs_path as *const ()),
    SyncPtr(tgg_support::paths::tgg_support_mkdirs as *const ()),
    SyncPtr(tgg_support::paths::tgg_support_mkdirs_for as *const ()),
    SyncPtr(tgg_support::prefs::tgg_support_prefs_load as *const ()),
    SyncPtr(tgg_support::prefs::tgg_support_prefs_save as *const ()),
    SyncPtr(tgg_support::saves::tgg_support_saves_load as *const ()),
    SyncPtr(tgg_support::saves::tgg_support_saves_write as *const ()),
    SyncPtr(tgg_support::clean::tgg_support_disc_clean as *const ()),
    SyncPtr(tgg_support::clean::tgg_support_disc_overlay as *const ()),
    SyncPtr(tgg_support::clean::tgg_support_disc_add_counted as *const ()),
    SyncPtr(tgg_support::cli::tgg_support_account_start as *const ()),
    SyncPtr(tgg_support::cli::tgg_support_account_poll as *const ()),
    SyncPtr(tgg_support::cli::tgg_support_account_close as *const ()),
    SyncPtr(tgg_support::cli::tgg_support_restart_with as *const ()),
    SyncPtr(tgg_support::cli::tgg_support_restart_poll as *const ()),
    SyncPtr(tgg_support::cli::tgg_support_restart_trust as *const ()),
    SyncPtr(tgg_support::cli::tgg_support_restart_cancel as *const ()),
    SyncPtr(tgg_support::cli::tgg_support_restart_back as *const ()),
    SyncPtr(tgg_support::json::tgg_support_extract_json_string as *const ()),
    SyncPtr(tgg_support::json::tgg_support_encode_online_private_json as *const ()),
    SyncPtr(tgg_support::json::tgg_support_validate_json as *const ()),
    SyncPtr(tgg_support::gx_tex::tgg_gx_rgba8_size as *const ()),
    SyncPtr(tgg_support::gx_tex::tgg_gx_encode_rgba8 as *const ()),
];

#[cfg(feature = "bundle-net")]
#[used]
static KEEP_NET_SYMBOLS: [SyncPtr; 21] = [
    SyncPtr(tgg_net::tgg_net_set_hooks as *const ()),
    SyncPtr(tgg_net::host_net_close_all as *const ()),
    SyncPtr(tgg_net::tgg_net_open_ as *const ()),
    SyncPtr(tgg_net::tgg_net_close as *const ()),
    SyncPtr(tgg_net::tgg_net_local_port as *const ()),
    SyncPtr(tgg_net::tgg_net_send as *const ()),
    SyncPtr(tgg_net::tgg_net_recv as *const ()),
    SyncPtr(tgg_net::tgg_net_wait as *const ()),
    SyncPtr(tgg_net::tgg_net_resolve as *const ()),
    SyncPtr(tgg_net::tgg_net_addr_format as *const ()),
    SyncPtr(tgg_net::tgg_net_addr_equal as *const ()),
    SyncPtr(tgg_net::tgg_net_interfaces as *const ()),
    SyncPtr(tgg_net::tgg_net_host_name as *const ()),
    SyncPtr(tgg_net::tgg_net_time_ms as *const ()),
    SyncPtr(tgg_net::tgg_net_error as *const ()),
    SyncPtr(tgg_net::tgg_net_connect_ as *const ()),
    SyncPtr(tgg_net::tgg_net_connected as *const ()),
    SyncPtr(tgg_net::tgg_net_write as *const ()),
    SyncPtr(tgg_net::tgg_net_read as *const ()),
    SyncPtr(tgg_net::tgg_net_random as *const ()),
    SyncPtr(tgg_net::tgg_net_trust_roots as *const ()),
];

#[cfg(test)]
mod tests {
    use crate::gpu_ffi::GpuVertex;
    use crate::state::*;
    use crate::types::*;
    use crate::vtx;

    fn decode_display_list_for_test(st: &mut GxState, dl: &[u8]) -> Vec<GpuVertex> {
        let mut out = Vec::new();
        st.dl_calls_this_frame += 1;
        vtx::parse_display_list(dl, |_prim, vtx_fmt, nverts, list, pos| {
            st.draws_this_frame += 1;
            unsafe { vtx::decode_into_gpu_verts(st, vtx_fmt, nverts, list, pos, &mut out) }
        });
        out
    }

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

        let verts = decode_display_list_for_test(&mut st, &dl);
        assert_eq!(st.draws_this_frame, 1);
        assert_eq!(verts.len(), 2);
        assert_eq!(verts[0].pos, [1.0, 2.0, 3.0]);
        assert_eq!(verts[1].pos, [-4.0, 5.5, 6.0]);
        assert!((verts[0].clr0[0] - 1.0).abs() < 1e-6);
        assert!((verts[1].clr0[1] - 1.0).abs() < 1e-6);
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

    #[test]
    fn display_list_decodes_nbt_and_nbt3() {
        // Test indexed GX_NRM_NBT (single index -> 9 f32s)
        let mut st = GxState::default();
        st.clear_vtx_desc();
        st.set_vtx_desc(GX_VA_POS, GX_DIRECT);
        st.set_vtx_desc(GX_VA_NBT, GX_INDEX8);
        st.vat[0][GX_VA_POS as usize] = VtxAttrFmt {
            cnt: GX_POS_XYZ,
            ty: GX_F32,
            frac: 0,
        };
        st.vat[0][GX_VA_NRM as usize] = VtxAttrFmt {
            cnt: GX_NRM_NBT,
            ty: GX_F32,
            frac: 0,
        };
        let mut nbt_arr = Vec::new();
        for f in [0.0f32, 0.0, 1.0, 0.0, 1.0, 0.0, 1.0, 0.0, 0.0] {
            nbt_arr.extend_from_slice(&f.to_be_bytes());
        }
        st.set_array(GX_VA_NRM, nbt_arr.as_ptr().cast(), nbt_arr.len() as u32, 36, false);

        let mut dl = vec![0x90, 0x00, 0x01];
        for f in [1.0f32, 2.0, 3.0] {
            dl.extend_from_slice(&f.to_be_bytes());
        }
        dl.push(0); // nbt index 0
        let verts = decode_display_list_for_test(&mut st, &dl);
        assert_eq!(verts.len(), 1);
        assert_eq!(verts[0].nrm, [0.0, 0.0, 1.0]);
        assert_eq!(verts[0].binrm, [0.0, 1.0, 0.0]);
        assert_eq!(verts[0].tangent, [1.0, 0.0, 0.0]);

        // Test indexed GX_NRM_NBT3 (three separate indices into 3-f32 array)
        st.vat[0][GX_VA_NRM as usize].cnt = GX_NRM_NBT3;
        st.set_array(GX_VA_NRM, nbt_arr.as_ptr().cast(), nbt_arr.len() as u32, 12, false);
        let mut dl3 = vec![0x90, 0x00, 0x01];
        for f in [4.0f32, 5.0, 6.0] {
            dl3.extend_from_slice(&f.to_be_bytes());
        }
        dl3.extend_from_slice(&[2, 0, 1]); // N=vec[2], B=vec[0], T=vec[1]
        let verts3 = decode_display_list_for_test(&mut st, &dl3);
        assert_eq!(verts3.len(), 1);
        assert_eq!(verts3[0].nrm, [1.0, 0.0, 0.0]);
        assert_eq!(verts3[0].binrm, [0.0, 0.0, 1.0]);
        assert_eq!(verts3[0].tangent, [0.0, 1.0, 0.0]);
    }

    #[test]
    fn tex_decode_z24x8_layout() {
        // 4x4 RGBA8/Z24X8 tile: 32 bytes AR, 32 bytes GB
        // Pixel (0,0): A=0x12 (Z23..16), R=0x34 (Z15..8), G=0x56 (Z7..0), B=0x78 (X)
        let mut tile = vec![0u8; 64];
        tile[0] = 0x12; // A
        tile[1] = 0x34; // R
        tile[32] = 0x56; // G
        tile[33] = 0x78; // B
        let rgba = crate::tex::decode_level(&tile, 4, 4, GX_TF_Z24X8, None);
        assert_eq!(&rgba[0..4], &[0x34, 0x56, 0x78, 0x12]);
        let z24 = ((rgba[3] as u32) << 16) | ((rgba[0] as u32) << 8) | (rgba[1] as u32);
        assert_eq!(z24, 0x123456);
    }

    #[test]
    fn ui2d_batch_merges_and_splits_on_clip() {
        let mut b = crate::ui2d::Ui2dBatch::new();
        b.push_tri(0.0, 0.0, 10.0, 0.0, 10.0, 10.0, 255, 0, 0, 255);
        b.push_circle(50.0, 50.0, 20.0, 0, 255, 0, 255);
        // Same tex_id (0) and clip (disabled) -> merged into 1 draw op (3 + 6 = 9 verts)
        assert_eq!(b.ops.len(), 1);
        assert_eq!(b.ops[0].vert_count, 9);
        assert_eq!(b.verts.len(), 9);
        // Enable clip -> splits into a second draw op
        b.set_clip(true, 10.0, 20.0, 100.0, 50.0);
        b.push_circle_outline(50.0, 50.0, 20.0, 4.0, 0, 0, 255, 255);
        assert_eq!(b.ops.len(), 2);
        assert_eq!(b.ops[1].clip_enabled, 1);
        assert_eq!(b.ops[1].first_vert, 9);
        assert_eq!(b.ops[1].vert_count, 6);
    }

    #[test]
    fn melee_handoff_c_abi_roundtrip() {
        use std::ffi::{CStr, CString};
        use std::time::Duration;

        let listener = melee_handoff::HandoffControllerListener::bind_loopback_tcp().unwrap();
        let env = CString::new(listener.handoff_env()).unwrap();
        let caps = [
            c"focus".as_ptr(),
            c"quit".as_ptr(),
            c"set_online".as_ptr(),
            c"x.tgg.online_private".as_ptr(),
            c"join_room".as_ptr(),
        ];

        let host = unsafe {
            crate::melee_handoff_abi::melee_handoff_host_connect_env(
                c"tgg-melee".as_ptr(),
                c"0.1.0".as_ptr(),
                caps.as_ptr(),
                caps.len(),
                env.as_ptr(),
            )
        };
        assert!(!host.is_null());

        let ctrl_thread = std::thread::spawn(move || {
            let mut ctrl = listener
                .accept(
                    melee_handoff::ClientInfo {
                        name: "test-studio".into(),
                        version: "0.1.0".into(),
                    },
                    Some(Duration::from_secs(3)),
                )
                .unwrap();
            let ack = ctrl
                .send_command(&melee_handoff::Command {
                    id: "cmd-1".into(),
                    need: vec![melee_handoff::Capability::from("set_online")],
                    action: melee_handoff::HandoffAction::SetOnline {
                        state: "searching".into(),
                        queue: Some("unranked".into()),
                    },
                })
                .unwrap();
            assert!(ack.ok);
            assert_eq!(ack.id, "cmd-1");
            let msg = ctrl.next_message().unwrap().unwrap();
            match msg {
                melee_handoff::HandoffMessage::Event(ev) => {
                    assert_eq!(ev.event, "x.tgg.online_private");
                    assert_eq!(ev.data["room_code"], "ABCD");
                }
                other => panic!("unexpected message: {other:?}"),
            }
        });

        let mut cmd = std::mem::MaybeUninit::<melee_handoff::ffi::MeleeHandoffCommand>::zeroed();
        let mut got_cmd = false;
        for _ in 0..200 {
            let rc = unsafe {
                crate::melee_handoff_abi::melee_handoff_host_poll(host, cmd.as_mut_ptr())
            };
            if rc == 1 {
                got_cmd = true;
                break;
            }
            std::thread::sleep(Duration::from_millis(5));
        }
        assert!(got_cmd);
        let cmd = unsafe { cmd.assume_init() };
        assert_eq!(cmd.kind, 8); // MELEE_HANDOFF_ACTION_SET_ONLINE
        assert_eq!(
            unsafe { CStr::from_ptr(cmd.online_state) }.to_str().unwrap(),
            "searching"
        );
        assert_eq!(
            unsafe { CStr::from_ptr(cmd.online_queue) }.to_str().unwrap(),
            "unranked"
        );
        assert_eq!(
            unsafe { crate::melee_handoff_abi::melee_handoff_host_controller_count(host) },
            1
        );
        let ack_rc = unsafe {
            crate::melee_handoff_abi::melee_handoff_host_ack(
                host,
                cmd.conn_id,
                cmd.id,
                0,
                std::ptr::null(),
                std::ptr::null(),
            )
        };
        assert_eq!(ack_rc, 0);
        let ev_rc = unsafe {
            crate::melee_handoff_abi::melee_handoff_host_emit_event(
                host,
                c"x.tgg.online_private".as_ptr(),
                c"{\"room_code\":\"ABCD\",\"room_link\":\"\",\"signin_url\":\"\",\"signin_code\":\"\"}"
                    .as_ptr(),
            )
        };
        assert_eq!(ev_rc, 1);

        ctrl_thread.join().unwrap();
        unsafe { crate::melee_handoff_abi::melee_handoff_host_destroy(host) };
    }
}
