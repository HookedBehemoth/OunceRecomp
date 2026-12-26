//! What a lift leaves for the next one, so that a lift after a change of the declarations (a GUEST_REPLACE added, the
//! usual porting commit) lifts again only the partitions the change reaches, and takes the others' objects from the
//! object cache. A partition's IR is a function of
//!
//! - the partition itself (its functions' bodies, tables, code sites, rows, replacement, its symbol names) and the names
//!   (`aliases`) of its functions: `part_digest`;
//! - the call-boundary records it asks for (bounds::Records::bound and own, recorded while it is lifted: bounds::asking),
//!   each by its value: `bound_hash`;
//! - what every partition reads alike: the lifter itself (`identity`, its executable's hash), the image's base, the
//!   setjmp owners, the code pointers' targets, the declared SVCs, the PLT, the wrapped entries, the options and the
//!   environment the lift reads: `global`.
//!
//! A partition of the same name whose digest is the same, none of whose records changed, under the same global key, is
//! the same IR: its object (the last lift's, by its key) is taken when the caller has it at hand (pipeline::Out::reuse).

use crate::export::{Bound, Part};
use sha1::{Digest, Sha1};
use std::collections::BTreeMap;

/// a query's flag for Records::own (the record of a function's own body); without it, Records::bound
pub const OWN: u64 = 1 << 63;

/// One partition of the last lift
#[derive(Clone, Debug, Default, PartialEq, Eq)]
pub struct PartDeps {
    pub name: String,
    pub digest: [u8; 20],
    /// the records it asked for (an address, OWN for own), sorted
    pub queries: Vec<u64>,
    /// its IR's size and its object's cache key (the caller's: lift.rs ir_key)
    pub ir: usize,
    pub key: String,
}

/// What a lift leaves for the next one
#[derive(Clone, Debug, Default, PartialEq, Eq)]
pub struct Deps {
    pub global: [u8; 20],
    /// every query of the partitions with its record's hash, sorted by query
    pub bounds: Vec<(u64, u128)>,
    pub parts: Vec<PartDeps>,
}

const MAGIC: &[u8] = b"ounce lift deps 1\n";

fn put_u64(o: &mut Vec<u8>, mut v: u64) {
    // (LEB128)
    loop {
        let b = (v & 0x7F) as u8;
        v >>= 7;
        if v == 0 {
            o.push(b);
            return;
        }
        o.push(b | 0x80);
    }
}

struct Rd<'a>(&'a [u8]);

impl Rd<'_> {
    fn u64(&mut self) -> Result<u64, String> {
        let mut v = 0u64;
        for s in (0..64).step_by(7) {
            let (&b, rest) = self.0.split_first().ok_or("lift deps: cut short")?;
            self.0 = rest;
            v |= ((b & 0x7F) as u64) << s;
            if b & 0x80 == 0 {
                return Ok(v);
            }
        }
        Err("lift deps: a number too long".into())
    }
    fn bytes(&mut self, n: usize) -> Result<&[u8], String> {
        if self.0.len() < n {
            return Err("lift deps: cut short".into());
        }
        let (a, b) = self.0.split_at(n);
        self.0 = b;
        Ok(a)
    }
    fn text(&mut self) -> Result<String, String> {
        let n = self.u64()? as usize;
        String::from_utf8(self.bytes(n)?.to_vec()).map_err(|_| "lift deps: a name not UTF-8".to_string())
    }
}

impl Deps {
    /// the file's bytes: LZ4 of the queries as differences, varints
    pub fn encode(&self) -> Vec<u8> {
        let mut o = Vec::new();
        o.extend_from_slice(&self.global);
        put_u64(&mut o, self.bounds.len() as u64);
        let mut last = 0;
        for &(q, h) in &self.bounds {
            put_u64(&mut o, q.wrapping_sub(last));
            last = q;
            o.extend_from_slice(&h.to_le_bytes());
        }
        put_u64(&mut o, self.parts.len() as u64);
        for p in &self.parts {
            for s in [&p.name, &p.key] {
                put_u64(&mut o, s.len() as u64);
                o.extend_from_slice(s.as_bytes());
            }
            o.extend_from_slice(&p.digest);
            put_u64(&mut o, p.ir as u64);
            put_u64(&mut o, p.queries.len() as u64);
            let mut last = 0;
            for &q in &p.queries {
                put_u64(&mut o, q.wrapping_sub(last));
                last = q;
            }
        }
        let mut f = MAGIC.to_vec();
        f.extend_from_slice(&lz4_flex::compress_prepend_size(&o));
        f
    }

    pub fn decode(b: &[u8]) -> Result<Deps, String> {
        let body = b.strip_prefix(MAGIC).ok_or("lift deps: of another format")?;
        let raw = lz4_flex::decompress_size_prepended(body).map_err(|e| format!("lift deps: {e}"))?;
        let mut r = Rd(&raw);
        let mut d = Deps { global: r.bytes(20)?.try_into().unwrap(), ..Deps::default() };
        let n = r.u64()? as usize;
        let mut last = 0u64;
        for _ in 0..n {
            last = last.wrapping_add(r.u64()?);
            d.bounds.push((last, u128::from_le_bytes(r.bytes(16)?.try_into().unwrap())));
        }
        let n = r.u64()? as usize;
        for _ in 0..n {
            let (name, key) = (r.text()?, r.text()?);
            let digest = r.bytes(20)?.try_into().unwrap();
            let ir = r.u64()? as usize;
            let nq = r.u64()? as usize;
            let mut queries = Vec::with_capacity(nq);
            let mut last = 0u64;
            for _ in 0..nq {
                last = last.wrapping_add(r.u64()?);
                queries.push(last);
            }
            d.parts.push(PartDeps { name, digest, queries, ir, key });
        }
        if !r.0.is_empty() {
            return Err("lift deps: bytes after the end".into());
        }
        Ok(d)
    }
}

/// a hasher that `write!` writes into (Debug texts hashed without being kept)
struct HashWrite(Sha1);

impl std::fmt::Write for HashWrite {
    fn write_str(&mut self, s: &str) -> std::fmt::Result {
        self.0.update(s.as_bytes());
        Ok(())
    }
}

/// the digest of a partition and of its functions' names
pub fn part_digest(p: &Part, aliases: &BTreeMap<u64, Vec<String>>) -> [u8; 20] {
    use std::fmt::Write;
    let mut h = HashWrite(Sha1::new());
    let _ = write!(h, "{}\n{:?}\n", p.name, p.names.list());
    for f in &p.functions {
        h.0.update(f.entry.to_le_bytes());
        h.0.update((f.pcs.len() as u64).to_le_bytes());
        for pc in &f.pcs {
            h.0.update(pc.to_le_bytes());
        }
        for w in &f.words {
            h.0.update(w.to_le_bytes());
        }
        let _ = write!(
            h,
            "{:?}|{:?}|{:?}|{:?}|{:?}|{:?}|{:?}|{:?}|{}|{:?}\n",
            f.plt, f.body_entries, f.jt, f.jt_index, f.code_sites, f.values, f.rows, f.func, f.longjmp, aliases.get(&f.entry)
        );
    }
    h.0.finalize().into()
}

/// a record's hash (of all its fields)
pub fn bound_hash(b: &Bound) -> u128 {
    use std::fmt::Write;
    let mut h = HashWrite(Sha1::new());
    let _ = write!(h, "{b:?}");
    let d: [u8; 20] = h.0.finalize().into();
    u128::from_le_bytes(d[..16].try_into().unwrap())
}

/// What every partition reads alike
pub struct Global<'a> {
    /// the lifter: its executable's hash (the caller's)
    pub identity: &'a str,
    pub img_base: u64,
    pub sj_rets: &'a [[u64; 5]],
    pub omit: bool,
    /// the code pointers' targets, sorted
    pub code_targets: &'a [u64],
    pub svcs: &'a [(u32, u32, u32)],
    pub plt: &'a [(u64, u64)],
    pub wrap: &'a [u64],
    /// the PATCH_REDIRECTs (redirect.rs): a function's lift reads them
    pub redirects: &'a [crate::export::MetaRedirect],
    pub skip: bool,
}

impl Global<'_> {
    pub fn key(&self) -> [u8; 20] {
        use std::fmt::Write;
        let mut h = HashWrite(Sha1::new());
        // (the environment the lift reads: sem/fp.rs)
        let nan = std::env::var("LIFT2_DEFAULT_NAN").unwrap_or_default();
        let _ = write!(
            h,
            "{}|{:#x}|{:?}|{}|{:?}|{:?}|{:?}|{:?}|{}|{nan:?}|",
            self.identity, self.img_base, self.sj_rets, self.omit, self.svcs, self.plt, self.wrap, self.redirects, self.skip
        );
        for t in self.code_targets {
            h.0.update(t.to_le_bytes());
        }
        h.0.finalize().into()
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::export::{BoundKind, Func, Names};
    use crate::ir::Sym;

    fn func(entry: u64) -> Func {
        Func {
            entry,
            pcs: vec![entry, entry + 4],
            words: vec![0x5280_2000, 0xd65f_03c0],
            plt: None,
            body_entries: vec![entry],
            jt: Vec::new(),
            jt_index: Vec::new(),
            code_sites: Vec::new(),
            values: Vec::new(),
            rows: Vec::new(),
            func: None,
            longjmp: false,
        }
    }

    fn part() -> Part {
        Part { name: "lift_c000".into(), functions: vec![func(0x8000_1000), func(0x8000_2000)], names: Names::default() }
    }

    /// Each input of a partition's digest changes it: its name, a function's entry, pcs, words, tables, code sites,
    /// longjmp, its names (aliases), the partition's symbol names; the same inputs make the same digest
    #[test]
    fn each_input_of_a_partition_changes_its_digest() {
        let none = BTreeMap::new();
        let d0 = part_digest(&part(), &none);
        assert_eq!(d0, part_digest(&part(), &none));
        let mut changed: Vec<Part> = Vec::new();
        let edit = |f: &dyn Fn(&mut Part)| {
            let mut p = part();
            f(&mut p);
            p
        };
        changed.push(edit(&|p| p.name = "lift_c001".into()));
        changed.push(edit(&|p| p.functions[1].entry += 4));
        changed.push(edit(&|p| p.functions[1].pcs[1] += 4));
        changed.push(edit(&|p| p.functions[1].words[0] ^= 1));
        changed.push(edit(&|p| p.functions[1].body_entries.push(0x8000_2004)));
        changed.push(edit(&|p| p.functions[1].jt.push((0x8000_2004, vec![0x8000_2000]))));
        changed.push(edit(&|p| p.functions[1].jt_index.push((0x8000_2004, 0, 0, 0, Vec::new()))));
        changed.push(edit(&|p| p.functions[1].code_sites.push((0x8000_2000, 0x8000_1000, None))));
        changed.push(edit(&|p| p.functions[1].longjmp = true));
        changed.push(edit(&|p| {
            p.names.sym("hos_replace_x");
        }));
        changed.push(edit(&|p| p.functions.pop().map_or((), |_| ())));
        for (k, p) in changed.iter().enumerate() {
            assert_ne!(part_digest(p, &none), d0, "change {k}");
        }
        let aliases = BTreeMap::from([(0x8000_2000u64, vec!["f_x".to_string()])]);
        assert_ne!(part_digest(&part(), &aliases), d0, "an alias");
    }

    /// A record's hash moves with each of its fields
    #[test]
    fn each_field_of_a_record_changes_its_hash() {
        let b = Bound {
            kind: BoundKind::Lifted,
            addr: 0x8000_1000,
            reads: 1,
            clobbers: 2,
            keeps: 4,
            must: 8,
            results: 16,
            noreturn: false,
            stop: false,
            symbol: Sym::Entry(0x8000_1000),
            tail: Sym::Entry(0x8000_1000),
            answer: None,
        };
        let h = bound_hash(&b);
        let all = [
            Bound { kind: BoundKind::PatchFunc, ..b },
            Bound { addr: 1, ..b },
            Bound { reads: 3, ..b },
            Bound { clobbers: 3, ..b },
            Bound { keeps: 5, ..b },
            Bound { must: 9, ..b },
            Bound { results: 17, ..b },
            Bound { noreturn: true, ..b },
            Bound { stop: true, ..b },
            Bound { symbol: Sym::Name(0), ..b },
            Bound { tail: Sym::SjCall(0x8000_1000), ..b },
            Bound { answer: Some(0), ..b },
        ];
        for (k, x) in all.iter().enumerate() {
            assert_ne!(bound_hash(x), h, "field {k}");
        }
        assert_eq!(bound_hash(&b), h);
    }

    /// Each input every partition reads changes the global key
    #[test]
    fn each_common_input_changes_the_global_key() {
        let (sj, tg, svcs, plt, wrap) = (vec![[1, 2, 3, 4, 5]], vec![0x8000_1000u64], vec![(1u32, 2u32, 3u32)], vec![(1u64, 2u64)], vec![0x8000_1000u64]);
        let g = Global { identity: "exe", img_base: 0x8000_0000, sj_rets: &sj, omit: true, code_targets: &tg, svcs: &svcs, plt: &plt, wrap: &[], skip: false, redirects: &[] };
        let k = g.key();
        let rd = [crate::export::MetaRedirect { addr: 0x84e9_f788, size: 8, cell: "c".into(), slots: vec![0x84c9_df08] }];
        let (sj2, tg2, svcs2, plt2) = (vec![[1, 2, 3, 4, 6]], vec![0x8000_1004u64], vec![(1u32, 2u32, 4u32)], vec![(1u64, 3u64)]);
        let all = [
            Global { identity: "other", ..g },
            Global { img_base: 0x7100_0000, ..g },
            Global { sj_rets: &sj2, ..g },
            Global { omit: false, ..g },
            Global { code_targets: &tg2, ..g },
            Global { svcs: &svcs2, ..g },
            Global { plt: &plt2, ..g },
            Global { wrap: &wrap, ..g },
            Global { skip: true, ..g },
            Global { redirects: &rd, ..g },
        ];
        for (n, x) in all.iter().enumerate() {
            assert_ne!(x.key(), k, "input {n}");
        }
        assert_eq!(Global { ..g }.key(), k);
    }

    /// The file holds what was written
    #[test]
    fn deps_read_back() {
        let d = Deps {
            global: [7; 20],
            bounds: vec![(0x8000_1000, 1), (0x8000_1000 | OWN, u128::MAX)],
            parts: vec![
                PartDeps { name: "lift_c000".into(), digest: [1; 20], queries: vec![0x8000_1000, 0x8000_1000 | OWN], ir: 1 << 30, key: "ab".repeat(20) },
                PartDeps { name: "lift_h000".into(), digest: [2; 20], queries: Vec::new(), ir: 0, key: String::new() },
            ],
        };
        let b = d.encode();
        assert_eq!(Deps::decode(&b), Ok(d));
        assert!(Deps::decode(&b[..b.len() - 1]).is_err());
        assert!(Deps::decode(b"other").is_err());
    }
}
