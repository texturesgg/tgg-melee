// SPDX-License-Identifier: GPL-3.0-or-later
//! Small JSON helpers for C host code (`host/companion.c`) so C never parses or
//! escapes JSON by hand.

use std::ffi::c_char;

use serde_json::{Value, json};

use crate::{copy_cstr_utf8, cstr_to_opt};

/// Extract a non-empty top-level string field `key` from a JSON object `json`.
///
/// Writes the extracted UTF-8 string into `out` (NUL-terminated) and returns
/// `true` if `json` is a valid JSON object containing a non-empty string at
/// `key`. Otherwise writes `""` into `out` (if non-null and `cap > 0`) and
/// returns `false`.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn tgg_support_extract_json_string(
    json: *const c_char,
    key: *const c_char,
    out: *mut c_char,
    cap: usize,
) -> bool {
    if !out.is_null() && cap > 0 {
        unsafe { *out = 0 };
    }
    let Some(json_str) = (unsafe { cstr_to_opt(json) }) else {
        return false;
    };
    let Some(key_str) = (unsafe { cstr_to_opt(key) }) else {
        return false;
    };
    if json_str.is_empty() || key_str.is_empty() {
        return false;
    }
    let Ok(val) = serde_json::from_str::<Value>(&json_str) else {
        return false;
    };
    let Some(s) = val
        .get(&key_str)
        .and_then(Value::as_str)
        .filter(|s| !s.is_empty())
    else {
        return false;
    };
    unsafe { copy_cstr_utf8(out, cap, s) };
    true
}

/// Encode the private MEP-3 `x.tgg.online_private` payload JSON:
/// `{"room_code":"...","room_link":"...","signin_url":"...","signin_code":"..."}`.
///
/// NULL pointers are treated as `""`. Returns `true` if the full compact JSON
/// fits in `out` (including trailing NUL), or `false` if `out` is NULL or too
/// small (leaving `out` empty if `cap > 0`).
#[unsafe(no_mangle)]
pub unsafe extern "C" fn tgg_support_encode_online_private_json(
    room_code: *const c_char,
    room_link: *const c_char,
    signin_url: *const c_char,
    signin_code: *const c_char,
    out: *mut c_char,
    cap: usize,
) -> bool {
    if out.is_null() || cap == 0 {
        return false;
    }
    unsafe { *out = 0 };

    let room_code = unsafe { cstr_to_opt(room_code) }.unwrap_or_default();
    let room_link = unsafe { cstr_to_opt(room_link) }.unwrap_or_default();
    let signin_url = unsafe { cstr_to_opt(signin_url) }.unwrap_or_default();
    let signin_code = unsafe { cstr_to_opt(signin_code) }.unwrap_or_default();

    let payload = json!({
        "room_code": room_code,
        "room_link": room_link,
        "signin_url": signin_url,
        "signin_code": signin_code,
    });
    let Ok(encoded) = serde_json::to_string(&payload) else {
        return false;
    };
    if encoded.len() >= cap {
        return false;
    }
    unsafe {
        std::ptr::copy_nonoverlapping(encoded.as_ptr(), out.cast::<u8>(), encoded.len());
        *out.add(encoded.len()) = 0;
    }
    true
}

/// Validates that `json` is well-formed UTF-8 JSON within `max_bytes`
/// (if `max_bytes > 0`, rejects inputs strictly longer than `max_bytes`).
#[unsafe(no_mangle)]
pub unsafe extern "C" fn tgg_support_validate_json(json: *const c_char, max_bytes: usize) -> bool {
    if json.is_null() {
        return false;
    }
    let Ok(raw) = (unsafe { std::ffi::CStr::from_ptr(json) }).to_str() else {
        return false;
    };
    if raw.is_empty() || (max_bytes > 0 && raw.len() > max_bytes) {
        return false;
    }
    serde_json::from_str::<Value>(raw).is_ok()
}

#[cfg(test)]
mod tests {
    use super::*;
    use std::ffi::CStr;

    #[test]
    fn extract_json_string_parses_valid_and_rejects_missing() {
        let mut buf = [0 as c_char; 128];
        let ok = unsafe {
            tgg_support_extract_json_string(
                c"{\"path\":\"/tmp/test \\\"quote\\\".slp\"}".as_ptr(),
                c"path".as_ptr(),
                buf.as_mut_ptr(),
                buf.len(),
            )
        };
        assert!(ok);
        let got = unsafe { CStr::from_ptr(buf.as_ptr()) }.to_str().unwrap();
        assert_eq!(got, "/tmp/test \"quote\".slp");

        let missing = unsafe {
            tgg_support_extract_json_string(
                c"{\"other\":\"x\"}".as_ptr(),
                c"path".as_ptr(),
                buf.as_mut_ptr(),
                buf.len(),
            )
        };
        assert!(!missing);
        assert_eq!(buf[0], 0);

        let empty = unsafe {
            tgg_support_extract_json_string(
                c"{\"path\":\"\"}".as_ptr(),
                c"path".as_ptr(),
                buf.as_mut_ptr(),
                buf.len(),
            )
        };
        assert!(!empty);

        let bad_json = unsafe {
            tgg_support_extract_json_string(
                c"{not json".as_ptr(),
                c"path".as_ptr(),
                buf.as_mut_ptr(),
                buf.len(),
            )
        };
        assert!(!bad_json);
    }

    #[test]
    fn encode_online_private_json_escapes_and_roundtrips() {
        let mut buf = [0 as c_char; 512];
        let ok = unsafe {
            tgg_support_encode_online_private_json(
                c"AB\"12\\".as_ptr(),
                c"https://textures.gg/join?c=1&x=2".as_ptr(),
                std::ptr::null(),
                c"CODE-99".as_ptr(),
                buf.as_mut_ptr(),
                buf.len(),
            )
        };
        assert!(ok);
        let raw = unsafe { CStr::from_ptr(buf.as_ptr()) }.to_str().unwrap();
        let v: Value = serde_json::from_str(raw).unwrap();
        assert_eq!(v["room_code"], "AB\"12\\");
        assert_eq!(v["room_link"], "https://textures.gg/join?c=1&x=2");
        assert_eq!(v["signin_url"], "");
        assert_eq!(v["signin_code"], "CODE-99");

        // Too small buffer fails cleanly without truncating JSON
        let mut tiny = [0 as c_char; 8];
        let too_small = unsafe {
            tgg_support_encode_online_private_json(
                c"ABCD".as_ptr(),
                std::ptr::null(),
                std::ptr::null(),
                std::ptr::null(),
                tiny.as_mut_ptr(),
                tiny.len(),
            )
        };
        assert!(!too_small);
        assert_eq!(tiny[0], 0);
    }

    #[test]
    fn validate_json_checks_syntax_and_size() {
        unsafe {
            assert!(tgg_support_validate_json(c"{}".as_ptr(), 128));
            assert!(tgg_support_validate_json(c"{\"count\":3,\"ok\":true}".as_ptr(), 128));
            assert!(tgg_support_validate_json(c"[1,2,3]".as_ptr(), 128));
            assert!(tgg_support_validate_json(c"42".as_ptr(), 128));
            assert!(!tgg_support_validate_json(std::ptr::null(), 128));
            assert!(!tgg_support_validate_json(c"".as_ptr(), 128));
            assert!(!tgg_support_validate_json(c"{bad".as_ptr(), 128));
            assert!(!tgg_support_validate_json(c"{\"a\":123456}".as_ptr(), 5));
        }
    }
}
