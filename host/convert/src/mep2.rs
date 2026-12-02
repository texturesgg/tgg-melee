// SPDX-License-Identifier: GPL-3.0-or-later
//! Thin C99 FFI forwarding `melee_status_server_*` to the published MIT
//! `melee-status` crate (MEP-2: Melee Game Status Protocol).

use std::ffi::{CStr, c_char};
use std::panic::{AssertUnwindSafe, catch_unwind};
use std::path::Path;
use std::ptr;
use std::slice;

use melee_status::{
    CharacterRef, EventMessage, HostInfo, LobbyInfo, MatchEndReason, MatchEndedEvent, MatchState,
    OnlineState, PlayerKind, PlayerState, ReplaySavedEvent, ReplayState, SessionState, StageRef,
    StatusServer,
};

pub struct MeleeStatusServer {
    inner: StatusServer,
}

#[repr(C)]
pub struct MeleeStatusPlayer {
    pub port: u8,
    pub kind: u8,
    pub character_id: u16,
    pub costume: u8,
    pub stocks: u16,
    pub percent: u16,
    pub team: u8,
    pub character_slug: *const c_char,
    pub tag: *const c_char,
    pub connect_code: *const c_char,
}

#[repr(C)]
pub struct MeleeStatusMatch {
    pub stage_id: u16,
    pub stage_slug: *const c_char,
    pub stage_name: *const c_char,
    pub match_kind: *const c_char,
    pub timer_secs: u32,
    pub time_limit_secs: u32,
    pub has_timer: u8,
    pub has_time_limit: u8,
    pub teams: u8,
    pub paused: u8,
    pub has_frame: u8,
    pub frame: i32,
    pub players: *const MeleeStatusPlayer,
    pub player_count: usize,
}

#[repr(C)]
pub struct MeleeStatusOnline {
    pub state: *const c_char,
    pub queue: *const c_char,
    pub search_ms: u64,
    pub has_search_ms: u8,
    pub players: *const *const c_char,
    pub player_count: usize,
    pub has_lobby: u8,
    pub lobby_host: *const c_char,
    pub lobby_players: *const *const c_char,
    pub lobby_player_count: usize,
    pub lobby_max: u16,
    pub reason: *const c_char,
}

unsafe fn opt_cstr(ptr: *const c_char) -> Option<String> {
    if ptr.is_null() {
        return None;
    }
    let s = unsafe { CStr::from_ptr(ptr) }.to_str().ok()?;
    if s.is_empty() { None } else { Some(s.to_owned()) }
}

unsafe fn str_array(ptr: *const *const c_char, count: usize) -> Vec<String> {
    if ptr.is_null() || count == 0 {
        return Vec::new();
    }
    let slice = unsafe { slice::from_raw_parts(ptr, count.min(32)) };
    slice.iter().filter_map(|&p| unsafe { opt_cstr(p) }).collect()
}

unsafe fn convert_match(m: &MeleeStatusMatch) -> MatchState {
    let mut stage = StageRef::from_id(m.stage_id);
    if let Some(slug) = unsafe { opt_cstr(m.stage_slug) } {
        stage.slug = slug;
    }
    if let Some(name) = unsafe { opt_cstr(m.stage_name) } {
        stage.name = Some(name);
    }

    let match_kind = unsafe { opt_cstr(m.match_kind) }.unwrap_or_else(|| "stock".into());
    let players = if m.players.is_null() || m.player_count == 0 {
        Vec::new()
    } else {
        let raw = unsafe { slice::from_raw_parts(m.players, m.player_count.min(16)) };
        raw.iter()
            .map(|p| {
                let mut character = CharacterRef::from_id(p.character_id);
                if let Some(slug) = unsafe { opt_cstr(p.character_slug) } {
                    character.slug = slug;
                }
                let kind = match p.kind {
                    1 => PlayerKind::Cpu,
                    2 => PlayerKind::Demo,
                    _ => PlayerKind::Human,
                };
                PlayerState {
                    port: p.port,
                    kind,
                    character,
                    costume: p.costume,
                    stocks: p.stocks,
                    percent: p.percent,
                    team: p.team,
                    tag: unsafe { opt_cstr(p.tag) },
                    connect_code: unsafe { opt_cstr(p.connect_code) },
                }
            })
            .collect()
    };

    MatchState {
        stage,
        match_kind,
        timer_secs: (m.has_timer != 0).then_some(m.timer_secs),
        time_limit_secs: (m.has_time_limit != 0 && m.time_limit_secs > 0)
            .then_some(m.time_limit_secs),
        teams: m.teams != 0,
        paused: m.paused != 0,
        frame: (m.has_frame != 0).then_some(m.frame),
        players,
    }
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn melee_status_server_bind(
    host_name: *const c_char,
    host_version: *const c_char,
    dir_override: *const c_char,
) -> *mut MeleeStatusServer {
    catch_unwind(AssertUnwindSafe(|| {
        let Some(name) = (unsafe { opt_cstr(host_name) }) else {
            return ptr::null_mut();
        };
        let version = unsafe { opt_cstr(host_version) }.unwrap_or_else(|| "0.0.0".into());
        let host = HostInfo { name, version };
        let res = match unsafe { opt_cstr(dir_override) } {
            Some(dir) => StatusServer::bind_in(Path::new(&dir), host),
            None => StatusServer::bind(host),
        };
        match res {
            Ok(inner) => Box::into_raw(Box::new(MeleeStatusServer { inner })),
            Err(_) => ptr::null_mut(),
        }
    }))
    .unwrap_or(ptr::null_mut())
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn melee_status_server_poll(server: *mut MeleeStatusServer, now_ms: u64) {
    let _ = catch_unwind(AssertUnwindSafe(|| {
        if let Some(s) = unsafe { server.as_mut() } {
            s.inner.poll(now_ms);
        }
    }));
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn melee_status_server_set_session(
    server: *mut MeleeStatusServer,
    activity: *const c_char,
    profile: *const c_char,
    replay_path: *const c_char,
) {
    let _ = catch_unwind(AssertUnwindSafe(|| {
        let Some(s) = (unsafe { server.as_mut() }) else {
            return;
        };
        let activity = unsafe { opt_cstr(activity) }.unwrap_or_else(|| "menu".into());
        s.inner.set_session(SessionState {
            activity,
            profile: unsafe { opt_cstr(profile) },
            replay_path: unsafe { opt_cstr(replay_path) },
        });
    }));
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn melee_status_server_set_online(
    server: *mut MeleeStatusServer,
    online: *const MeleeStatusOnline,
) {
    let _ = catch_unwind(AssertUnwindSafe(|| {
        let Some(s) = (unsafe { server.as_mut() }) else {
            return;
        };
        let next = match unsafe { online.as_ref() } {
            None => OnlineState::idle(),
            Some(o) => {
                let state = unsafe { opt_cstr(o.state) }.unwrap_or_else(|| "idle".into());
                let lobby = (o.has_lobby != 0).then(|| LobbyInfo {
                    host: unsafe { opt_cstr(o.lobby_host) }.unwrap_or_default(),
                    players: unsafe { str_array(o.lobby_players, o.lobby_player_count) },
                    max: o.lobby_max,
                    code: None,
                });
                OnlineState {
                    state,
                    queue: unsafe { opt_cstr(o.queue) },
                    search_ms: (o.has_search_ms != 0).then_some(o.search_ms),
                    players: unsafe { str_array(o.players, o.player_count) },
                    lobby,
                    reason: unsafe { opt_cstr(o.reason) },
                }
            }
        };
        s.inner.set_online(next);
    }));
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn melee_status_server_set_match(
    server: *mut MeleeStatusServer,
    match_state: *const MeleeStatusMatch,
    now_ms: u64,
) {
    let _ = catch_unwind(AssertUnwindSafe(|| {
        let Some(s) = (unsafe { server.as_mut() }) else {
            return;
        };
        let next = unsafe { match_state.as_ref() }.map(|m| unsafe { convert_match(m) });
        s.inner.set_match(next, now_ms);
    }));
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn melee_status_server_set_replay(
    server: *mut MeleeStatusServer,
    path: *const c_char,
    frame: i32,
    total_frames: u32,
    has_total_frames: u8,
    paused: u8,
    takeover: u8,
    now_ms: u64,
) {
    let _ = catch_unwind(AssertUnwindSafe(|| {
        let Some(s) = (unsafe { server.as_mut() }) else {
            return;
        };
        let next = unsafe { opt_cstr(path) }.map(|path| ReplayState {
            path,
            frame,
            total_frames: (has_total_frames != 0).then_some(total_frames),
            paused: paused != 0,
            takeover: takeover != 0,
        });
        s.inner.set_replay(next, now_ms);
    }));
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn melee_status_server_emit_match_ended(
    server: *mut MeleeStatusServer,
    final_match: *const MeleeStatusMatch,
    winners: *const u8,
    winner_count: usize,
    end_reason: *const c_char,
) {
    let _ = catch_unwind(AssertUnwindSafe(|| {
        let Some(s) = (unsafe { server.as_mut() }) else {
            return;
        };
        let match_state = unsafe { final_match.as_ref() }.map(|m| unsafe { convert_match(m) });
        let winners_vec = if winners.is_null() || winner_count == 0 {
            Vec::new()
        } else {
            unsafe { slice::from_raw_parts(winners, winner_count.min(16)) }.to_vec()
        };
        let reason = match unsafe { opt_cstr(end_reason) }.as_deref() {
            Some("stocks") => MatchEndReason::Stocks,
            Some("time") => MatchEndReason::Time,
            Some("lras") => MatchEndReason::Lras,
            Some("disconnect") => MatchEndReason::Disconnect,
            _ => MatchEndReason::Unknown,
        };
        let _ = s.inner.emit_event(EventMessage::MatchEnded(MatchEndedEvent {
            match_state,
            winners: winners_vec,
            end_reason: reason,
        }));
    }));
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn melee_status_server_emit_replay_saved(
    server: *mut MeleeStatusServer,
    path: *const c_char,
) {
    let _ = catch_unwind(AssertUnwindSafe(|| {
        let Some(s) = (unsafe { server.as_mut() }) else {
            return;
        };
        if let Some(path) = unsafe { opt_cstr(path) } {
            let _ = s
                .inner
                .emit_event(EventMessage::ReplaySaved(ReplaySavedEvent { path }));
        }
    }));
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn melee_status_server_emit_restarting(server: *mut MeleeStatusServer) {
    let _ = catch_unwind(AssertUnwindSafe(|| {
        if let Some(s) = unsafe { server.as_mut() } {
            let _ = s.inner.emit_event(EventMessage::Restarting);
        }
    }));
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn melee_status_server_free(server: *mut MeleeStatusServer) {
    let _ = catch_unwind(AssertUnwindSafe(|| {
        if !server.is_null() {
            drop(unsafe { Box::from_raw(server) });
        }
    }));
}

#[cfg(test)]
mod tests {
    use super::*;
    use std::ffi::CString;
    use std::time::Duration;

    #[test]
    fn ffi_server_round_trip() {
        let dir = std::env::temp_dir().join(format!(
            "tgg-convert-mep2-test-{}",
            std::process::id()
        ));
        let _ = std::fs::remove_dir_all(&dir);
        std::fs::create_dir_all(&dir).unwrap();

        let host = CString::new("tgg-melee").unwrap();
        let ver = CString::new("0.1.0-test").unwrap();
        let dir_c = CString::new(dir.to_str().unwrap()).unwrap();

        let srv = unsafe { melee_status_server_bind(host.as_ptr(), ver.as_ptr(), dir_c.as_ptr()) };
        assert!(!srv.is_null());

        let activity = CString::new("match").unwrap();
        let profile = CString::new("default").unwrap();
        unsafe {
            melee_status_server_set_session(srv, activity.as_ptr(), profile.as_ptr(), ptr::null());
        }

        let tag = CString::new("FOX").unwrap();
        let players = [MeleeStatusPlayer {
            port: 0,
            kind: 0,
            character_id: 2,
            costume: 0,
            stocks: 4,
            percent: 42,
            team: 0,
            character_slug: ptr::null(),
            tag: tag.as_ptr(),
            connect_code: ptr::null(),
        }];
        let stage_name = CString::new("Battlefield").unwrap();
        let match_kind = CString::new("stock").unwrap();
        let m = MeleeStatusMatch {
            stage_id: 31,
            stage_slug: ptr::null(),
            stage_name: stage_name.as_ptr(),
            match_kind: match_kind.as_ptr(),
            timer_secs: 470,
            time_limit_secs: 480,
            has_timer: 1,
            has_time_limit: 1,
            teams: 0,
            paused: 0,
            has_frame: 1,
            frame: 600,
            players: players.as_ptr(),
            player_count: players.len(),
        };
        unsafe {
            melee_status_server_set_match(srv, &m, 1000);
        }

        let instances = melee_status::discover_instances_in(&dir).unwrap();
        assert_eq!(instances.len(), 1);
        assert_eq!(instances[0].host.name, "tgg-melee");

        let mut client = melee_status::StatusClient::connect(&instances[0]).unwrap();
        client
            .set_read_timeout(Some(Duration::from_secs(2)))
            .unwrap();

        unsafe {
            melee_status_server_poll(srv, 1001);
        }

        let msg = client.next_message().unwrap().unwrap();
        match msg {
            melee_status::Message::Hello(h) => {
                assert_eq!(h.host.name, "tgg-melee");
            }
            other => panic!("expected hello, got {other:?}"),
        }

        let mut saw_session = false;
        let mut saw_match = false;
        for _ in 0..4 {
            match client.next_message().unwrap().unwrap() {
                melee_status::Message::State(melee_status::StateMessage::Session(s)) => {
                    assert_eq!(s.activity, "match");
                    assert_eq!(s.profile.as_deref(), Some("default"));
                    saw_session = true;
                }
                melee_status::Message::State(melee_status::StateMessage::Match(Some(
                    snap_match,
                ))) => {
                    assert_eq!(snap_match.stage.id, 31);
                    assert_eq!(snap_match.stage.slug, "battlefield");
                    assert_eq!(snap_match.players.len(), 1);
                    assert_eq!(snap_match.players[0].character.slug, "fox");
                    assert_eq!(snap_match.players[0].percent, 42);
                    saw_match = true;
                }
                melee_status::Message::State(_) => {}
                other => panic!("unexpected initial message: {other:?}"),
            }
        }
        assert!(saw_session && saw_match);

        let end_reason = CString::new("stocks").unwrap();
        let winners = [0u8];
        unsafe {
            melee_status_server_emit_match_ended(
                srv,
                &m,
                winners.as_ptr(),
                winners.len(),
                end_reason.as_ptr(),
            );
            melee_status_server_free(srv);
        }

        let ev = client.next_message().unwrap().unwrap();
        match ev {
            melee_status::Message::Event(melee_status::EventMessage::MatchEnded(me)) => {
                assert_eq!(me.winners, vec![0]);
                assert_eq!(me.end_reason, MatchEndReason::Stocks);
            }
            other => panic!("expected match_ended event, got {other:?}"),
        }

        let _ = std::fs::remove_dir_all(&dir);
    }
}
