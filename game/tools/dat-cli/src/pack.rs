//! The pack converted archives are read from, keyed by a hash of each
//! archive as it is on the disc, so an archive converts wherever it's
//! loaded from: a file, a packed animation file's slice, or a mod's file.
//!
//! Little-endian. A 32-byte header: "TGGP", the format version, the entry
//! count, the converter version, the fingerprint of the types and symbols
//! the archives were converted with (u64), and a reserved u64. Then per
//! entry, sorted by hash, the hash (u64), the original size (u32), a
//! reserved word, and the converted archive's offset and size in the pack
//! (u64 each); then the converted archives, each 32-byte aligned.

use std::collections::BTreeMap;

pub const FORMAT_VERSION: u32 = 2;

/// What the conversion does with the types and symbols. Bump it when a
/// change to the converter changes its output, so packs made before it are
/// made again.
pub const CONVERTER_VERSION: u32 = 2;

const HEADER_SIZE: usize = 32;
const ENTRY_SIZE: usize = 32;

/// 64-bit FNV-1a.
pub fn hash(bytes: &[u8]) -> u64 {
    fnv(0xcbf2_9ce4_8422_2325, bytes)
}

fn fnv(mut h: u64, bytes: &[u8]) -> u64 {
    for &b in bytes {
        h ^= u64::from(b);
        h = h.wrapping_mul(0x0000_0100_0000_01b3);
    }
    h
}

/// Which types and symbols archives were converted with: `source`, the hash
/// of the DWARF build the types are from (`TypeGraph::source_hash`), and
/// the contents of `dat_symbols.txt`. With the converter, they decide how
/// an archive converts.
pub fn fingerprint(source: u64, symbols: &[u8]) -> u64 {
    fnv(hash(&source.to_le_bytes()), symbols)
}

/// Converted archives by the hash of their disc bytes.
#[derive(Default)]
pub struct Pack {
    /// Per hash: the name it was converted from, the original size and the
    /// converted bytes.
    entries: BTreeMap<u64, (String, u32, Vec<u8>)>,
}

impl Pack {
    /// Add an archive. Two archives with the same bytes keep the one from
    /// the greater name, whichever order they arrive in, so a pack is the
    /// same however its archives were converted.
    pub fn add(&mut self, name: &str, hash: u64, disc_size: u32, bytes: Vec<u8>) {
        match self.entries.get(&hash) {
            Some((had, _, _)) if had.as_str() > name => {}
            _ => {
                self.entries
                    .insert(hash, (name.to_owned(), disc_size, bytes));
            }
        }
    }

    pub fn len(&self) -> usize {
        self.entries.len()
    }

    pub fn is_empty(&self) -> bool {
        self.entries.is_empty()
    }

    /// The pack as a file, for archives converted with `fingerprint`.
    pub fn to_bytes(&self, fingerprint: u64) -> Vec<u8> {
        let header = HEADER_SIZE + ENTRY_SIZE * self.entries.len();
        let mut out = Vec::new();
        out.extend_from_slice(b"TGGP");
        out.extend_from_slice(&FORMAT_VERSION.to_le_bytes());
        out.extend_from_slice(&(self.entries.len() as u32).to_le_bytes());
        out.extend_from_slice(&CONVERTER_VERSION.to_le_bytes());
        out.extend_from_slice(&fingerprint.to_le_bytes());
        out.extend_from_slice(&0u64.to_le_bytes());
        let mut at = header.next_multiple_of(32) as u64;
        for (hash, (_, size, bytes)) in &self.entries {
            out.extend_from_slice(&hash.to_le_bytes());
            out.extend_from_slice(&size.to_le_bytes());
            out.extend_from_slice(&0u32.to_le_bytes());
            out.extend_from_slice(&at.to_le_bytes());
            out.extend_from_slice(&(bytes.len() as u64).to_le_bytes());
            at = (at + bytes.len() as u64).next_multiple_of(32);
        }
        for (_, _, bytes) in self.entries.values() {
            out.resize(out.len().next_multiple_of(32), 0);
            out.extend_from_slice(bytes);
        }
        out
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn layout() {
        let mut pack = Pack::default();
        pack.add("b.dat", 9, 4, vec![1, 2, 3]);
        pack.add("a.dat", 5, 8, vec![4; 40]);
        let bytes = pack.to_bytes(7);
        assert_eq!(&bytes[..4], b"TGGP");
        assert_eq!(u32::from_le_bytes(bytes[8..12].try_into().unwrap()), 2);
        assert_eq!(u64::from_le_bytes(bytes[16..24].try_into().unwrap()), 7);
        // Entries sorted by hash, the first archive after the entries
        assert_eq!(u64::from_le_bytes(bytes[32..40].try_into().unwrap()), 5);
        assert_eq!(u64::from_le_bytes(bytes[48..56].try_into().unwrap()), 96);
        assert_eq!(bytes.len(), 96 + 64 + 3);
    }

    #[test]
    fn same_bytes_keep_the_greater_name() {
        let mut one = Pack::default();
        one.add("a.dat", 1, 1, vec![1]);
        one.add("b.dat", 1, 1, vec![2]);
        let mut other = Pack::default();
        other.add("b.dat", 1, 1, vec![2]);
        other.add("a.dat", 1, 1, vec![1]);
        assert_eq!(one.to_bytes(0), other.to_bytes(0));
    }

    #[test]
    fn fingerprint_depends_on_both_files() {
        assert_ne!(fingerprint(1, b"c"), fingerprint(2, b"c"));
        assert_ne!(fingerprint(1, b"b"), fingerprint(1, b"c"));
    }
}
