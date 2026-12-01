// SPDX-License-Identifier: GPL-3.0-or-later
//! C ABI types, enum constants, and packed Dolphin GX object layouts.
//!
//! All `#[repr(C)]` definitions match `extern/aurora/include/dolphin/gx/*.h`
//! with `TARGET_PC` defined.

use std::ffi::c_void;

pub type GXBool = u8;
pub const GX_FALSE: GXBool = 0;
pub const GX_TRUE: GXBool = 1;

// VI TV modes (GXStruct.h)
pub const VI_TVMODE_NTSC_INT: u32 = 0;
pub const VI_XFBMODE_DF: u32 = 1;

// GXProjectionType
pub const GX_PERSPECTIVE: u32 = 0;
pub const GX_ORTHOGRAPHIC: u32 = 1;

// GXPrimitive
pub const GX_QUADS: u8 = 0x80;
pub const GX_TRIANGLES: u8 = 0x90;
pub const GX_TRIANGLESTRIP: u8 = 0x98;
pub const GX_TRIANGLEFAN: u8 = 0xA0;
pub const GX_LINES: u8 = 0xA8;
pub const GX_LINESTRIP: u8 = 0xB0;
pub const GX_POINTS: u8 = 0xB8;

// GXAttr
pub const GX_VA_PNMTXIDX: u32 = 0;
pub const GX_VA_TEX0MTXIDX: u32 = 1;
pub const GX_VA_TEX7MTXIDX: u32 = 8;
pub const GX_VA_POS: u32 = 9;
pub const GX_VA_NRM: u32 = 10;
pub const GX_VA_CLR0: u32 = 11;
pub const GX_VA_CLR1: u32 = 12;
pub const GX_VA_TEX0: u32 = 13;
pub const GX_VA_TEX7: u32 = 20;
pub const GX_POS_MTX_ARRAY: u32 = 21;
pub const GX_NRM_MTX_ARRAY: u32 = 22;
pub const GX_TEX_MTX_ARRAY: u32 = 23;
pub const GX_LIGHT_ARRAY: u32 = 24;
pub const GX_VA_NBT: u32 = 25;
pub const GX_VA_MAX_ATTR: usize = 26;

// GXAttrType
pub const GX_NONE: u32 = 0;
pub const GX_DIRECT: u32 = 1;
pub const GX_INDEX8: u32 = 2;
pub const GX_INDEX16: u32 = 3;

// GXCompCnt
pub const GX_POS_XY: u32 = 0;
pub const GX_POS_XYZ: u32 = 1;
pub const GX_NRM_XYZ: u32 = 0;
pub const GX_NRM_NBT: u32 = 1;
pub const GX_NRM_NBT3: u32 = 2;
pub const GX_CLR_RGB: u32 = 0;
pub const GX_CLR_RGBA: u32 = 1;
pub const GX_TEX_S: u32 = 0;
pub const GX_TEX_ST: u32 = 1;

// GXCompType
pub const GX_U8: u32 = 0;
pub const GX_S8: u32 = 1;
pub const GX_U16: u32 = 2;
pub const GX_S16: u32 = 3;
pub const GX_F32: u32 = 4;
pub const GX_RGB565: u32 = 0;
pub const GX_RGB8: u32 = 1;
pub const GX_RGBX8: u32 = 2;
pub const GX_RGBA4: u32 = 3;
pub const GX_RGBA6: u32 = 4;
pub const GX_RGBA8: u32 = 5;

// GXChannelID
pub const GX_COLOR0: u32 = 0;
pub const GX_COLOR1: u32 = 1;
pub const GX_ALPHA0: u32 = 2;
pub const GX_ALPHA1: u32 = 3;
pub const GX_COLOR0A0: u32 = 4;
pub const GX_COLOR1A1: u32 = 5;

// GXTevMode
pub const GX_MODULATE: u32 = 0;
pub const GX_DECAL: u32 = 1;
pub const GX_BLEND: u32 = 2;
pub const GX_REPLACE: u32 = 3;
pub const GX_PASSCLR: u32 = 4;

// GXTevColorArg
pub const GX_CC_CPREV: u32 = 0;
pub const GX_CC_TEXC: u32 = 8;
pub const GX_CC_TEXA: u32 = 9;
pub const GX_CC_RASC: u32 = 10;
pub const GX_CC_ONE: u32 = 12;
pub const GX_CC_ZERO: u32 = 15;

// GXTevAlphaArg
pub const GX_CA_APREV: u32 = 0;
pub const GX_CA_TEXA: u32 = 4;
pub const GX_CA_RASA: u32 = 5;
pub const GX_CA_ZERO: u32 = 7;

// GXTevOp / Bias / Scale / Reg
pub const GX_TEV_ADD: u32 = 0;
pub const GX_TB_ZERO: u32 = 0;
pub const GX_CS_SCALE_1: u32 = 0;

// GXBlendMode
pub const GX_BM_BLEND: u32 = 1;
pub const GX_TEVPREV: u32 = 0;

// GXSpotFn
pub const GX_SP_OFF: u32 = 0;
pub const GX_SP_FLAT: u32 = 1;
pub const GX_SP_COS: u32 = 2;
pub const GX_SP_COS2: u32 = 3;
pub const GX_SP_SHARP: u32 = 4;
pub const GX_SP_RING1: u32 = 5;
pub const GX_SP_RING2: u32 = 6;

// GXDistAttnFn
pub const GX_DA_OFF: u32 = 0;
pub const GX_DA_GENTLE: u32 = 1;
pub const GX_DA_MEDIUM: u32 = 2;
pub const GX_DA_STEEP: u32 = 3;

// Matrix IDs
pub const GX_PNMTX0: u32 = 0;
pub const GX_PNMTX9: u32 = 27;
pub const GX_TEXMTX0: u32 = 30;
pub const GX_IDENTITY: u32 = 60;
pub const GX_PTTEXMTX0: u32 = 64;
pub const GX_PTIDENTITY: u32 = 125;

// GXTexMtxType
pub const GX_MTX3X4: u32 = 0;
pub const GX_MTX2X4: u32 = 1;

// GXTexFmt
pub const GX_TF_I4: u32 = 0x0;
pub const GX_TF_I8: u32 = 0x1;
pub const GX_TF_IA4: u32 = 0x2;
pub const GX_TF_IA8: u32 = 0x3;
pub const GX_TF_RGB565: u32 = 0x4;
pub const GX_TF_RGB5A3: u32 = 0x5;
pub const GX_TF_RGBA8: u32 = 0x6;
pub const GX_TF_C4: u32 = 0x8;
pub const GX_TF_C8: u32 = 0x9;
pub const GX_TF_C14X2: u32 = 0xA;
pub const GX_TF_CMPR: u32 = 0xE;

pub const GX_CTF_R4: u32 = 0x20;
pub const GX_CTF_RA4: u32 = 0x22;
pub const GX_CTF_RA8: u32 = 0x23;
pub const GX_CTF_A8: u32 = 0x27;
pub const GX_CTF_R8: u32 = 0x28;
pub const GX_CTF_G8: u32 = 0x29;
pub const GX_CTF_B8: u32 = 0x2A;
pub const GX_CTF_RG8: u32 = 0x2B;
pub const GX_CTF_GB8: u32 = 0x2C;

pub const GX_TF_Z8: u32 = 0x11;
pub const GX_TF_Z16: u32 = 0x13;
pub const GX_TF_Z24X8: u32 = 0x16;
pub const GX_CTF_Z4: u32 = 0x30;
pub const GX_CTF_Z8M: u32 = 0x39;
pub const GX_CTF_Z8L: u32 = 0x3A;
pub const GX_CTF_Z16L: u32 = 0x3C;

#[repr(C)]
#[derive(Clone, Copy, Debug, Default, PartialEq, Eq)]
pub struct GXColor {
    pub r: u8,
    pub g: u8,
    pub b: u8,
    pub a: u8,
}

#[repr(C)]
#[derive(Clone, Copy, Debug, Default, PartialEq, Eq)]
pub struct GXColorS10 {
    pub r: i16,
    pub g: i16,
    pub b: i16,
    pub a: i16,
}

#[repr(C)]
#[derive(Clone, Copy, Debug)]
pub struct GXRenderModeObj {
    pub vi_tv_mode: u32,
    pub fb_width: u16,
    pub efb_height: u16,
    pub xfb_height: u16,
    pub vi_x_origin: u16,
    pub vi_y_origin: u16,
    pub vi_width: u16,
    pub vi_height: u16,
    pub xfb_mode: u32,
    pub field_rendering: u8,
    pub aa: u8,
    pub sample_pattern: [[u8; 2]; 12],
    pub vfilter: [u8; 7],
}

#[repr(C)]
#[derive(Clone, Copy)]
pub struct GXTexObj {
    pub dummy: [u32; 16],
}

#[repr(C)]
#[derive(Clone, Copy)]
pub struct GXTlutObj {
    pub dummy: [u32; 10],
}

#[repr(C)]
#[derive(Clone, Copy)]
pub struct GXLightObj {
    pub dummy: [u32; 16],
}

#[repr(C)]
#[derive(Clone, Copy, Debug)]
pub struct GXVtxDescList {
    pub attr: u32,
    pub ty: u32,
}

#[repr(C)]
#[derive(Clone, Copy, Debug)]
pub struct GXVtxAttrFmtList {
    pub attr: u32,
    pub cnt: u32,
    pub ty: u32,
    pub frac: u8,
}

#[repr(C)]
#[derive(Clone, Copy, Debug, Default)]
pub struct GXFogAdjTable {
    pub r: [u16; 10],
}

#[repr(C)]
#[derive(Clone, Copy)]
pub struct GXFifoObj {
    pub pad: [u8; 128],
}

pub type GXDrawDoneCallback = Option<unsafe extern "C" fn()>;
pub type GXDrawSyncCallback = Option<unsafe extern "C" fn(u16)>;

/// Internal layout stored inside `GXTexObj` (64 bytes on TARGET_PC).
#[repr(C)]
#[derive(Clone, Copy, Debug)]
pub struct TexObjRepr {
    pub data: *const c_void,
    pub width: u16,
    pub height: u16,
    pub format: u32,
    pub wrap_s: u8,
    pub wrap_t: u8,
    pub mipmap: u8,
    pub min_filt: u8,
    pub mag_filt: u8,
    pub bias_clamp: u8,
    pub do_edge_lod: u8,
    pub max_aniso: u8,
    pub min_lod: f32,
    pub max_lod: f32,
    pub lod_bias: f32,
    pub tlut: u32,
    pub version: u32,
    pub user_data: *mut c_void,
}

// Compile-time check that TexObjRepr fits inside GXTexObj (64 bytes).
const _: () = assert!(std::mem::size_of::<TexObjRepr>() <= std::mem::size_of::<GXTexObj>());

/// Internal layout stored inside `GXTlutObj` (40 bytes on TARGET_PC).
#[repr(C)]
#[derive(Clone, Copy, Debug)]
pub struct TlutObjRepr {
    pub data: *const c_void,
    pub format: u32,
    pub num_entries: u16,
    pub _pad: u16,
    pub version: u32,
}

const _: () = assert!(std::mem::size_of::<TlutObjRepr>() <= std::mem::size_of::<GXTlutObj>());

/// Internal layout stored inside `GXLightObj` (64 bytes).
#[repr(C)]
#[derive(Clone, Copy, Debug, Default)]
pub struct LightObjRepr {
    pub color: GXColor,
    pub a0: f32,
    pub a1: f32,
    pub a2: f32,
    pub k0: f32,
    pub k1: f32,
    pub k2: f32,
    pub px: f32,
    pub py: f32,
    pub pz: f32,
    pub nx: f32,
    pub ny: f32,
    pub nz: f32,
}

const _: () = assert!(std::mem::size_of::<LightObjRepr>() <= std::mem::size_of::<GXLightObj>());

unsafe impl Send for TexObjRepr {}
unsafe impl Send for TlutObjRepr {}

#[unsafe(no_mangle)]
pub static mut GXNtsc480IntDf: GXRenderModeObj = GXRenderModeObj {
    vi_tv_mode: VI_TVMODE_NTSC_INT,
    fb_width: 640,
    efb_height: 480,
    xfb_height: 480,
    vi_x_origin: 40,
    vi_y_origin: 0,
    vi_width: 640,
    vi_height: 480,
    xfb_mode: VI_XFBMODE_DF,
    field_rendering: 0,
    aa: 0,
    sample_pattern: [[6, 6]; 12],
    vfilter: [8, 8, 10, 12, 10, 8, 8],
};

#[unsafe(no_mangle)]
pub static mut GXNtsc480Int: GXRenderModeObj = GXRenderModeObj {
    vi_tv_mode: VI_TVMODE_NTSC_INT,
    fb_width: 640,
    efb_height: 480,
    xfb_height: 480,
    vi_x_origin: 40,
    vi_y_origin: 0,
    vi_width: 640,
    vi_height: 480,
    xfb_mode: VI_XFBMODE_DF,
    field_rendering: 0,
    aa: 0,
    sample_pattern: [[6, 6]; 12],
    vfilter: [0, 0, 21, 22, 21, 0, 0],
};
