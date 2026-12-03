// SPDX-License-Identifier: GPL-3.0-or-later
//! Companion protocol v2 outbound loopback TCP NDJSON client (`host/companion.c`).
//!
//! Replaces the hand-rolled C sockets, ring buffer, JSON escaper, match throttle,
//! and command parser with a single cross-platform Rust engine that shares
//! `melee-status` types/constants (`PlayerKind`, `DEFAULT_THROTTLE_MS`,
//! `is_loopback_address`).

use std::{
    collections::VecDeque,
    ffi::{CStr, CString, c_char},
    io::{self, Read, Write},
    net::{Ipv4Addr, Shutdown, SocketAddr, SocketAddrV4, TcpStream},
    sync::{
        Mutex, OnceLock,
        mpsc::{self, Receiver, TryRecvError},
    },
    thread,
    time::Duration,
};

use melee_status::{DEFAULT_THROTTLE_MS, PlayerKind, is_loopback_address};
use serde_json::{Value, json};

use crate::{copy_cstr_utf8, cstr_to_opt};

const COMP_MAX_CAPS: usize = 64;
const COMP_TX_CAP: usize = 32_768;
const COMP_MAX_RX_LINE: usize = 65_536;
const COMP_CONNECT_TIMEOUT: Duration = Duration::from_secs(2);
pub const COMP_MAX_PLAYERS: usize = 8;

#[repr(C)]
pub struct TggSupportCompanionOnline {
    pub state: *const c_char,
    pub queue_label: *const c_char,
    pub search_ms: u64,
    pub players: [*const c_char; COMP_MAX_PLAYERS],
    pub n_players: i32,
    pub room_code: *const c_char,
    pub room_link: *const c_char,
    pub room_host: *const c_char,
    pub room_players: [*const c_char; COMP_MAX_PLAYERS],
    pub room_n_players: i32,
    pub room_max: i32,
    pub signin_url: *const c_char,
    pub signin_code: *const c_char,
    pub why: *const c_char,
}

#[repr(C)]
#[derive(Clone, Copy)]
pub struct TggSupportMatchPlayer {
    pub present: i32,
    pub kind: i32,
    pub character_id: i32,
    pub character_content_id: *const c_char,
    pub costume: u32,
    pub stocks: i32,
    pub percent: i32,
    pub team: i32,
}

#[repr(C)]
#[derive(Clone, Copy)]
pub struct TggSupportMatchSnap {
    pub valid: i32,
    pub stage_id: i32,
    pub stage_content_id: *const c_char,
    pub stage_name: *const c_char,
    pub match_kind: *const c_char,
    pub has_timer: i32,
    pub timer_secs: i32,
    pub time_limit: i32,
    pub teams: i32,
    pub paused: i32,
    pub players: [TggSupportMatchPlayer; 4],
}

pub type TggSupportCompanionCmdCb = unsafe extern "C" fn(
    cmd: *const c_char,
    arg: *const c_char,
    reason: *mut c_char,
    reason_cap: i32,
) -> i32;

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct PlayerSnap {
    pub port: u8,
    pub kind: PlayerKind,
    pub character_id: i32,
    pub character_content_id: String,
    pub costume: u32,
    pub stocks: i32,
    pub percent: i32,
    pub team: i32,
}

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct MatchSnap {
    pub stage_id: i32,
    pub stage_content_id: String,
    pub stage_name: String,
    pub match_kind: String,
    pub has_timer: bool,
    pub timer_secs: i32,
    pub time_limit: i32,
    pub teams: bool,
    pub paused: bool,
    pub players: Vec<PlayerSnap>,
}

impl MatchSnap {
    pub fn structural_eq(&self, other: &Self) -> bool {
        if self.stage_id != other.stage_id
            || self.stage_content_id != other.stage_content_id
            || self.stage_name != other.stage_name
            || self.match_kind != other.match_kind
            || self.time_limit != other.time_limit
            || self.teams != other.teams
            || self.paused != other.paused
            || self.players.len() != other.players.len()
        {
            return false;
        }
        self.players.iter().zip(&other.players).all(|(a, b)| {
            a.port == b.port
                && a.kind == b.kind
                && a.character_id == b.character_id
                && a.character_content_id == b.character_content_id
                && a.costume == b.costume
                && a.stocks == b.stocks
                && a.team == b.team
        })
    }

    pub fn to_json_value(&self) -> Value {
        let timer_val = if self.has_timer {
            json!(self.timer_secs)
        } else {
            Value::Null
        };
        let players: Vec<Value> = self
            .players
            .iter()
            .map(|p| {
                let kind_s = match p.kind {
                    PlayerKind::Human => "human",
                    PlayerKind::Cpu => "cpu",
                    PlayerKind::Demo => "demo",
                };
                json!({
                    "port": p.port,
                    "kind": kind_s,
                    "character": p.character_content_id,
                    "character_id": p.character_id,
                    "costume": p.costume,
                    "stocks": p.stocks,
                    "percent": p.percent,
                    "team": p.team,
                })
            })
            .collect();
        json!({
            "stage": self.stage_content_id,
            "stage_name": self.stage_name,
            "stage_id": self.stage_id,
            "match_kind": self.match_kind,
            "timer_secs": timer_val,
            "time_limit": self.time_limit,
            "teams": self.teams,
            "paused": self.paused,
            "players": players,
        })
    }

    unsafe fn from_c(raw: *const TggSupportMatchSnap) -> Option<Self> {
        if raw.is_null() {
            return None;
        }
        let s = unsafe { &*raw };
        if s.valid == 0 {
            return None;
        }
        let stage_content_id = unsafe { cstr_to_opt(s.stage_content_id) }.unwrap_or_default();
        let stage_name = unsafe { cstr_to_opt(s.stage_name) }.unwrap_or_default();
        let match_kind = unsafe { cstr_to_opt(s.match_kind) }
            .filter(|k| !k.is_empty())
            .unwrap_or_else(|| "time".to_owned());

        let mut players = Vec::with_capacity(4);
        for (idx, p) in s.players.iter().enumerate() {
            if p.present == 0 {
                continue;
            }
            let kind = match p.kind {
                0 => PlayerKind::Human,
                1 => PlayerKind::Cpu,
                _ => PlayerKind::Demo,
            };
            let character_content_id =
                unsafe { cstr_to_opt(p.character_content_id) }.unwrap_or_default();
            players.push(PlayerSnap {
                port: (idx + 1) as u8,
                kind,
                character_id: p.character_id,
                character_content_id,
                costume: p.costume,
                stocks: p.stocks.max(0),
                percent: p.percent.max(0),
                team: p.team,
            });
        }

        Some(Self {
            stage_id: s.stage_id,
            stage_content_id,
            stage_name,
            match_kind,
            has_timer: s.has_timer != 0,
            timer_secs: s.timer_secs,
            time_limit: s.time_limit,
            teams: s.teams != 0,
            paused: s.paused != 0,
            players,
        })
    }
}

/// Infer stock/time match outcome from the final match snapshot.
pub fn infer_match_outcome(snap: Option<&MatchSnap>) -> (Vec<u8>, &'static CStr) {
    let Some(snap) = snap else {
        return (Vec::new(), c"unknown");
    };
    if snap.has_timer && snap.time_limit > 0 && snap.timer_secs == 0 {
        return (Vec::new(), c"time");
    }
    if snap.match_kind != "stock" {
        return (Vec::new(), c"unknown");
    }
    let total_players = snap.players.len();
    let mut alive_ports = Vec::with_capacity(4);
    let mut alive_team: Option<i32> = None;
    let mut single_team = true;
    for p in &snap.players {
        if p.stocks > 0 {
            alive_ports.push(p.port);
            match alive_team {
                None => alive_team = Some(p.team),
                Some(t) if t != p.team => single_team = false,
                _ => {}
            }
        }
    }
    if total_players >= 2
        && !alive_ports.is_empty()
        && ((!snap.teams && alive_ports.len() == 1) || (snap.teams && single_team))
    {
        return (alive_ports, c"stocks");
    }
    (Vec::new(), c"unknown")
}

#[derive(Debug, Clone, PartialEq, Eq)]
pub enum OnlineStateData {
    Idle,
    Active {
        state: String,
        queue_label: String,
        search_ms: u64,
        players: Vec<String>,
        room_code: String,
        room_link: String,
        room_host: String,
        room_players: Vec<String>,
        room_max: i32,
        signin_url: String,
        signin_code: String,
        why: String,
    },
}

impl Default for OnlineStateData {
    fn default() -> Self {
        Self::Idle
    }
}

impl OnlineStateData {
    fn to_json_value(&self) -> Value {
        match self {
            Self::Idle => json!({ "state": "idle" }),
            Self::Active {
                state,
                queue_label,
                search_ms,
                players,
                room_code,
                room_link,
                room_host,
                room_players,
                room_max,
                signin_url,
                signin_code,
                why,
            } => json!({
                "state": state,
                "queue_label": queue_label,
                "search_ms": search_ms,
                "players": players,
                "room": {
                    "code": room_code,
                    "link": room_link,
                    "host": room_host,
                    "players": room_players,
                    "max": room_max,
                },
                "signin": {
                    "url": signin_url,
                    "code": signin_code,
                },
                "why": why,
            }),
        }
    }

    unsafe fn from_c(raw: *const TggSupportCompanionOnline) -> Self {
        if raw.is_null() {
            return Self::Idle;
        }
        let s = unsafe { &*raw };
        let Some(state) = (unsafe { cstr_to_opt(s.state) }).filter(|v| !v.is_empty()) else {
            return Self::Idle;
        };
        let collect_list = |arr: &[*const c_char; COMP_MAX_PLAYERS], n: i32| -> Vec<String> {
            let count = n.clamp(0, COMP_MAX_PLAYERS as i32) as usize;
            let mut out = Vec::with_capacity(count);
            for &ptr in &arr[..count] {
                if let Some(item) = unsafe { cstr_to_opt(ptr) }
                    && !item.is_empty()
                {
                    out.push(item);
                }
            }
            out
        };
        Self::Active {
            state,
            queue_label: unsafe { cstr_to_opt(s.queue_label) }.unwrap_or_default(),
            search_ms: s.search_ms,
            players: collect_list(&s.players, s.n_players),
            room_code: unsafe { cstr_to_opt(s.room_code) }.unwrap_or_default(),
            room_link: unsafe { cstr_to_opt(s.room_link) }.unwrap_or_default(),
            room_host: unsafe { cstr_to_opt(s.room_host) }.unwrap_or_default(),
            room_players: collect_list(&s.room_players, s.room_n_players),
            room_max: s.room_max,
            signin_url: unsafe { cstr_to_opt(s.signin_url) }.unwrap_or_default(),
            signin_code: unsafe { cstr_to_opt(s.signin_code) }.unwrap_or_default(),
            why: unsafe { cstr_to_opt(s.why) }.unwrap_or_default(),
        }
    }
}

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct ParsedCommand {
    pub id: i64,
    pub cmd: String,
    pub arg: String,
}

pub fn parse_command_line(line: &[u8]) -> Option<ParsedCommand> {
    let v: Value = serde_json::from_slice(line).ok()?;
    let obj = v.as_object()?;
    let cmd = obj
        .get("cmd")
        .and_then(Value::as_str)
        .filter(|s| !s.is_empty())?
        .to_owned();
    let id = obj
        .get("id")
        .and_then(|x| x.as_i64().or_else(|| x.as_f64().map(|f| f as i64)))
        .unwrap_or(0);
    let arg = obj
        .get("arg")
        .and_then(Value::as_str)
        .or_else(|| match cmd.as_str() {
            "join_room" => obj.get("code").and_then(Value::as_str),
            "start_search" => obj.get("mode").and_then(Value::as_str),
            "load_replay" => obj.get("path").and_then(Value::as_str),
            _ => None,
        })
        .unwrap_or("")
        .to_owned();
    Some(ParsedCommand { id, cmd, arg })
}

/// Parse `TGG_COMPANION=127.0.0.1:<port>:<token>` (loopback only).
pub fn parse_companion_env(env: &str) -> Option<(SocketAddr, String)> {
    let mut parts = env.splitn(3, ':');
    let host = parts.next()?;
    let port_str = parts.next()?;
    let token = parts.next()?;
    if host != "127.0.0.1" {
        return None;
    }
    let port: u16 = port_str.parse().ok()?;
    if port == 0 || !is_loopback_address(&format!("{host}:{port}")) {
        return None;
    }
    if token.is_empty() || token.chars().any(char::is_whitespace) {
        return None;
    }
    Some((
        SocketAddr::V4(SocketAddrV4::new(Ipv4Addr::LOCALHOST, port)),
        token.to_owned(),
    ))
}

#[derive(Debug, Clone, PartialEq, Eq)]
struct SessionSent {
    activity: String,
    mod_set_id: String,
    replay_path: String,
}

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
enum MatchSentState {
    Unsent,
    Null,
    Active,
}

pub struct CompanionEngine {
    enabled: bool,
    pending_connect: Option<Receiver<io::Result<TcpStream>>>,
    stream: Option<TcpStream>,
    hello_sent: bool,
    token: String,

    caps: Vec<String>,
    replay_path: String,

    last_session: Option<SessionSent>,
    online_state: OnlineStateData,
    online_dirty: bool,

    match_sent_state: MatchSentState,
    sent_match: Option<MatchSnap>,
    latest_match: Option<MatchSnap>,
    last_match_ms: u64,
    was_in_match: bool,

    tx: VecDeque<u8>,
    rx: Vec<u8>,
    rx_discarding: bool,
}

impl Default for CompanionEngine {
    fn default() -> Self {
        Self {
            enabled: false,
            pending_connect: None,
            stream: None,
            hello_sent: false,
            token: String::new(),
            caps: Vec::new(),
            replay_path: String::new(),
            last_session: None,
            online_state: OnlineStateData::Idle,
            online_dirty: false,
            match_sent_state: MatchSentState::Unsent,
            sent_match: None,
            latest_match: None,
            last_match_ms: 0,
            was_in_match: false,
            tx: VecDeque::new(),
            rx: Vec::new(),
            rx_discarding: false,
        }
    }
}

impl CompanionEngine {
    pub fn init_from_env(&mut self, env: &str) {
        let Some((addr, token)) = parse_companion_env(env) else {
            return;
        };
        self.disconnect();
        self.token = token;
        self.enabled = true;
        let (tx, rx) = mpsc::channel();
        self.pending_connect = Some(rx);
        let _ = thread::Builder::new()
            .name("tgg-companion-connect".to_owned())
            .spawn(move || {
                let res = TcpStream::connect_timeout(&addr, COMP_CONNECT_TIMEOUT).and_then(|s| {
                    s.set_nonblocking(true)?;
                    let _ = s.set_nodelay(true);
                    Ok(s)
                });
                let _ = tx.send(res);
            });
    }

    #[cfg(test)]
    pub fn attach_stream(&mut self, stream: TcpStream, token: &str) {
        let _ = stream.set_nonblocking(true);
        let _ = stream.set_nodelay(true);
        self.disconnect();
        self.token = token.to_owned();
        self.enabled = true;
        self.stream = Some(stream);
    }

    pub fn is_enabled(&self) -> bool {
        self.enabled
    }

    pub fn is_connected(&self) -> bool {
        self.stream.is_some()
    }

    pub fn disconnect(&mut self) {
        self.pending_connect = None;
        self.stream = None;
        self.enabled = false;
        self.hello_sent = false;
        self.last_session = None;
        self.online_dirty = false;
        self.match_sent_state = MatchSentState::Unsent;
        self.sent_match = None;
        self.latest_match = None;
        self.was_in_match = false;
        self.tx.clear();
        self.rx.clear();
        self.rx_discarding = false;
    }

    pub fn add_cap(&mut self, cap: &str) {
        if cap.is_empty() || self.caps.len() >= COMP_MAX_CAPS {
            return;
        }
        if !self.caps.iter().any(|c| c == cap) {
            self.caps.push(cap.to_owned());
        }
    }

    pub fn set_replay(&mut self, path: &str) {
        self.replay_path.clear();
        self.replay_path.push_str(path);
    }

    pub fn set_online(&mut self, next: OnlineStateData) {
        if !self.enabled {
            return;
        }
        if next != self.online_state {
            self.online_state = next;
            self.online_dirty = true;
        }
        if self.online_dirty {
            self.push_online_state();
        }
    }

    pub fn tx_flush(&mut self) {
        while !self.tx.is_empty() {
            let Some(stream) = self.stream.as_mut() else {
                return;
            };
            let (front, _) = self.tx.as_slices();
            if front.is_empty() {
                self.tx.make_contiguous();
                continue;
            }
            match stream.write(front) {
                Ok(0) => {
                    self.disconnect();
                    return;
                }
                Ok(n) => {
                    self.tx.drain(..n);
                }
                Err(e) if e.kind() == io::ErrorKind::WouldBlock => return,
                Err(e) if e.kind() == io::ErrorKind::Interrupted => continue,
                Err(_) => {
                    self.disconnect();
                    return;
                }
            }
        }
    }

    fn send_line(&mut self, line: &str) -> bool {
        if self.stream.is_none() {
            return false;
        }
        let needed = line.len() + 1;
        if needed > COMP_TX_CAP {
            return false;
        }
        if needed > COMP_TX_CAP - self.tx.len() {
            self.tx_flush();
            if self.stream.is_none() || needed > COMP_TX_CAP - self.tx.len() {
                return false;
            }
        }
        self.tx.extend(line.as_bytes());
        self.tx.push_back(b'\n');
        self.tx_flush();
        self.stream.is_some()
    }

    fn send_json(&mut self, val: &Value) -> bool {
        match serde_json::to_string(val) {
            Ok(line) => self.send_line(&line),
            Err(_) => false,
        }
    }

    fn send_hello(
        &mut self,
        now_ms: u64,
        activity: &str,
        mod_set_id: &str,
        in_match: bool,
        match_snap: Option<&MatchSnap>,
    ) {
        if self.stream.is_none() || self.hello_sent {
            return;
        }
        self.add_cap("match");
        self.add_cap("events");
        let hello = json!({
            "type": "hello",
            "v": 2,
            "token": self.token,
            "pid": std::process::id(),
            "mod_set_id": mod_set_id,
            "caps": self.caps,
        });
        if !self.send_json(&hello) {
            return;
        }
        self.hello_sent = true;
        self.last_session = None;
        self.online_dirty = true;
        self.match_sent_state = MatchSentState::Unsent;
        self.sent_match = None;

        self.push_session_state(activity, mod_set_id, in_match);
        self.push_online_state();
        self.push_match_state(now_ms, in_match, match_snap, true);
    }

    fn poll_connect(
        &mut self,
        now_ms: u64,
        activity: &str,
        mod_set_id: &str,
        in_match: bool,
        match_snap: Option<&MatchSnap>,
    ) {
        if self.stream.is_some() {
            if !self.hello_sent {
                self.send_hello(now_ms, activity, mod_set_id, in_match, match_snap);
            }
            return;
        }
        let Some(rx) = self.pending_connect.as_ref() else {
            return;
        };
        match rx.try_recv() {
            Ok(Ok(stream)) => {
                self.pending_connect = None;
                self.stream = Some(stream);
                self.send_hello(now_ms, activity, mod_set_id, in_match, match_snap);
            }
            Ok(Err(_)) | Err(TryRecvError::Disconnected) => {
                self.disconnect();
            }
            Err(TryRecvError::Empty) => {}
        }
    }

    /// Drain inbound bytes and extract complete lines (bounded at `COMP_MAX_RX_LINE`,
    /// NUL-safe, discarding overlong lines until the next `\n` without desyncing).
    pub fn drain_rx_commands(&mut self) -> Vec<ParsedCommand> {
        let mut out = Vec::new();
        let mut chunk = [0u8; 4096];
        loop {
            let Some(stream) = self.stream.as_mut() else {
                break;
            };
            match stream.read(&mut chunk) {
                Ok(0) => {
                    self.disconnect();
                    break;
                }
                Ok(n) => {
                    let mut pos = 0;
                    let data = &chunk[..n];
                    while pos < data.len() {
                        if self.rx_discarding {
                            if let Some(rel) = data[pos..].iter().position(|&b| b == b'\n') {
                                pos += rel + 1;
                                self.rx_discarding = false;
                            } else {
                                break;
                            }
                        } else if let Some(rel) = data[pos..].iter().position(|&b| b == b'\n') {
                            let seg = &data[pos..pos + rel];
                            pos += rel + 1;
                            if self.rx.len() + seg.len() > COMP_MAX_RX_LINE {
                                self.rx.clear();
                                continue;
                            }
                            self.rx.extend_from_slice(seg);
                            if self.rx.last() == Some(&b'\r') {
                                self.rx.pop();
                            }
                            if !self.rx.is_empty()
                                && let Some(cmd) = parse_command_line(&self.rx)
                            {
                                out.push(cmd);
                            }
                            self.rx.clear();
                        } else {
                            let rem = &data[pos..];
                            if self.rx.len() + rem.len() > COMP_MAX_RX_LINE {
                                self.rx.clear();
                                self.rx_discarding = true;
                            } else {
                                self.rx.extend_from_slice(rem);
                            }
                            break;
                        }
                    }
                }
                Err(e) if e.kind() == io::ErrorKind::WouldBlock => break,
                Err(e) if e.kind() == io::ErrorKind::Interrupted => continue,
                Err(_) => {
                    self.disconnect();
                    break;
                }
            }
        }
        out
    }

    pub fn send_ack(&mut self, id: i64, ok: bool, reason: &str) {
        if !self.is_connected() {
            return;
        }
        let msg = if ok {
            json!({ "type": "ack", "id": id, "ok": true })
        } else {
            let r = if reason.is_empty() { "failed" } else { reason };
            json!({ "type": "ack", "id": id, "ok": false, "reason": r })
        };
        self.send_json(&msg);
    }

    pub fn push_session_state(&mut self, activity: &str, mod_set_id: &str, in_match: bool) {
        if !self.is_connected() || !self.hello_sent {
            return;
        }
        let rpath = if !self.replay_path.is_empty() && in_match {
            self.replay_path.as_str()
        } else {
            ""
        };
        let next = SessionSent {
            activity: activity.to_owned(),
            mod_set_id: mod_set_id.to_owned(),
            replay_path: rpath.to_owned(),
        };
        if self.last_session.as_ref() == Some(&next) {
            return;
        }
        let msg = json!({
            "type": "state",
            "topic": "session",
            "data": {
                "activity": next.activity,
                "mod_set_id": next.mod_set_id,
                "replay_path": next.replay_path,
            }
        });
        if self.send_json(&msg) {
            self.last_session = Some(next);
        }
    }

    pub fn push_online_state(&mut self) {
        if !self.is_connected() || !self.hello_sent || !self.online_dirty {
            return;
        }
        let msg = json!({
            "type": "state",
            "topic": "online",
            "data": self.online_state.to_json_value(),
        });
        if self.send_json(&msg) {
            self.online_dirty = false;
        }
    }

    pub fn push_match_state(
        &mut self,
        now_ms: u64,
        in_match: bool,
        match_snap: Option<&MatchSnap>,
        force: bool,
    ) {
        if !self.is_connected() || !self.hello_sent {
            return;
        }
        if !in_match {
            if self.match_sent_state == MatchSentState::Null {
                return;
            }
            if self.send_line(r#"{"type":"state","topic":"match","data":null}"#) {
                self.match_sent_state = MatchSentState::Null;
                self.sent_match = None;
            }
            return;
        }

        let Some(snap) = match_snap else {
            return;
        };
        self.latest_match = Some(snap.clone());

        if !force
            && self.match_sent_state == MatchSentState::Active
            && self.sent_match.as_ref() == Some(snap)
        {
            return;
        }

        let structural_changed = self.match_sent_state != MatchSentState::Active
            || self
                .sent_match
                .as_ref()
                .is_none_or(|prev| !prev.structural_eq(snap));

        if !force
            && !structural_changed
            && now_ms.saturating_sub(self.last_match_ms) < DEFAULT_THROTTLE_MS
        {
            return;
        }

        let msg = json!({
            "type": "state",
            "topic": "match",
            "data": snap.to_json_value(),
        });
        if self.send_json(&msg) {
            self.match_sent_state = MatchSentState::Active;
            self.sent_match = Some(snap.clone());
            self.last_match_ms = now_ms;
        }
    }

    pub fn emit_event(&mut self, name: &str, json_data: Option<&str>) -> Option<String> {
        let parsed_val = json_data
            .filter(|s| !s.is_empty())
            .and_then(|s| serde_json::from_str::<Value>(s).ok());

        let replay_saved_path = if name == "replay_saved" {
            parsed_val
                .as_ref()
                .and_then(|v| v.get("path"))
                .and_then(Value::as_str)
                .filter(|s| !s.is_empty())
                .map(str::to_owned)
        } else {
            None
        };

        if self.is_connected() && self.hello_sent && !name.is_empty() {
            let data = parsed_val.unwrap_or_else(|| json!({}));
            let msg = json!({
                "type": "event",
                "name": name,
                "data": data,
            });
            let _ = self.send_json(&msg);
        }

        replay_saved_path
    }

    pub fn handle_match_transition(&mut self, in_match: bool) {
        if self.was_in_match && !in_match {
            let data = self
                .latest_match
                .as_ref()
                .map(MatchSnap::to_json_value)
                .unwrap_or_else(|| json!({}));
            if self.is_connected() && self.hello_sent {
                let msg = json!({
                    "type": "event",
                    "name": "match_ended",
                    "data": data,
                });
                let _ = self.send_json(&msg);
            }
            self.latest_match = None;
        }
        self.was_in_match = in_match;
    }

    pub fn restarting(&mut self) {
        if !self.is_connected() || !self.hello_sent {
            self.disconnect();
            return;
        }
        let _ = self.send_line(r#"{"type":"restarting"}"#);
        self.tx_flush();
        if let Some(stream) = self.stream.as_ref() {
            let _ = stream.shutdown(Shutdown::Write);
        }
        self.disconnect();
    }
}

fn companion_engine() -> &'static Mutex<CompanionEngine> {
    static ENGINE: OnceLock<Mutex<CompanionEngine>> = OnceLock::new();
    ENGINE.get_or_init(|| Mutex::new(CompanionEngine::default()))
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn tgg_support_companion_init(env_value: *const c_char) {
    let Some(env) = (unsafe { cstr_to_opt(env_value) }) else {
        return;
    };
    if env.is_empty() {
        return;
    }
    companion_engine()
        .lock()
        .unwrap_or_else(|e| e.into_inner())
        .init_from_env(&env);
}

#[unsafe(no_mangle)]
pub extern "C" fn tgg_support_companion_enabled() -> bool {
    companion_engine()
        .lock()
        .unwrap_or_else(|e| e.into_inner())
        .is_enabled()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn tgg_support_companion_add_cap(cap: *const c_char) {
    let Some(c) = (unsafe { cstr_to_opt(cap) }) else {
        return;
    };
    companion_engine()
        .lock()
        .unwrap_or_else(|e| e.into_inner())
        .add_cap(&c);
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn tgg_support_companion_set_online(
    status: *const TggSupportCompanionOnline,
) {
    let next = unsafe { OnlineStateData::from_c(status) };
    companion_engine()
        .lock()
        .unwrap_or_else(|e| e.into_inner())
        .set_online(next);
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn tgg_support_companion_set_replay(path: *const c_char) {
    let s = unsafe { cstr_to_opt(path) }.unwrap_or_default();
    companion_engine()
        .lock()
        .unwrap_or_else(|e| e.into_inner())
        .set_replay(&s);
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn tgg_support_companion_emit_event(
    name: *const c_char,
    json_data: *const c_char,
    out_replay_path: *mut c_char,
    out_replay_cap: usize,
) -> bool {
    let Some(name_str) = (unsafe { cstr_to_opt(name) }) else {
        return false;
    };
    let data_str = unsafe { cstr_to_opt(json_data) };
    let replay_path = companion_engine()
        .lock()
        .unwrap_or_else(|e| e.into_inner())
        .emit_event(&name_str, data_str.as_deref());

    if let Some(p) = replay_path {
        unsafe { copy_cstr_utf8(out_replay_path, out_replay_cap, &p) };
        true
    } else {
        false
    }
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn tgg_support_companion_frame(
    now_ms: u64,
    activity: *const c_char,
    mod_set_id: *const c_char,
    in_match: bool,
    match_snap: *const TggSupportMatchSnap,
    on_cmd: Option<TggSupportCompanionCmdCb>,
) {
    let activity_str = unsafe { cstr_to_opt(activity) }.unwrap_or_else(|| "menu".to_owned());
    let mod_set_str = unsafe { cstr_to_opt(mod_set_id) }.unwrap_or_default();
    let snap = unsafe { MatchSnap::from_c(match_snap) };

    // Step 1: Poll connection, flush pending TX, and drain inbound commands while locked.
    let commands = {
        let mut eng = companion_engine()
            .lock()
            .unwrap_or_else(|e| e.into_inner());
        if !eng.is_enabled() {
            return;
        }
        eng.poll_connect(now_ms, &activity_str, &mod_set_str, in_match, snap.as_ref());
        if !eng.is_connected() {
            return;
        }
        eng.tx_flush();
        if !eng.is_connected() {
            return;
        }
        eng.drain_rx_commands()
    };

    // Step 2: Dispatch commands WITHOUT holding the mutex so mod handlers can
    // reentrantly call tgg_companion_set_online / emit_event / set_replay.
    if let Some(cb) = on_cmd {
        for cmd in commands {
            let still_connected = companion_engine()
                .lock()
                .unwrap_or_else(|e| e.into_inner())
                .is_connected();
            if !still_connected {
                break;
            }
            let Ok(c_cmd) = CString::new(cmd.cmd.as_str()) else {
                continue;
            };
            let c_arg = CString::new(cmd.arg.as_str()).unwrap_or_default();
            let mut reason_buf = [0 as c_char; 64];
            let rc = unsafe {
                cb(
                    c_cmd.as_ptr(),
                    c_arg.as_ptr(),
                    reason_buf.as_mut_ptr(),
                    reason_buf.len() as i32,
                )
            };
            let reason = unsafe { CStr::from_ptr(reason_buf.as_ptr()) }
                .to_string_lossy()
                .into_owned();
            let mut eng = companion_engine()
                .lock()
                .unwrap_or_else(|e| e.into_inner());
            eng.send_ack(cmd.id, rc == 0, &reason);
        }
    }

    // Step 3: Push match_ended event, topic states, and flush TX.
    let mut eng = companion_engine()
        .lock()
        .unwrap_or_else(|e| e.into_inner());
    if !eng.is_connected() {
        return;
    }
    eng.handle_match_transition(in_match);
    eng.push_session_state(&activity_str, &mod_set_str, in_match);
    eng.push_online_state();
    eng.push_match_state(now_ms, in_match, snap.as_ref(), false);
    eng.tx_flush();
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn tgg_support_companion_infer_outcome(
    match_snap: *const TggSupportMatchSnap,
    winners_out: *mut u8,
    winners_count_out: *mut usize,
) -> *const c_char {
    let snap = unsafe { MatchSnap::from_c(match_snap) };
    let (winners, reason) = infer_match_outcome(snap.as_ref());
    let count = winners.len().min(4);
    if !winners_out.is_null() {
        for (i, &w) in winners.iter().take(count).enumerate() {
            unsafe { *winners_out.add(i) = w };
        }
    }
    if !winners_count_out.is_null() {
        unsafe { *winners_count_out = count };
    }
    reason.as_ptr()
}

#[unsafe(no_mangle)]
pub extern "C" fn tgg_support_companion_restarting() {
    companion_engine()
        .lock()
        .unwrap_or_else(|e| e.into_inner())
        .restarting();
}

#[unsafe(no_mangle)]
pub extern "C" fn tgg_support_companion_close() {
    companion_engine()
        .lock()
        .unwrap_or_else(|e| e.into_inner())
        .disconnect();
}

#[cfg(test)]
mod tests {
    use super::*;
    use std::io::{BufRead, BufReader};
    use std::net::TcpListener;

    fn sample_match(timer: i32, p1_stocks: i32, p1_pct: i32, p2_stocks: i32) -> MatchSnap {
        MatchSnap {
            stage_id: 31,
            stage_content_id: "melee/battlefield".to_owned(),
            stage_name: "Battlefield".to_owned(),
            match_kind: "stock".to_owned(),
            has_timer: true,
            timer_secs: timer,
            time_limit: 480,
            teams: false,
            paused: false,
            players: vec![
                PlayerSnap {
                    port: 1,
                    kind: PlayerKind::Human,
                    character_id: 2,
                    character_content_id: "melee/fox".to_owned(),
                    costume: 0,
                    stocks: p1_stocks,
                    percent: p1_pct,
                    team: 0,
                },
                PlayerSnap {
                    port: 2,
                    kind: PlayerKind::Human,
                    character_id: 20,
                    character_content_id: "melee/falco".to_owned(),
                    costume: 1,
                    stocks: p2_stocks,
                    percent: 12,
                    team: 1,
                },
            ],
        }
    }

    #[test]
    fn parse_env_enforces_loopback_and_valid_port() {
        let (addr, tok) = parse_companion_env("127.0.0.1:4242:secret:with:colon").unwrap();
        assert_eq!(addr.port(), 4242);
        assert_eq!(tok, "secret:with:colon");
        assert!(parse_companion_env("192.168.1.5:4242:secret").is_none());
        assert!(parse_companion_env("127.0.0.1:0:secret").is_none());
        assert!(parse_companion_env("127.0.0.1:99999:secret").is_none());
        assert!(parse_companion_env("127.0.0.1:4242:").is_none());
    }

    #[test]
    fn parse_command_fallbacks_and_utf8() {
        let c1 = parse_command_line(br#"{"id":7,"cmd":"join_room","code":"ABCD"}"#).unwrap();
        assert_eq!(c1.id, 7);
        assert_eq!(c1.cmd, "join_room");
        assert_eq!(c1.arg, "ABCD");

        let c2 = parse_command_line(
            br#"{"id":9,"cmd":"load_replay","path":"/replays/Caf\u00e9.slp"}"#,
        )
        .unwrap();
        assert_eq!(c2.arg, "/replays/Café.slp");

        let c3 = parse_command_line(br#"{"id":2,"cmd":"start_search","mode":"ranked"}"#).unwrap();
        assert_eq!(c3.arg, "ranked");

        assert!(parse_command_line(b"not json").is_none());
        assert!(parse_command_line(br#"{"id":1}"#).is_none());
    }

    #[test]
    fn match_outcome_inference_stocks_teams_and_time() {
        let m_stocks = sample_match(300, 2, 40, 0);
        let (w, r) = infer_match_outcome(Some(&m_stocks));
        assert_eq!(w, vec![1]);
        assert_eq!(r, c"stocks");

        let m_time = sample_match(0, 2, 40, 2);
        let (w_t, r_t) = infer_match_outcome(Some(&m_time));
        assert!(w_t.is_empty());
        assert_eq!(r_t, c"time");

        let mut m_teams = sample_match(200, 1, 0, 2);
        m_teams.teams = true;
        m_teams.players[1].team = 0; // both on team 0
        let (w_tm, r_tm) = infer_match_outcome(Some(&m_teams));
        assert_eq!(w_tm, vec![1, 2]);
        assert_eq!(r_tm, c"stocks");
    }

    #[test]
    fn loopback_tcp_hello_throttling_and_framing_resilience() {
        let listener = TcpListener::bind("127.0.0.1:0").unwrap();
        let addr = listener.local_addr().unwrap();

        let client_stream = TcpStream::connect(addr).unwrap();
        let (server_stream, _) = listener.accept().unwrap();
        server_stream
            .set_read_timeout(Some(Duration::from_secs(2)))
            .unwrap();
        let mut server_write = server_stream.try_clone().unwrap();
        let mut reader = BufReader::new(server_stream);

        let mut eng = CompanionEngine::default();
        eng.add_cap("direct-connect");
        eng.attach_stream(client_stream, "tok-xyz");

        let m0 = sample_match(480, 4, 0, 4);
        eng.send_hello(1000, "match", "modset-1", true, Some(&m0));
        eng.tx_flush();

        let mut read_msg = || -> Value {
            let mut line = String::new();
            reader.read_line(&mut line).unwrap();
            serde_json::from_str(&line).unwrap()
        };

        let hello = read_msg();
        assert_eq!(hello["type"], "hello");
        assert_eq!(hello["v"], 2);
        assert_eq!(hello["token"], "tok-xyz");
        assert!(hello["caps"]
            .as_array()
            .unwrap()
            .iter()
            .any(|v| v == "direct-connect"));

        let sess = read_msg();
        assert_eq!(sess["topic"], "session");
        assert_eq!(sess["data"]["activity"], "match");

        let online = read_msg();
        assert_eq!(online["topic"], "online");
        assert_eq!(online["data"]["state"], "idle");

        let mat = read_msg();
        assert_eq!(mat["topic"], "match");
        assert_eq!(mat["data"]["stage"], "melee/battlefield");

        // Continuous percent change within 250ms throttle window -> suppressed
        let m1 = sample_match(480, 4, 15, 4);
        eng.push_match_state(1100, true, Some(&m1), false);
        // Stock change (structural) within throttle window -> sent immediately!
        let m2 = sample_match(480, 3, 0, 4);
        eng.push_match_state(1150, true, Some(&m2), false);
        eng.tx_flush();

        let mat2 = read_msg();
        assert_eq!(mat2["data"]["players"][0]["stocks"], 3);

        // Send an overlong >64 KiB line, a line with embedded NUL, and a valid command
        let mut payload = vec![b'x'; COMP_MAX_RX_LINE + 100];
        payload.push(b'\n');
        payload.extend_from_slice(b"{\"id\":1,\"cmd\":\"bad\0nul\"}\n");
        payload.extend_from_slice(b"{\"id\":42,\"cmd\":\"focus\"}\n");
        server_write.write_all(&payload).unwrap();
        server_write.flush().unwrap();

        // Give loopback a brief moment to deliver bytes to non-blocking socket
        let mut cmds = Vec::new();
        for _ in 0..50 {
            cmds.extend(eng.drain_rx_commands());
            if !cmds.is_empty() {
                break;
            }
            thread::sleep(Duration::from_millis(5));
        }
        assert_eq!(cmds.len(), 1);
        assert_eq!(cmds[0].id, 42);
        assert_eq!(cmds[0].cmd, "focus");

        eng.send_ack(42, true, "");
        eng.restarting();

        let ack = read_msg();
        assert_eq!(ack["type"], "ack");
        assert_eq!(ack["id"], 42);
        assert_eq!(ack["ok"], true);

        let restarting = read_msg();
        assert_eq!(restarting["type"], "restarting");
    }

    #[test]
    fn online_dedup_replay_saved_extraction_and_match_ended_event() {
        let listener = TcpListener::bind("127.0.0.1:0").unwrap();
        let addr = listener.local_addr().unwrap();
        let client_stream = TcpStream::connect(addr).unwrap();
        let (server_stream, _) = listener.accept().unwrap();
        server_stream
            .set_read_timeout(Some(Duration::from_secs(2)))
            .unwrap();
        let mut reader = BufReader::new(server_stream);

        let mut eng = CompanionEngine::default();
        eng.attach_stream(client_stream, "tok-2");

        let m0 = sample_match(400, 3, 25, 1);
        eng.set_replay("/tmp/my-replay.slp");
        eng.send_hello(100, "replay", "ms", true, Some(&m0));
        eng.handle_match_transition(true);

        // Read hello + session + online + match (4 messages)
        let mut read_msg = || -> Value {
            let mut line = String::new();
            reader.read_line(&mut line).unwrap();
            serde_json::from_str(&line).unwrap()
        };
        let _hello = read_msg();
        let sess = read_msg();
        assert_eq!(sess["data"]["replay_path"], "/tmp/my-replay.slp");
        let _online_idle = read_msg();
        let _match0 = read_msg();

        // Online state change sends once; identical second update is deduplicated
        let online_active = OnlineStateData::Active {
            state: "room-waiting".to_owned(),
            queue_label: "Direct".to_owned(),
            search_ms: 500,
            players: vec!["Fox".to_owned()],
            room_code: "ABCD".to_owned(),
            room_link: "https://textures.gg/r/ABCD".to_owned(),
            room_host: "Café".to_owned(),
            room_players: vec!["Café".to_owned(), "Falco".to_owned()],
            room_max: 4,
            signin_url: String::new(),
            signin_code: String::new(),
            why: String::new(),
        };
        eng.set_online(online_active.clone());
        eng.set_online(online_active);
        let online_msg = read_msg();
        assert_eq!(online_msg["topic"], "online");
        assert_eq!(online_msg["data"]["room"]["host"], "Café");

        // replay_saved extracts UTF-8 path and emits event; malformed JSON falls back to {}
        let extracted = eng
            .emit_event(
                "replay_saved",
                Some(r#"{"path":"/replays/Caf\u00e9-game.slp"}"#),
            )
            .unwrap();
        assert_eq!(extracted, "/replays/Café-game.slp");
        let ev1 = read_msg();
        assert_eq!(ev1["type"], "event");
        assert_eq!(ev1["name"], "replay_saved");
        assert_eq!(ev1["data"]["path"], "/replays/Café-game.slp");

        assert!(eng.emit_event("custom", Some("{broken json")).is_none());
        let ev2 = read_msg();
        assert_eq!(ev2["name"], "custom");
        assert_eq!(ev2["data"], json!({}));

        // Leaving match emits match_ended with final snapshot and match=null
        eng.handle_match_transition(false);
        eng.push_match_state(200, false, None, false);
        eng.tx_flush();

        let ended = read_msg();
        assert_eq!(ended["type"], "event");
        assert_eq!(ended["name"], "match_ended");
        assert_eq!(ended["data"]["stage"], "melee/battlefield");

        let match_null = read_msg();
        assert_eq!(match_null["topic"], "match");
        assert!(match_null["data"].is_null());
    }
}
