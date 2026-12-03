// SPDX-License-Identifier: GPL-3.0-or-later
//! Non-blocking `tgg` CLI subprocess line streaming and JSON event parsers for
//! `tgg/account.h` (`host/account.c`) and `tgg/restart.h` (`host/restart.c`).

use std::{
    env,
    ffi::{CString, c_char},
    io::Read,
    path::PathBuf,
    process::{Child, Command, Stdio},
    sync::{
        Mutex, OnceLock,
        mpsc::{self, Receiver, TryRecvError},
    },
    thread,
};

use serde_json::Value;

use crate::{copy_cstr_utf8, cstr_to_opt, paths};

const ACCOUNT_MAX_LINE: usize = 64 * 1024;
const RESTART_MAX_LINE: usize = 256 * 1024;
const RETURN_ENV_SEP: char = '\x1e';

/* ---- Account states (must match mods/include/tgg/account.h) --------------- */

pub const TGG_ACCOUNT_IDLE: i32 = 0;
pub const TGG_ACCOUNT_WORKING: i32 = 1;
pub const TGG_ACCOUNT_SIGN_IN: i32 = 2;
pub const TGG_ACCOUNT_DONE: i32 = 3;
pub const TGG_ACCOUNT_FAILED: i32 = 4;

#[repr(C)]
#[derive(Clone, Copy)]
pub struct TggSupportAccountStatus {
    pub state: i32,
    pub code: [c_char; 32],
    pub url: [c_char; 256],
    pub ticket: [c_char; 512],
    pub name: [c_char; 64],
    pub message: [c_char; 256],
}

impl Default for TggSupportAccountStatus {
    fn default() -> Self {
        Self {
            state: TGG_ACCOUNT_IDLE,
            code: [0; 32],
            url: [0; 256],
            ticket: [0; 512],
            name: [0; 64],
            message: [0; 256],
        }
    }
}

/* ---- Restart states (must match mods/include/tgg/restart.h) --------------- */

pub const TGG_RESTART_IDLE: i32 = 0;
pub const TGG_RESTART_WORKING: i32 = 1;
pub const TGG_RESTART_NEEDS_TRUST: i32 = 2;
pub const TGG_RESTART_NOT_NEEDED: i32 = 3;
pub const TGG_RESTART_FAILED: i32 = 4;

#[repr(C)]
#[derive(Clone, Copy)]
pub struct TggSupportRestartStatus {
    pub state: i32,
    pub step: i32,
    pub steps: i32,
    pub bytes: f64,
    pub total: f64,
    pub label: [c_char; 128],
    pub trust: [c_char; 256],
    pub message: [c_char; 256],
}

impl Default for TggSupportRestartStatus {
    fn default() -> Self {
        Self {
            state: TGG_RESTART_IDLE,
            step: 0,
            steps: 0,
            bytes: 0.0,
            total: 0.0,
            label: [0; 128],
            trust: [0; 256],
            message: [0; 256],
        }
    }
}

pub type TggRestartSetEnvFn =
    unsafe extern "C" fn(name: *const c_char, value: *const c_char);
pub type TggRestartRelaunchFn = unsafe extern "C" fn(exe: *const c_char);

/* ---- Resolving tgg & own executable --------------------------------------- */

#[cfg(windows)]
const EXE_SUFFIX: &str = ".exe";
#[cfg(not(windows))]
const EXE_SUFFIX: &str = "";

/// Resolve `tgg`: `$TGG_CLI`, else `tgg[.exe]` beside the game, else `"tgg"` on PATH.
pub fn resolve_tgg_path() -> PathBuf {
    if let Ok(env_cli) = env::var("TGG_CLI")
        && !env_cli.is_empty()
    {
        return PathBuf::from(env_cli);
    }
    if let Some(dir) = paths::exe_dir() {
        let candidate = dir.join(format!("tgg{EXE_SUFFIX}"));
        if candidate.is_file() {
            return candidate;
        }
    }
    PathBuf::from("tgg")
}

fn own_exe_path() -> Option<String> {
    let dir = paths::exe_dir()?;
    Some(
        dir.join(format!("tgg-melee{EXE_SUFFIX}"))
            .to_string_lossy()
            .into_owned(),
    )
}

/* ---- Non-blocking child stdout line streamer ------------------------------ */

enum ProcMsg {
    Line(String),
    LineTooLong,
    Eof,
}

struct LineProc {
    child: Child,
    rx: Receiver<ProcMsg>,
}

impl LineProc {
    fn spawn(exe: &PathBuf, args: &[String], max_line_bytes: usize) -> Option<Self> {
        let mut cmd = Command::new(exe);
        cmd.args(args)
            .stdin(Stdio::null())
            .stdout(Stdio::piped())
            .stderr(Stdio::inherit());
        #[cfg(windows)]
        {
            use std::os::windows::process::CommandExt;
            const CREATE_NO_WINDOW: u32 = 0x0800_0000;
            cmd.creation_flags(CREATE_NO_WINDOW);
        }
        let mut child = cmd.spawn().ok()?;
        let mut stdout = child.stdout.take()?;
        let (tx, rx) = mpsc::channel();
        let _ = thread::Builder::new()
            .name("tgg-cli-reader".to_owned())
            .spawn(move || {
                let mut buf = Vec::with_capacity(1024);
                let mut chunk = [0u8; 4096];
                loop {
                    match stdout.read(&mut chunk) {
                        Ok(0) => {
                            if !buf.is_empty() {
                                if buf.last() == Some(&b'\r') {
                                    buf.pop();
                                }
                                let s = String::from_utf8_lossy(&buf).into_owned();
                                let _ = tx.send(ProcMsg::Line(s));
                            }
                            let _ = tx.send(ProcMsg::Eof);
                            break;
                        }
                        Ok(n) => {
                            let mut start = 0;
                            let data = &chunk[..n];
                            while let Some(rel) = data[start..].iter().position(|&b| b == b'\n') {
                                let seg = &data[start..start + rel];
                                if buf.len() + seg.len() > max_line_bytes {
                                    let _ = tx.send(ProcMsg::LineTooLong);
                                    return;
                                }
                                buf.extend_from_slice(seg);
                                if buf.last() == Some(&b'\r') {
                                    buf.pop();
                                }
                                let s = String::from_utf8_lossy(&buf).into_owned();
                                buf.clear();
                                if tx.send(ProcMsg::Line(s)).is_err() {
                                    return;
                                }
                                start += rel + 1;
                            }
                            let rem = &data[start..];
                            if buf.len() + rem.len() > max_line_bytes {
                                let _ = tx.send(ProcMsg::LineTooLong);
                                return;
                            }
                            buf.extend_from_slice(rem);
                        }
                        Err(e) if e.kind() == std::io::ErrorKind::Interrupted => continue,
                        Err(_) => {
                            let _ = tx.send(ProcMsg::Eof);
                            break;
                        }
                    }
                }
            });
        Some(Self { child, rx })
    }

    fn try_recv(&self) -> Result<ProcMsg, TryRecvError> {
        self.rx.try_recv()
    }
}

impl Drop for LineProc {
    fn drop(&mut self) {
        if matches!(self.child.try_wait(), Ok(None)) {
            let _ = self.child.kill();
        }
        let _ = self.child.wait();
    }
}

/* ---- Account engine ------------------------------------------------------- */

#[derive(Default)]
struct AccountEngine {
    proc: Option<LineProc>,
    status: TggSupportAccountStatus,
}

impl AccountEngine {
    fn stop(&mut self) {
        self.proc = None;
    }

    fn close(&mut self) {
        self.stop();
        self.status = TggSupportAccountStatus::default();
    }

    fn fail(&mut self, msg: &str) {
        self.stop();
        self.status.state = TGG_ACCOUNT_FAILED;
        unsafe { copy_cstr_utf8(self.status.message.as_mut_ptr(), self.status.message.len(), msg) };
    }

    fn start(&mut self, service: &str) -> i32 {
        if self.proc.is_some() || service.is_empty() {
            return -1;
        }
        let exe = resolve_tgg_path();
        let args = vec![
            "account".to_owned(),
            "ticket".to_owned(),
            service.to_owned(),
            "--machine".to_owned(),
        ];
        self.status = TggSupportAccountStatus::default();
        match LineProc::spawn(&exe, &args, ACCOUNT_MAX_LINE) {
            Some(proc) => {
                self.proc = Some(proc);
                self.status.state = TGG_ACCOUNT_WORKING;
                0
            }
            None => {
                self.status.state = TGG_ACCOUNT_FAILED;
                unsafe {
                    copy_cstr_utf8(
                        self.status.message.as_mut_ptr(),
                        self.status.message.len(),
                        "tgg has to be in the game's folder",
                    );
                }
                -1
            }
        }
    }

    fn handle_line(&mut self, line: &str) {
        let Ok(v) = serde_json::from_str::<Value>(line) else {
            return;
        };
        let Some(event) = v.get("event").and_then(Value::as_str) else {
            return;
        };
        match event {
            "signin" => {
                self.status.state = TGG_ACCOUNT_SIGN_IN;
                let code = v.get("code").and_then(Value::as_str).unwrap_or("");
                let url = v.get("url").and_then(Value::as_str).unwrap_or("");
                unsafe {
                    copy_cstr_utf8(self.status.code.as_mut_ptr(), self.status.code.len(), code);
                    copy_cstr_utf8(self.status.url.as_mut_ptr(), self.status.url.len(), url);
                }
            }
            "ticket" => {
                let Some(ticket) = v.get("ticket").and_then(Value::as_str) else {
                    self.fail("textures.gg sent back something the game can't use");
                    return;
                };
                if ticket.len() >= self.status.ticket.len() {
                    self.fail("textures.gg sent back something the game can't use");
                    return;
                }
                let name = v.get("name").and_then(Value::as_str).unwrap_or("");
                self.stop();
                self.status.state = TGG_ACCOUNT_DONE;
                unsafe {
                    copy_cstr_utf8(
                        self.status.ticket.as_mut_ptr(),
                        self.status.ticket.len(),
                        ticket,
                    );
                    copy_cstr_utf8(self.status.name.as_mut_ptr(), self.status.name.len(), name);
                }
            }
            "error" => {
                let msg = v
                    .get("message")
                    .and_then(Value::as_str)
                    .unwrap_or("tgg couldn't sign you in");
                self.fail(msg);
            }
            _ => {}
        }
    }

    fn poll(&mut self) -> TggSupportAccountStatus {
        while let Some(proc) = self.proc.as_ref() {
            match proc.try_recv() {
                Ok(ProcMsg::Line(s)) => self.handle_line(&s),
                Ok(ProcMsg::LineTooLong) => {
                    self.fail("tgg sent a line too long to read");
                    break;
                }
                Ok(ProcMsg::Eof) | Err(TryRecvError::Disconnected) => {
                    if self.status.state == TGG_ACCOUNT_WORKING
                        || self.status.state == TGG_ACCOUNT_SIGN_IN
                    {
                        self.fail("tgg stopped before it was done");
                    } else {
                        self.stop();
                    }
                    break;
                }
                Err(TryRecvError::Empty) => break,
            }
        }
        self.status
    }
}

fn account_engine() -> &'static Mutex<AccountEngine> {
    static ENGINE: OnceLock<Mutex<AccountEngine>> = OnceLock::new();
    ENGINE.get_or_init(|| Mutex::new(AccountEngine::default()))
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn tgg_support_account_start(service: *const c_char) -> i32 {
    let Some(svc) = (unsafe { cstr_to_opt(service) }) else {
        return -1;
    };
    account_engine()
        .lock()
        .unwrap_or_else(|e| e.into_inner())
        .start(&svc)
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn tgg_support_account_poll(status: *mut TggSupportAccountStatus) {
    let st = account_engine()
        .lock()
        .unwrap_or_else(|e| e.into_inner())
        .poll();
    if !status.is_null() {
        unsafe { *status = st };
    }
}

#[unsafe(no_mangle)]
pub extern "C" fn tgg_support_account_close() {
    account_engine()
        .lock()
        .unwrap_or_else(|e| e.into_inner())
        .close();
}

/* ---- Restart engine ------------------------------------------------------- */

pub struct RelaunchPlan {
    pub exe: String,
    pub env_changes: Vec<(String, Option<String>)>,
}

#[derive(Default)]
struct RestartEngine {
    proc: Option<LineProc>,
    status: TggSupportRestartStatus,
    source: String,
    mod_id: String,
    then_arg: String,
    trust_ids: Vec<String>,
}

impl RestartEngine {
    fn fail(&mut self, msg: &str) {
        self.proc = None;
        self.status.state = TGG_RESTART_FAILED;
        unsafe { copy_cstr_utf8(self.status.message.as_mut_ptr(), self.status.message.len(), msg) };
    }

    fn start_proc(&mut self, publishers: &[String], remember: bool) -> i32 {
        let exe = resolve_tgg_path();
        let mut args = vec![
            "profile".to_owned(),
            "prepare".to_owned(),
            self.source.clone(),
            "--machine".to_owned(),
        ];
        for id in publishers {
            if !id.is_empty() {
                args.push("--trust".to_owned());
                args.push(id.clone());
            }
        }
        if remember && !publishers.is_empty() {
            args.push("--remember".to_owned());
        }
        self.status = TggSupportRestartStatus::default();
        match LineProc::spawn(&exe, &args, RESTART_MAX_LINE) {
            Some(proc) => {
                self.proc = Some(proc);
                self.status.state = TGG_RESTART_WORKING;
                unsafe {
                    copy_cstr_utf8(
                        self.status.label.as_mut_ptr(),
                        self.status.label.len(),
                        "Checking the mods",
                    );
                }
                0
            }
            None => {
                self.status.state = TGG_RESTART_FAILED;
                unsafe {
                    copy_cstr_utf8(
                        self.status.message.as_mut_ptr(),
                        self.status.message.len(),
                        "tgg has to be in the game's folder",
                    );
                }
                -1
            }
        }
    }

    fn start_with(&mut self, mod_id: &str, source: &str, then_arg: &str) -> i32 {
        if self.proc.is_some() {
            return -1;
        }
        self.mod_id = mod_id.to_owned();
        self.source = source.to_owned();
        self.then_arg = then_arg.to_owned();
        self.trust_ids.clear();
        self.start_proc(&[], false)
    }

    fn trust(&mut self, yes: bool, remember: bool) -> i32 {
        if self.status.state != TGG_RESTART_NEEDS_TRUST {
            return -1;
        }
        self.proc = None;
        if !yes {
            self.status = TggSupportRestartStatus::default();
            self.trust_ids.clear();
            return 0;
        }
        let pubs = self.trust_ids.clone();
        self.start_proc(&pubs, remember)
    }

    fn cancel(&mut self) {
        self.proc = None;
        self.status = TggSupportRestartStatus::default();
        self.trust_ids.clear();
    }

    fn build_relaunch_plan(&self, done: &Value) -> Result<RelaunchPlan, &'static str> {
        let exe = done
            .get("port")
            .and_then(|p| p.get("executable"))
            .and_then(Value::as_str)
            .filter(|s| !s.is_empty())
            .ok_or("tgg didn't say which game to start")?;
        let back = own_exe_path().ok_or("tgg didn't say which game to start")?;

        let mut env_changes: Vec<(String, Option<String>)> = Vec::new();
        let mut saved_parts: Vec<String> = Vec::new();

        let mut record_change = |name: &str, val: Option<String>| {
            match env::var(name) {
                Ok(was) => saved_parts.push(format!("{name}={was}")),
                Err(_) => saved_parts.push(name.to_owned()),
            }
            env_changes.push((name.to_owned(), val));
        };

        if let Some(env_obj) = done.get("env").and_then(Value::as_object) {
            for (k, v) in env_obj {
                if let Some(vs) = v.as_str() {
                    record_change(k, Some(vs.to_owned()));
                }
            }
        }

        let is_replay = self.source.len() > 4 && self.source.ends_with(".slp");
        record_change(
            "TGG_REPLAY_PLAYER_FILE",
            if is_replay {
                Some(self.source.clone())
            } else {
                None
            },
        );
        record_change("TGG_SKIP_INTRO", Some("1".to_owned()));

        env_changes.push(("TGG_RESTARTED_BY".to_owned(), None));
        env_changes.push(("TGG_RESTARTED_THEN".to_owned(), None));
        env_changes.push(("TGG_RETURN_EXE".to_owned(), Some(back)));
        env_changes.push(("TGG_RETURN_BY".to_owned(), Some(self.mod_id.clone())));
        env_changes.push(("TGG_RETURN_THEN".to_owned(), Some(self.then_arg.clone())));
        env_changes.push((
            "TGG_RETURN_ENV".to_owned(),
            Some(saved_parts.join(&RETURN_ENV_SEP.to_string())),
        ));

        Ok(RelaunchPlan {
            exe: exe.to_owned(),
            env_changes,
        })
    }

    fn handle_line(&mut self, line: &str) -> Option<RelaunchPlan> {
        let Ok(v) = serde_json::from_str::<Value>(line) else {
            return None;
        };
        let Some(event) = v.get("event").and_then(Value::as_str) else {
            return None;
        };
        match event {
            "progress" => {
                self.status.step = v.get("step").and_then(Value::as_f64).unwrap_or(0.0) as i32;
                self.status.steps = v.get("steps").and_then(Value::as_f64).unwrap_or(0.0) as i32;
                self.status.bytes = v.get("bytes").and_then(Value::as_f64).unwrap_or(0.0);
                self.status.total = v.get("total").and_then(Value::as_f64).unwrap_or(0.0);
                let label = v.get("label").and_then(Value::as_str).unwrap_or("");
                unsafe {
                    copy_cstr_utf8(
                        self.status.label.as_mut_ptr(),
                        self.status.label.len(),
                        label,
                    );
                }
            }
            "needs-trust" => {
                self.status.state = TGG_RESTART_NEEDS_TRUST;
                self.trust_ids.clear();
                let mut names = Vec::new();
                if let Some(list) = v.get("publishers").and_then(Value::as_array) {
                    for item in list {
                        let Some(name) = item.get("name").and_then(Value::as_str) else {
                            continue;
                        };
                        let id = item.get("id").and_then(Value::as_str).unwrap_or(name);
                        names.push(name.to_owned());
                        self.trust_ids.push(id.to_owned());
                    }
                }
                let joined = names.join(", ");
                unsafe {
                    copy_cstr_utf8(
                        self.status.trust.as_mut_ptr(),
                        self.status.trust.len(),
                        &joined,
                    );
                }
            }
            "error" => {
                let msg = v
                    .get("message")
                    .and_then(Value::as_str)
                    .unwrap_or("tgg couldn't download it");
                self.fail(msg);
            }
            "done" => {
                if v.get("fit").and_then(Value::as_str) == Some("as-installed") {
                    self.proc = None;
                    self.status.state = TGG_RESTART_NOT_NEEDED;
                } else {
                    match self.build_relaunch_plan(&v) {
                        Ok(plan) => {
                            self.proc = None;
                            return Some(plan);
                        }
                        Err(msg) => self.fail(msg),
                    }
                }
            }
            _ => {}
        }
        None
    }

    fn poll_step(&mut self) -> (TggSupportRestartStatus, Option<RelaunchPlan>) {
        while let Some(proc) = self.proc.as_ref() {
            match proc.try_recv() {
                Ok(ProcMsg::Line(s)) => {
                    if let Some(plan) = self.handle_line(&s) {
                        return (self.status, Some(plan));
                    }
                }
                Ok(ProcMsg::LineTooLong) => {
                    self.fail("tgg sent a line too long to read");
                    break;
                }
                Ok(ProcMsg::Eof) | Err(TryRecvError::Disconnected) => {
                    if self.status.state == TGG_RESTART_WORKING {
                        self.fail("tgg stopped before it was done");
                    } else {
                        self.proc = None;
                    }
                    break;
                }
                Err(TryRecvError::Empty) => break,
            }
        }
        (self.status, None)
    }
}

fn restart_engine() -> &'static Mutex<RestartEngine> {
    static ENGINE: OnceLock<Mutex<RestartEngine>> = OnceLock::new();
    ENGINE.get_or_init(|| Mutex::new(RestartEngine::default()))
}

fn apply_relaunch(
    plan: &RelaunchPlan,
    set_env: Option<TggRestartSetEnvFn>,
    relaunch: Option<TggRestartRelaunchFn>,
) {
    if let Some(set_fn) = set_env {
        for (k, v) in &plan.env_changes {
            let Ok(ck) = CString::new(k.as_str()) else {
                continue;
            };
            match v {
                Some(vs) => {
                    if let Ok(cv) = CString::new(vs.as_str()) {
                        unsafe { set_fn(ck.as_ptr(), cv.as_ptr()) };
                    }
                }
                None => unsafe { set_fn(ck.as_ptr(), std::ptr::null()) },
            }
        }
    }
    if let Some(relaunch_fn) = relaunch
        && let Ok(cexe) = CString::new(plan.exe.as_str())
    {
        unsafe { relaunch_fn(cexe.as_ptr()) };
    }
}

pub fn build_restart_back_plan(
    exe: &str,
    by: &str,
    then_arg: &str,
    saved: &str,
) -> RelaunchPlan {
    let mut env_changes = Vec::new();
    if !saved.is_empty() {
        for entry in saved.split(RETURN_ENV_SEP) {
            if entry.is_empty() {
                continue;
            }
            if let Some((k, v)) = entry.split_once('=') {
                env_changes.push((k.to_owned(), Some(v.to_owned())));
            } else {
                env_changes.push((entry.to_owned(), None));
            }
        }
    }
    env_changes.push(("TGG_RETURN_EXE".to_owned(), None));
    env_changes.push(("TGG_RETURN_BY".to_owned(), None));
    env_changes.push(("TGG_RETURN_THEN".to_owned(), None));
    env_changes.push(("TGG_RETURN_ENV".to_owned(), None));
    env_changes.push(("TGG_RESTARTED_BY".to_owned(), Some(by.to_owned())));
    env_changes.push(("TGG_RESTARTED_THEN".to_owned(), Some(then_arg.to_owned())));
    env_changes.push(("TGG_SKIP_INTRO".to_owned(), Some("1".to_owned())));
    RelaunchPlan {
        exe: exe.to_owned(),
        env_changes,
    }
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn tgg_support_restart_with(
    mod_id: *const c_char,
    source: *const c_char,
    then_arg: *const c_char,
) -> i32 {
    let (Some(m), Some(s)) = (unsafe { cstr_to_opt(mod_id) }, unsafe { cstr_to_opt(source) })
    else {
        return -1;
    };
    let t = unsafe { cstr_to_opt(then_arg) }.unwrap_or_default();
    restart_engine()
        .lock()
        .unwrap_or_else(|e| e.into_inner())
        .start_with(&m, &s, &t)
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn tgg_support_restart_poll(
    status: *mut TggSupportRestartStatus,
    set_env: Option<TggRestartSetEnvFn>,
    relaunch: Option<TggRestartRelaunchFn>,
) {
    let (mut st, plan) = restart_engine()
        .lock()
        .unwrap_or_else(|e| e.into_inner())
        .poll_step();

    if let Some(plan) = plan {
        apply_relaunch(&plan, set_env, relaunch);
        // Only reached if relaunch failed to replace this process.
        let mut guard = restart_engine().lock().unwrap_or_else(|e| e.into_inner());
        guard.fail("couldn't start the game tgg prepared");
        st = guard.status;
    }

    if !status.is_null() {
        unsafe { *status = st };
    }
}

#[unsafe(no_mangle)]
pub extern "C" fn tgg_support_restart_trust(yes: i32, remember: i32) -> i32 {
    restart_engine()
        .lock()
        .unwrap_or_else(|e| e.into_inner())
        .trust(yes != 0, remember != 0)
}

#[unsafe(no_mangle)]
pub extern "C" fn tgg_support_restart_cancel() {
    restart_engine()
        .lock()
        .unwrap_or_else(|e| e.into_inner())
        .cancel();
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn tgg_support_restart_back(
    set_env: Option<TggRestartSetEnvFn>,
    relaunch: Option<TggRestartRelaunchFn>,
) -> i32 {
    let Ok(exe) = env::var("TGG_RETURN_EXE") else {
        return -1;
    };
    if exe.is_empty() {
        return -1;
    }
    let by = env::var("TGG_RETURN_BY").unwrap_or_default();
    let then_arg = env::var("TGG_RETURN_THEN").unwrap_or_default();
    let saved = env::var("TGG_RETURN_ENV").unwrap_or_default();
    let plan = build_restart_back_plan(&exe, &by, &then_arg, &saved);
    apply_relaunch(&plan, set_env, relaunch);
    -1
}

#[cfg(test)]
mod tests {
    use super::*;
    use std::ffi::CStr;

    fn buf_str(buf: &[c_char]) -> String {
        unsafe { CStr::from_ptr(buf.as_ptr()) }
            .to_string_lossy()
            .into_owned()
    }

    #[test]
    fn account_events_decode_utf8_and_validate_ticket_len() {
        let mut eng = AccountEngine::default();
        eng.status.state = TGG_ACCOUNT_WORKING;

        eng.handle_line(r#"{"event":"signin","code":"ABCD-EFGH","url":"https://textures.gg/link"}"#);
        assert_eq!(eng.status.state, TGG_ACCOUNT_SIGN_IN);
        assert_eq!(buf_str(&eng.status.code), "ABCD-EFGH");
        assert_eq!(buf_str(&eng.status.url), "https://textures.gg/link");

        // Non-ASCII UTF-8 via \u escapes must NOT turn into '?'
        eng.handle_line(r#"{"event":"ticket","ticket":"tok_123","name":"Caf\u00e9\u2605"}"#);
        assert_eq!(eng.status.state, TGG_ACCOUNT_DONE);
        assert_eq!(buf_str(&eng.status.ticket), "tok_123");
        assert_eq!(buf_str(&eng.status.name), "Café★");

        // Oversized ticket is rejected cleanly
        let huge = "a".repeat(600);
        eng.handle_line(&format!(r#"{{"event":"ticket","ticket":"{huge}","name":"x"}}"#));
        assert_eq!(eng.status.state, TGG_ACCOUNT_FAILED);
    }

    #[test]
    fn restart_events_parse_progress_trust_and_relaunch_back() {
        let mut eng = RestartEngine::default();
        eng.mod_id = "tgg.replay".to_owned();
        eng.source = "/tmp/game.slp".to_owned();
        eng.then_arg = "browser".to_owned();
        eng.status.state = TGG_RESTART_WORKING;

        eng.handle_line(
            r#"{"event":"progress","step":2,"steps":5,"bytes":1024,"total":4096,"label":"Downloading Café"}"#,
        );
        assert_eq!(eng.status.step, 2);
        assert_eq!(eng.status.steps, 5);
        assert_eq!(eng.status.bytes, 1024.0);
        assert_eq!(eng.status.total, 4096.0);
        assert_eq!(buf_str(&eng.status.label), "Downloading Café");

        eng.handle_line(
            r#"{"event":"needs-trust","publishers":[{"name":"Alice","id":"acc_1"},{"name":"Bob"}]}"#,
        );
        assert_eq!(eng.status.state, TGG_RESTART_NEEDS_TRUST);
        assert_eq!(buf_str(&eng.status.trust), "Alice, Bob");
        assert_eq!(eng.trust_ids, vec!["acc_1", "Bob"]);

        // as-installed done does not relaunch
        let plan_none = eng.handle_line(r#"{"event":"done","fit":"as-installed"}"#);
        assert!(plan_none.is_none());
        assert_eq!(eng.status.state, TGG_RESTART_NOT_NEEDED);

        // restart_back restores saved env variables properly
        let back = build_restart_back_plan(
            "/usr/bin/tgg-melee",
            "tgg.replay",
            "browser",
            "TGG_MODS_DIR=/orig/mods\x1eTGG_SKIP_INTRO",
        );
        assert_eq!(back.exe, "/usr/bin/tgg-melee");
        assert!(back
            .env_changes
            .contains(&("TGG_MODS_DIR".to_owned(), Some("/orig/mods".to_owned()))));
        assert!(back.env_changes.contains(&("TGG_SKIP_INTRO".to_owned(), None)));
        assert!(back
            .env_changes
            .contains(&("TGG_RESTARTED_BY".to_owned(), Some("tgg.replay".to_owned()))));
        assert!(back
            .env_changes
            .contains(&("TGG_RESTARTED_THEN".to_owned(), Some("browser".to_owned()))));
    }

    #[cfg(unix)]
    #[test]
    fn line_proc_streams_lines_and_handles_trailing_eof_and_overflow() {
        let sh = PathBuf::from("/bin/sh");
        let args = vec![
            "-c".to_owned(),
            "printf '{\"event\":\"signin\",\"code\":\"A\"}\\r\\n{\"event\":\"eof-no-nl\"}'".to_owned(),
        ];
        let proc = LineProc::spawn(&sh, &args, 1024).unwrap();
        let mut lines = Vec::new();
        let mut got_eof = false;
        for _ in 0..200 {
            match proc.try_recv() {
                Ok(ProcMsg::Line(l)) => lines.push(l),
                Ok(ProcMsg::Eof) => {
                    got_eof = true;
                    break;
                }
                Ok(ProcMsg::LineTooLong) => panic!("unexpected line too long"),
                Err(TryRecvError::Empty) => thread::sleep(std::time::Duration::from_millis(5)),
                Err(TryRecvError::Disconnected) => break,
            }
        }
        assert!(got_eof);
        assert_eq!(
            lines,
            vec![
                r#"{"event":"signin","code":"A"}"#,
                r#"{"event":"eof-no-nl"}"#,
            ]
        );

        // Overlong line triggers LineTooLong cleanly
        let args_long = vec!["-c".to_owned(), "printf '0123456789abcdef'".to_owned()];
        let proc2 = LineProc::spawn(&sh, &args_long, 8).unwrap();
        let mut saw_too_long = false;
        for _ in 0..200 {
            match proc2.try_recv() {
                Ok(ProcMsg::LineTooLong) => {
                    saw_too_long = true;
                    break;
                }
                Err(TryRecvError::Empty) => thread::sleep(std::time::Duration::from_millis(5)),
                _ => break,
            }
        }
        assert!(saw_too_long);
    }
}
