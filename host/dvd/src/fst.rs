// SPDX-License-Identifier: GPL-3.0-or-later
//! GameCube FST tree with case-insensitive lookup and runtime file overlays.

use std::collections::HashMap;
use std::ffi::CString;
use std::path::PathBuf;

use nod::disc::fst::{Fst, Node};

/// Flattened FST entry matching Dolphin's DFS directory/file table layout.
pub struct FstEntry {
    pub is_dir: bool,
    pub parent: usize,
    /// For directories: exclusive end index of subtree in `entries`.
    /// For files: file size in bytes.
    pub next_or_length: u32,
    pub name: CString,
    /// Public EntryNum returned by DVDConvertPathToEntrynum / DVDReadDir.
    pub entry_num: i32,
    /// Base disc FST node index (for non-overlay disc files).
    pub disc_node: Option<Node>,
    /// Host path when served from an overlay.
    pub overlay_path: Option<PathBuf>,
}

/// Overlay specification supplied by the host.
#[derive(Clone)]
pub struct OverlaySpec {
    pub disc_path: String,
    pub host_path: PathBuf,
    pub size: u32,
}

/// Base disc FST parsed once on `tgg_dvd_open`.
#[derive(Clone)]
struct TreeNode {
    name: String,
    is_dir: bool,
    entry_num: i32,
    size: u32,
    disc_node: Option<Node>,
    overlay_path: Option<PathBuf>,
    children: Vec<TreeNode>,
}

pub struct FstState {
    base_root: TreeNode,
    /// Stable EntryNum assignments for overlay-added paths (lowercased canonical path -> entry_num).
    overlay_entry_nums: HashMap<String, i32>,
    next_entry_num: i32,
    /// Flattened DFS entries (index 0 is root "/").
    pub entries: Vec<FstEntry>,
    /// Public EntryNum -> index in `entries` (None if removed by an overlay update).
    pub entry_num_to_index: Vec<Option<usize>>,
    /// Current working directory index in `entries`.
    pub current_dir: usize,
    pub current_path: String,
}

impl FstState {
    pub fn from_raw_fst(raw_fst: &[u8]) -> Result<Self, String> {
        let fst = Fst::new(raw_fst).map_err(|e| e.to_string())?;
        if fst.nodes.is_empty() {
            return Err("empty FST".into());
        }
        let total = fst.nodes.len();
        let (base_root, _) = parse_dir(&fst, 0, total)?;
        let mut state = Self {
            base_root,
            overlay_entry_nums: HashMap::new(),
            next_entry_num: total as i32,
            entries: Vec::new(),
            entry_num_to_index: Vec::new(),
            current_dir: 0,
            current_path: "/".to_string(),
        };
        state.rebuild(&[]);
        Ok(state)
    }

    pub fn rebuild(&mut self, overlays: &[OverlaySpec]) {
        let mut root = self.base_root.clone();
        for spec in overlays {
            apply_overlay(
                &mut root,
                spec,
                &mut self.overlay_entry_nums,
                &mut self.next_entry_num,
            );
        }

        let mut entries = Vec::new();
        flatten(&root, 0, &mut entries);

        let mut max_entry_num = self.next_entry_num.max(0) as usize;
        for e in &entries {
            if e.entry_num >= 0 && (e.entry_num as usize) >= max_entry_num {
                max_entry_num = e.entry_num as usize + 1;
            }
        }
        let mut map = vec![None; max_entry_num];
        for (idx, e) in entries.iter().enumerate() {
            if e.entry_num >= 0 {
                map[e.entry_num as usize] = Some(idx);
            }
        }

        self.entries = entries;
        self.entry_num_to_index = map;

        // Re-resolve current_dir by path so DVDChangeDir survives overlay rebuilds.
        let path = self.current_path.clone();
        if let Some(entry_num) = self.path_to_entrynum(&path) {
            if let Some(idx) = self.entry_num_to_index.get(entry_num as usize).copied().flatten() {
                if self.entries[idx].is_dir {
                    self.current_dir = idx;
                    return;
                }
            }
        }
        self.current_dir = 0;
        self.current_path = "/".to_string();
    }

    pub fn entry_by_num(&self, entry_num: i32) -> Option<(usize, &FstEntry)> {
        if entry_num < 0 {
            return None;
        }
        let idx = self.entry_num_to_index.get(entry_num as usize).copied().flatten()?;
        let entry = self.entries.get(idx)?;
        Some((idx, entry))
    }

    pub fn path_to_entrynum(&self, path: &str) -> Option<i32> {
        if self.entries.is_empty() {
            return None;
        }
        let mut cur = if path.starts_with('/') { 0 } else { self.current_dir };
        for comp in path.split('/').filter(|s| !s.is_empty()) {
            if !self.entries.get(cur).is_some_and(|e| e.is_dir) {
                return None;
            }
            if comp == "." {
                continue;
            }
            if comp == ".." {
                cur = self.entries[cur].parent;
                continue;
            }
            cur = self.find_in_dir(cur, comp)?;
        }
        Some(self.entries[cur].entry_num)
    }

    pub fn build_path(&self, index: usize) -> String {
        if index == 0 || index >= self.entries.len() {
            return "/".to_string();
        }
        let is_dir = self.entries[index].is_dir;
        let mut parts = Vec::new();
        let mut cur = index;
        while cur > 0 && cur < self.entries.len() {
            parts.push(self.entries[cur].name.to_string_lossy().into_owned());
            let parent = self.entries[cur].parent;
            if parent == cur {
                break;
            }
            cur = parent;
        }
        let mut out = String::from("/");
        for (i, part) in parts.iter().rev().enumerate() {
            if i > 0 {
                out.push('/');
            }
            out.push_str(part);
        }
        if is_dir {
            out.push('/');
        }
        out
    }

    fn find_in_dir(&self, dir_idx: usize, name: &str) -> Option<usize> {
        let dir = self.entries.get(dir_idx)?;
        if !dir.is_dir {
            return None;
        }
        let end = (dir.next_or_length as usize).min(self.entries.len());
        let mut i = dir_idx + 1;
        while i < end {
            let e = &self.entries[i];
            if e.name.to_str().is_ok_and(|n| n.eq_ignore_ascii_case(name)) {
                return Some(i);
            }
            if e.is_dir {
                let next = e.next_or_length as usize;
                i = if next > i { next } else { i + 1 };
            } else {
                i += 1;
            }
        }
        None
    }
}

fn parse_dir(fst: &Fst<'_>, dir_idx: usize, limit: usize) -> Result<(TreeNode, usize), String> {
    let node = fst.nodes[dir_idx];
    let name = if dir_idx == 0 {
        String::new()
    } else {
        fst.get_name(node)?.into_owned()
    };
    let end = (node.length() as usize).min(limit);
    let mut children = Vec::new();
    let mut i = dir_idx + 1;
    while i < end {
        let child = fst.nodes[i];
        if child.is_dir() {
            let (sub, next_i) = parse_dir(fst, i, end)?;
            children.push(sub);
            i = if next_i > i { next_i } else { i + 1 };
        } else {
            let child_name = fst.get_name(child)?.into_owned();
            children.push(TreeNode {
                name: child_name,
                is_dir: false,
                entry_num: i as i32,
                size: child.length(),
                disc_node: Some(child),
                overlay_path: None,
                children: Vec::new(),
            });
            i += 1;
        }
    }
    Ok((
        TreeNode {
            name,
            is_dir: true,
            entry_num: dir_idx as i32,
            size: 0,
            disc_node: None,
            overlay_path: None,
            children,
        },
        end,
    ))
}

fn apply_overlay(
    root: &mut TreeNode,
    spec: &OverlaySpec,
    entry_nums: &mut HashMap<String, i32>,
    next_entry_num: &mut i32,
) {
    let comps: Vec<&str> = spec
        .disc_path
        .split('/')
        .filter(|s| !s.is_empty() && *s != ".")
        .collect();
    if comps.is_empty() || comps.iter().any(|c| *c == "..") {
        return;
    }

    let mut cur = root;
    let mut canonical = String::new();
    for &dir_name in &comps[..comps.len() - 1] {
        canonical.push('/');
        canonical.push_str(&dir_name.to_ascii_lowercase());
        if let Some(pos) = cur
            .children
            .iter()
            .position(|c| c.name.eq_ignore_ascii_case(dir_name))
        {
            if !cur.children[pos].is_dir {
                return; // conflict with existing file
            }
            cur = &mut cur.children[pos];
        } else {
            let entry_num = *entry_nums.entry(canonical.clone()).or_insert_with(|| {
                let n = *next_entry_num;
                *next_entry_num += 1;
                n
            });
            cur.children.push(TreeNode {
                name: dir_name.to_string(),
                is_dir: true,
                entry_num,
                size: 0,
                disc_node: None,
                overlay_path: None,
                children: Vec::new(),
            });
            cur = cur.children.last_mut().unwrap();
        }
    }

    let file_name = comps[comps.len() - 1];
    canonical.push('/');
    canonical.push_str(&file_name.to_ascii_lowercase());

    if let Some(pos) = cur
        .children
        .iter()
        .position(|c| c.name.eq_ignore_ascii_case(file_name))
    {
        if cur.children[pos].is_dir {
            return; // conflict with existing directory
        }
        cur.children[pos].size = spec.size;
        cur.children[pos].disc_node = None;
        cur.children[pos].overlay_path = Some(spec.host_path.clone());
    } else {
        let entry_num = *entry_nums.entry(canonical).or_insert_with(|| {
            let n = *next_entry_num;
            *next_entry_num += 1;
            n
        });
        cur.children.push(TreeNode {
            name: file_name.to_string(),
            is_dir: false,
            entry_num,
            size: spec.size,
            disc_node: None,
            overlay_path: Some(spec.host_path.clone()),
            children: Vec::new(),
        });
    }
}

fn flatten(node: &TreeNode, parent_idx: usize, out: &mut Vec<FstEntry>) {
    let my_idx = out.len();
    let cname = CString::new(node.name.as_str()).unwrap_or_default();
    out.push(FstEntry {
        is_dir: node.is_dir,
        parent: parent_idx,
        next_or_length: if node.is_dir { 0 } else { node.size },
        name: cname,
        entry_num: node.entry_num,
        disc_node: node.disc_node,
        overlay_path: node.overlay_path.clone(),
    });
    if node.is_dir {
        for child in &node.children {
            flatten(child, my_idx, out);
        }
        let end_idx = out.len() as u32;
        out[my_idx].next_or_length = end_idx;
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    fn encode_node(is_dir: bool, name_off: u32, offset: u32, length: u32) -> [u8; 12] {
        let mut b = [0u8; 12];
        b[0] = u8::from(is_dir);
        let nb = name_off.to_be_bytes();
        b[1..4].copy_from_slice(&nb[1..4]);
        b[4..8].copy_from_slice(&offset.to_be_bytes());
        b[8..12].copy_from_slice(&length.to_be_bytes());
        b
    }

    fn make_test_fst() -> Vec<u8> {
        let mut strings = Vec::new();
        let add_str = |s: &mut Vec<u8>, name: &str| -> u32 {
            let off = s.len() as u32;
            s.extend_from_slice(name.as_bytes());
            s.push(0);
            off
        };
        let n_file = add_str(&mut strings, "PlFxNr.dat");
        let n_dir = add_str(&mut strings, "audio");
        let n_sub = add_str(&mut strings, "bgm.hps");

        let nodes = [
            encode_node(true, 0, 0, 4),
            encode_node(false, n_file, 0x1000, 1024),
            encode_node(true, n_dir, 0, 4),
            encode_node(false, n_sub, 0x2000, 4096),
        ];
        let mut raw = Vec::new();
        for n in &nodes {
            raw.extend_from_slice(n);
        }
        raw.extend_from_slice(&strings);
        raw
    }

    #[test]
    fn overlay_preserves_base_and_assigns_stable_entrynums() {
        let raw = make_test_fst();
        let mut fst = FstState::from_raw_fst(&raw).unwrap();
        assert_eq!(fst.path_to_entrynum("/PlFxNr.dat"), Some(1));
        assert_eq!(fst.path_to_entrynum("/plfxnr.dat"), Some(1));
        assert_eq!(fst.path_to_entrynum("/audio/bgm.hps"), Some(3));

        // Replace existing file + add new file in new dir
        let overlays = vec![
            OverlaySpec {
                disc_path: "/plfxnr.dat".into(),
                host_path: PathBuf::from("/tmp/skin.dat"),
                size: 2048,
            },
            OverlaySpec {
                disc_path: "/mods/custom.dat".into(),
                host_path: PathBuf::from("/tmp/custom.dat"),
                size: 512,
            },
        ];
        fst.rebuild(&overlays);
        assert_eq!(fst.path_to_entrynum("/PlFxNr.dat"), Some(1));
        let (_, e1) = fst.entry_by_num(1).unwrap();
        assert_eq!(e1.next_or_length, 2048);
        assert_eq!(e1.overlay_path.as_deref(), Some(std::path::Path::new("/tmp/skin.dat")));

        let custom_num = fst.path_to_entrynum("/mods/custom.dat").unwrap();
        assert!(custom_num >= 4);

        // Rebuilding without custom.dat removes it, re-adding gets the same EntryNum
        fst.rebuild(&[]);
        assert_eq!(fst.path_to_entrynum("/mods/custom.dat"), None);
        assert_eq!(fst.entry_by_num(1).unwrap().1.next_or_length, 1024);

        fst.rebuild(&overlays);
        assert_eq!(fst.path_to_entrynum("/mods/custom.dat"), Some(custom_num));
    }
}
