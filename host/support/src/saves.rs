// SPDX-License-Identifier: GPL-3.0-or-later
//! Content saves JSON load/save (`host/saves.c`), preserving records for
//! fighters from uninstalled mods.

use std::{
    collections::BTreeMap,
    ffi::{CString, c_char, c_void},
    fmt, fs,
    path::Path,
    slice,
    sync::{Mutex, OnceLock},
};

use serde::de::{self, DeserializeSeed, MapAccess, SeqAccess, Visitor};
use serde_json::{Map, Value};

use crate::{cstr_to_opt, write_file_atomic};

pub const STAT_COUNT: usize = 19;
const NAMETAG_COUNT: usize = 120;
const MAX_SKIP_DEPTH: usize = 512;

/// Canonical order matching `stat_fields[]` in `host/saves.c`.
pub const STAT_NAMES: [&str; STAT_COUNT] = [
    "sd_count",
    "attacks_hit",
    "attacks_total",
    "damage_dealt",
    "damage_taken",
    "damage_recovered",
    "peak_damage",
    "match_count",
    "victories",
    "losses",
    "play_time",
    "total_player_count",
    "walk_distance",
    "run_distance",
    "fall_distance",
    "peak_height",
    "coins_collected",
    "coins_swiped",
    "coins_lost",
];

#[repr(C)]
pub struct TggSavesFighter {
    pub id: *const c_char,
    pub played: i32,
    pub stats: [i64; STAT_COUNT],
    pub play_time: *const u32,
    pub play_time_count: usize,
}

#[repr(C)]
pub struct TggSavesKo {
    pub killer: *const c_char,
    pub victim: *const c_char,
    pub count: u32,
}

pub type TggSavesFighterCb = unsafe extern "C" fn(
    user: *mut c_void,
    id: *const c_char,
    played: i32,
    stats: *const i64,
    play_time: *const u32,
    play_time_count: usize,
) -> i32;

pub type TggSavesKoCb = unsafe extern "C" fn(
    user: *mut c_void,
    killer: *const c_char,
    victim: *const c_char,
    count: u32,
) -> i32;

#[derive(Debug, Default)]
struct KeptState {
    fighters: BTreeMap<String, Value>,
    kos: BTreeMap<String, BTreeMap<String, u32>>,
}

fn kept_store() -> &'static Mutex<KeptState> {
    static STORE: OnceLock<Mutex<KeptState>> = OnceLock::new();
    STORE.get_or_init(|| Mutex::new(KeptState::default()))
}

/// Depth-bounded ignored value so deeply nested unknown keys (e.g., 200 levels
/// in `saves_clean.c`) skip cleanly while pathological nesting (>512) fails
/// without overflowing the stack.
struct BoundedSkip(usize);

impl<'de> DeserializeSeed<'de> for BoundedSkip {
    type Value = ();

    fn deserialize<D: de::Deserializer<'de>>(self, deserializer: D) -> Result<(), D::Error> {
        if self.0 > MAX_SKIP_DEPTH {
            return Err(de::Error::custom("nesting depth limit exceeded"));
        }
        deserializer.deserialize_any(self)
    }
}

impl<'de> Visitor<'de> for BoundedSkip {
    type Value = ();

    fn expecting(&self, f: &mut fmt::Formatter<'_>) -> fmt::Result {
        f.write_str("any JSON value")
    }

    fn visit_bool<E>(self, _: bool) -> Result<(), E> {
        Ok(())
    }
    fn visit_i64<E>(self, _: i64) -> Result<(), E> {
        Ok(())
    }
    fn visit_u64<E>(self, _: u64) -> Result<(), E> {
        Ok(())
    }
    fn visit_f64<E>(self, _: f64) -> Result<(), E> {
        Ok(())
    }
    fn visit_str<E>(self, _: &str) -> Result<(), E> {
        Ok(())
    }
    fn visit_unit<E>(self) -> Result<(), E> {
        Ok(())
    }
    fn visit_none<E>(self) -> Result<(), E> {
        Ok(())
    }

    fn visit_seq<A: SeqAccess<'de>>(self, mut seq: A) -> Result<(), A::Error> {
        while seq.next_element_seed(BoundedSkip(self.0 + 1))?.is_some() {}
        Ok(())
    }

    fn visit_map<A: MapAccess<'de>>(self, mut map: A) -> Result<(), A::Error> {
        while let Some(()) = map.next_key_seed(BoundedSkip(self.0 + 1))? {
            map.next_value_seed(BoundedSkip(self.0 + 1))?;
        }
        Ok(())
    }
}

/// Depth-bounded `serde_json::Value` seed for fighter entries (which are only
/// a few levels deep, capped at `MAX_SKIP_DEPTH` for safety).
struct BoundedValue(usize);

impl<'de> DeserializeSeed<'de> for BoundedValue {
    type Value = Value;

    fn deserialize<D: de::Deserializer<'de>>(self, deserializer: D) -> Result<Value, D::Error> {
        if self.0 > MAX_SKIP_DEPTH {
            return Err(de::Error::custom("nesting depth limit exceeded"));
        }
        deserializer.deserialize_any(self)
    }
}

impl<'de> Visitor<'de> for BoundedValue {
    type Value = Value;

    fn expecting(&self, f: &mut fmt::Formatter<'_>) -> fmt::Result {
        f.write_str("any JSON value")
    }

    fn visit_bool<E>(self, v: bool) -> Result<Value, E> {
        Ok(Value::Bool(v))
    }
    fn visit_i64<E>(self, v: i64) -> Result<Value, E> {
        Ok(Value::from(v))
    }
    fn visit_u64<E>(self, v: u64) -> Result<Value, E> {
        Ok(Value::from(v))
    }
    fn visit_f64<E>(self, v: f64) -> Result<Value, E> {
        Ok(Value::from(v))
    }
    fn visit_str<E>(self, v: &str) -> Result<Value, E> {
        Ok(Value::String(v.to_owned()))
    }
    fn visit_string<E>(self, v: String) -> Result<Value, E> {
        Ok(Value::String(v))
    }
    fn visit_unit<E>(self) -> Result<Value, E> {
        Ok(Value::Null)
    }
    fn visit_none<E>(self) -> Result<Value, E> {
        Ok(Value::Null)
    }

    fn visit_seq<A: SeqAccess<'de>>(self, mut seq: A) -> Result<Value, A::Error> {
        let mut out = Vec::new();
        while let Some(v) = seq.next_element_seed(BoundedValue(self.0 + 1))? {
            out.push(v);
        }
        Ok(Value::Array(out))
    }

    fn visit_map<A: MapAccess<'de>>(self, mut map: A) -> Result<Value, A::Error> {
        let mut out = Map::new();
        while let Some(k) = map.next_key::<String>()? {
            let v = map.next_value_seed(BoundedValue(self.0 + 1))?;
            out.insert(k, v);
        }
        Ok(Value::Object(out))
    }
}

#[derive(Debug, Default)]
pub struct ParsedSaves {
    pub fighters: Vec<(String, Value)>,
    pub kos: Vec<(String, String, u32)>,
}

struct TopLevelSeed<'a>(&'a mut ParsedSaves);

impl<'de> DeserializeSeed<'de> for TopLevelSeed<'_> {
    type Value = ();

    fn deserialize<D: de::Deserializer<'de>>(self, deserializer: D) -> Result<(), D::Error> {
        deserializer.deserialize_map(self)
    }
}

impl<'de> Visitor<'de> for TopLevelSeed<'_> {
    type Value = ();

    fn expecting(&self, f: &mut fmt::Formatter<'_>) -> fmt::Result {
        f.write_str("content-saves top-level JSON object")
    }

    fn visit_map<A: MapAccess<'de>>(self, mut map: A) -> Result<(), A::Error> {
        while let Some(key) = map.next_key::<String>()? {
            if key == "fighters" {
                map.next_value_seed(FightersMapSeed(&mut self.0.fighters))?;
            } else if key == "kos" {
                map.next_value_seed(KosMapSeed(&mut self.0.kos))?;
            } else {
                map.next_value_seed(BoundedSkip(1))?;
            }
        }
        Ok(())
    }
}

struct FightersMapSeed<'a>(&'a mut Vec<(String, Value)>);

impl<'de> DeserializeSeed<'de> for FightersMapSeed<'_> {
    type Value = ();

    fn deserialize<D: de::Deserializer<'de>>(self, deserializer: D) -> Result<(), D::Error> {
        deserializer.deserialize_map(self)
    }
}

impl<'de> Visitor<'de> for FightersMapSeed<'_> {
    type Value = ();

    fn expecting(&self, f: &mut fmt::Formatter<'_>) -> fmt::Result {
        f.write_str("fighters object")
    }

    fn visit_map<A: MapAccess<'de>>(self, mut map: A) -> Result<(), A::Error> {
        while let Some(id) = map.next_key::<String>()? {
            let val = map.next_value_seed(BoundedValue(1))?;
            self.0.push((id, val));
        }
        Ok(())
    }
}

struct KosMapSeed<'a>(&'a mut Vec<(String, String, u32)>);

impl<'de> DeserializeSeed<'de> for KosMapSeed<'_> {
    type Value = ();

    fn deserialize<D: de::Deserializer<'de>>(self, deserializer: D) -> Result<(), D::Error> {
        deserializer.deserialize_map(self)
    }
}

impl<'de> Visitor<'de> for KosMapSeed<'_> {
    type Value = ();

    fn expecting(&self, f: &mut fmt::Formatter<'_>) -> fmt::Result {
        f.write_str("kos object")
    }

    fn visit_map<A: MapAccess<'de>>(self, mut map: A) -> Result<(), A::Error> {
        while let Some(killer) = map.next_key::<String>()? {
            let victims: BTreeMap<String, Value> = map.next_value()?;
            for (victim, count_val) in victims {
                let count = value_to_u32(&count_val);
                self.0.push((killer.clone(), victim, count));
            }
        }
        Ok(())
    }
}

fn value_to_i64(v: &Value) -> i64 {
    if let Some(n) = v.as_i64() {
        n
    } else if let Some(n) = v.as_u64() {
        n as i64
    } else {
        0
    }
}

fn value_to_u32(v: &Value) -> u32 {
    if let Some(n) = v.as_u64() {
        n.min(u32::MAX as u64) as u32
    } else if let Some(n) = v.as_i64() {
        if n < 0 { 0 } else { n.min(u32::MAX as i64) as u32 }
    } else {
        0
    }
}

pub fn parse_saves_json(text: &str) -> (ParsedSaves, Option<serde_json::Error>) {
    let mut parsed = ParsedSaves::default();
    let mut de = serde_json::Deserializer::from_str(text);
    de.disable_recursion_limit();
    let err = TopLevelSeed(&mut parsed).deserialize(&mut de).err();
    (parsed, err)
}

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct DecodedFighter {
    pub played: bool,
    pub stats: [i64; STAT_COUNT],
    pub play_time: Vec<u32>,
}

pub fn decode_fighter_value(val: &Value) -> DecodedFighter {
    let mut out = DecodedFighter {
        played: false,
        stats: [0; STAT_COUNT],
        play_time: vec![0u32; NAMETAG_COUNT],
    };
    let Some(obj) = val.as_object() else {
        return out;
    };
    if let Some(played) = obj.get("played").and_then(Value::as_bool) {
        out.played = played;
    }
    if let Some(stats_obj) = obj.get("stats").and_then(Value::as_object) {
        for (idx, &name) in STAT_NAMES.iter().enumerate() {
            if let Some(v) = stats_obj.get(name) {
                out.stats[idx] = value_to_i64(v);
            }
        }
    }
    if let Some(pt_obj) = obj.get("play_time").and_then(Value::as_object) {
        for (k, v) in pt_obj {
            if let Ok(tag) = k.parse::<usize>()
                && tag < NAMETAG_COUNT
            {
                out.play_time[tag] = value_to_u32(v);
            }
        }
    }
    out
}

pub fn build_fighter_json(played: bool, stats: &[i64; STAT_COUNT], play_time: &[u32]) -> Value {
    let mut stats_map = Map::new();
    for (idx, &name) in STAT_NAMES.iter().enumerate() {
        stats_map.insert(name.to_owned(), Value::from(stats[idx]));
    }
    let mut pt_map = Map::new();
    for (tag, &secs) in play_time.iter().enumerate() {
        if secs != 0 {
            pt_map.insert(tag.to_string(), Value::from(secs));
        }
    }
    let mut obj = Map::new();
    obj.insert("played".to_owned(), Value::Bool(played));
    obj.insert("stats".to_owned(), Value::Object(stats_map));
    obj.insert("play_time".to_owned(), Value::Object(pt_map));
    Value::Object(obj)
}

pub fn serialize_saves_json(
    active_fighters: &[(String, bool, [i64; STAT_COUNT], Vec<u32>)],
    active_kos: &[(String, String, u32)],
    kept_fighters: &BTreeMap<String, Value>,
    kept_kos: &BTreeMap<String, BTreeMap<String, u32>>,
) -> String {
    let mut fighters_map = Map::new();
    for (id, played, stats, play_time) in active_fighters {
        fighters_map.insert(id.clone(), build_fighter_json(*played, stats, play_time));
    }
    for (id, val) in kept_fighters {
        fighters_map.entry(id.clone()).or_insert_with(|| val.clone());
    }

    let mut kos_grouped: BTreeMap<String, BTreeMap<String, u32>> = BTreeMap::new();
    for (killer, victim, count) in active_kos {
        if *count != 0 {
            kos_grouped
                .entry(killer.clone())
                .or_default()
                .insert(victim.clone(), *count);
        }
    }
    for (killer, victims) in kept_kos {
        let row = kos_grouped.entry(killer.clone()).or_default();
        for (victim, count) in victims {
            if *count != 0 {
                row.entry(victim.clone()).or_insert(*count);
            }
        }
    }

    let mut kos_map = Map::new();
    for (killer, victims) in kos_grouped {
        if victims.is_empty() {
            continue;
        }
        let mut vmap = Map::new();
        for (victim, count) in victims {
            vmap.insert(victim, Value::from(count));
        }
        kos_map.insert(killer, Value::Object(vmap));
    }

    let mut root = Map::new();
    root.insert("fighters".to_owned(), Value::Object(fighters_map));
    root.insert("kos".to_owned(), Value::Object(kos_map));
    let mut out = serde_json::to_string_pretty(&Value::Object(root)).unwrap_or_else(|_| "{}".into());
    out.push('\n');
    out
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn tgg_support_saves_load(
    path: *const c_char,
    on_fighter: Option<TggSavesFighterCb>,
    on_ko: Option<TggSavesKoCb>,
    user: *mut c_void,
) -> bool {
    let Some(path_str) = (unsafe { cstr_to_opt(path) }) else {
        return false;
    };
    if path_str.is_empty() {
        return false;
    }
    let text = match fs::read_to_string(&path_str) {
        Ok(t) => t,
        Err(e) if e.kind() == std::io::ErrorKind::NotFound => return true,
        Err(_) => {
            eprintln!("content saves: can't read {path_str}");
            return false;
        }
    };

    let (parsed, err) = parse_saves_json(&text);
    if let Some(e) = &err {
        eprintln!("content saves: {path_str} doesn't read as records: {e}");
    }

    let mut kept = KeptState::default();

    for (id, val) in parsed.fighters {
        let decoded = decode_fighter_value(&val);
        let accepted = if let Some(cb) = on_fighter
            && let Ok(cid) = CString::new(id.as_str())
        {
            unsafe {
                cb(
                    user,
                    cid.as_ptr(),
                    i32::from(decoded.played),
                    decoded.stats.as_ptr(),
                    decoded.play_time.as_ptr(),
                    decoded.play_time.len(),
                ) != 0
            }
        } else {
            false
        };
        if !accepted {
            kept.fighters.insert(id, val);
        }
    }

    for (killer, victim, count) in parsed.kos {
        let accepted = if let Some(cb) = on_ko
            && let (Ok(ck), Ok(cv)) = (CString::new(killer.as_str()), CString::new(victim.as_str()))
        {
            unsafe { cb(user, ck.as_ptr(), cv.as_ptr(), count) != 0 }
        } else {
            false
        };
        if !accepted {
            kept.kos.entry(killer).or_default().insert(victim, count);
        }
    }

    *kept_store().lock().unwrap_or_else(|e| e.into_inner()) = kept;
    err.is_none()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn tgg_support_saves_write(
    path: *const c_char,
    fighters: *const TggSavesFighter,
    fighter_count: usize,
    kos: *const TggSavesKo,
    ko_count: usize,
) -> bool {
    let Some(path_str) = (unsafe { cstr_to_opt(path) }) else {
        return false;
    };
    if path_str.is_empty() {
        return false;
    }

    let mut active_fighters = Vec::new();
    if fighter_count > 0 && !fighters.is_null() {
        let slice_f = unsafe { slice::from_raw_parts(fighters, fighter_count) };
        for f in slice_f {
            let Some(id) = (unsafe { cstr_to_opt(f.id) }) else {
                continue;
            };
            let pt = if f.play_time_count > 0 && !f.play_time.is_null() {
                unsafe { slice::from_raw_parts(f.play_time, f.play_time_count) }.to_vec()
            } else {
                Vec::new()
            };
            active_fighters.push((id, f.played != 0, f.stats, pt));
        }
    }

    let mut active_kos = Vec::new();
    if ko_count > 0 && !kos.is_null() {
        let slice_k = unsafe { slice::from_raw_parts(kos, ko_count) };
        for k in slice_k {
            let (Some(killer), Some(victim)) =
                (unsafe { cstr_to_opt(k.killer) }, unsafe { cstr_to_opt(k.victim) })
            else {
                continue;
            };
            active_kos.push((killer, victim, k.count));
        }
    }

    let json = {
        let kept = kept_store().lock().unwrap_or_else(|e| e.into_inner());
        serialize_saves_json(&active_fighters, &active_kos, &kept.fighters, &kept.kos)
    };

    if write_file_atomic(Path::new(&path_str), json.as_bytes()).is_err() {
        eprintln!("content saves: can't write {path_str}");
        return false;
    }
    true
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn roundtrip_signed_stats_utf8_and_kept_fighters() {
        let input = r#"{
            "fighters": {
                "test.mod/added-fighter": {
                    "played": true,
                    "stats": {
                        "sd_count": 7,
                        "attacks_hit": 1234,
                        "damage_dealt": -42,
                        "walk_distance": -9999,
                        "coins_lost": -5
                    },
                    "play_time": { "0": 321, "999": 42 }
                },
                "removed.mod/café-fighter": {
                    "played": true,
                    "stats": { "victories": 12 },
                    "custom_meta": "keep-me-日本語"
                }
            },
            "kos": {
                "test.mod/added-fighter": { "melee/mario": 4 },
                "removed.mod/café-fighter": { "melee/fox": 9 }
            }
        }"#;

        let (parsed, err) = parse_saves_json(input);
        assert!(err.is_none());
        assert_eq!(parsed.fighters.len(), 2);
        assert_eq!(parsed.kos.len(), 2);

        let decoded = decode_fighter_value(&parsed.fighters[0].1);
        assert!(decoded.played);
        assert_eq!(decoded.stats[0], 7); // sd_count
        assert_eq!(decoded.stats[1], 1234); // attacks_hit
        assert_eq!(decoded.stats[3], -42); // damage_dealt
        assert_eq!(decoded.stats[12], -9999); // walk_distance
        assert_eq!(decoded.stats[18], -5); // coins_lost
        assert_eq!(decoded.play_time[0], 321);

        let mut kept_f = BTreeMap::new();
        kept_f.insert(parsed.fighters[1].0.clone(), parsed.fighters[1].1.clone());
        let mut kept_k: BTreeMap<String, BTreeMap<String, u32>> = BTreeMap::new();
        kept_k
            .entry("removed.mod/café-fighter".to_owned())
            .or_default()
            .insert("melee/fox".to_owned(), 9);

        let out = serialize_saves_json(
            &[(
                "test.mod/added-fighter".to_owned(),
                decoded.played,
                decoded.stats,
                decoded.play_time,
            )],
            &[("test.mod/added-fighter".to_owned(), "melee/mario".to_owned(), 4)],
            &kept_f,
            &kept_k,
        );
        assert!(out.contains("\"damage_dealt\": -42"));
        assert!(out.contains("\"walk_distance\": -9999"));
        assert!(out.contains("\"coins_lost\": -5"));
        assert!(out.contains("café-fighter"));
        assert!(out.contains("keep-me-日本語"));

        // Re-parse the serialized output cleanly.
        let (reparsed, err2) = parse_saves_json(&out);
        assert!(err2.is_none());
        assert_eq!(reparsed.fighters.len(), 2);
        assert_eq!(reparsed.kos.len(), 2);
    }

    #[test]
    fn deep_unknown_field_200_levels_and_depth_cap_600() {
        let mut json_200 = String::from(
            r#"{"fighters":{"a/b":{"played":true,"stats":{"sd_count":3}}},"deep":"#,
        );
        for _ in 0..200 {
            json_200.push('[');
        }
        json_200.push('1');
        for _ in 0..200 {
            json_200.push(']');
        }
        json_200.push('}');
        let (parsed, err) = parse_saves_json(&json_200);
        assert!(err.is_none());
        assert_eq!(parsed.fighters.len(), 1);

        let mut json_600 = String::from(
            r#"{"fighters":{"a/b":{"played":true,"stats":{"sd_count":5}}},"deep":"#,
        );
        for _ in 0..600 {
            json_600.push('[');
        }
        json_600.push('1');
        for _ in 0..600 {
            json_600.push(']');
        }
        json_600.push('}');
        let (parsed_deep, err_deep) = parse_saves_json(&json_600);
        assert!(err_deep.is_some());
        // Already-visited fighters before the deep field are still preserved!
        assert_eq!(parsed_deep.fighters.len(), 1);
    }
}
