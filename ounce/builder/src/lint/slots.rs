//! The GUEST_VIRTUALs of the classes of GUEST_CLASS() (no vtable label): nothing checks their slots against a vtable
//! (the lift skips them; the census counts each as virtual_unchecked), and a wrong slot calls another function of the
//! game's with the arguments of this one, silent until a game run (the pipeline listener's +0x40/+0x80 for +0x8/+0x10,
//! 75c4b2f12). tools/boundary/unchecked-slots.tsv cites, for each, a call of the game's that reads the slot:
//! `<symbol> <slot> <name>+0x<offset>[,...] [# what]` between tabs, the offset of the `ldr` that loads the function from the
//! vtable in the labelled function (the one the GUEST_VIRTUAL's caller ports, as `re fn` shows it).
//!
//! The check fails when an unchecked GUEST_VIRTUAL has no row, a row's slot is not the declaration's, a row names no
//! unchecked GUEST_VIRTUAL (its class got a vtable label, or it went), or a name is not in games/oot/labels.txt; with
//! the game's image at hand (the tools/re export), when the instruction cited is not `ldr x<t>, [x<n>, #<slot>]`.

use super::ports::{export_dir, labels_of};
use super::vtables::Image;
use super::{hex, read_utf8, splitlines};
use std::collections::BTreeMap;
use std::path::Path;

const SLOTS: &str = "tools/boundary/unchecked-slots.tsv";

/// The inventory's unchecked GUEST_VIRTUALs: symbol -> (slot, where it is declared)
fn unchecked(inventory: &str) -> BTreeMap<String, (u64, String)> {
    let mut out = BTreeMap::new();
    for line in inventory.lines() {
        let f: Vec<&str> = line.split('\t').collect();
        if f.len() < 9 || f[0] != "virtual" {
            continue;
        }
        let Some(slot) = f[1].strip_prefix("-+").and_then(hex) else { continue };
        out.insert(f[6].to_string(), (slot, f[8].to_string()));
    }
    out
}

/// A row: the symbol, the slot, the citations (name, offset)
struct Row {
    symbol: String,
    slot: u64,
    sites: Vec<(String, u64)>,
    line: String,
}

fn read(repo: &Path, errors: &mut Vec<String>) -> Vec<Row> {
    let path = repo.join(SLOTS);
    if !path.exists() {
        return Vec::new();
    }
    let mut rows = Vec::new();
    for line in splitlines(&read_utf8(&path)) {
        let code = line.split('#').next().unwrap().trim();
        if code.is_empty() {
            continue;
        }
        let f: Vec<&str> = code.split('\t').collect();
        let parsed = (|| {
            let [symbol, slot, sites] = f[..] else { return None };
            let sites = ounce_core::labels::split(sites)
                .into_iter()
                .map(|s| s.split_once("+0x").and_then(|(l, o)| u64::from_str_radix(o, 16).ok().map(|o| (l.to_string(), o))))
                .collect::<Option<Vec<_>>>()?;
            Some(Row { symbol: symbol.to_string(), slot: hex(slot)?, sites, line: line.to_string() })
        })();
        match parsed {
            Some(r) => rows.push(r),
            None => errors.push(format!("{SLOTS}: {line:?}: <symbol> <slot> <name>+0x<offset>[,...] between tabs")),
        }
    }
    rows
}

/// A64 `ldr x<t>, [x<n>, #imm]` (64-bit, unsigned offset): its offset
pub(crate) fn ldr_offset(word: u32) -> Option<u64> {
    (word & 0xffc0_0000 == 0xf940_0000).then(|| u64::from((word >> 10) & 0xfff) * 8)
}

pub fn check(repo: &Path, inventory: &str) -> Vec<String> {
    let mut errors = Vec::new();
    let want = unchecked(inventory);
    let rows = read(repo, &mut errors);
    let labels = labels_of(repo);
    let image = export_dir(repo).map(|d| Image::new(&d));
    for (symbol, (slot, declared)) in &want {
        if !rows.iter().any(|r| &r.symbol == symbol) {
            errors.push(format!(
                "{SLOTS}: [unchecked-slot] {symbol} (+{slot:#x}, {declared}): a GUEST_VIRTUAL of a GUEST_CLASS() with no call of the game's cited: add a row with the ldr of the slot in a game function that calls it, or label the class's vtable"
            ));
        }
    }
    for r in &rows {
        let Some((slot, declared)) = want.get(&r.symbol) else {
            errors.push(format!("{SLOTS}: [unchecked-slot] {}: no unchecked GUEST_VIRTUAL (its class has a vtable label now, or it went): remove the row", r.symbol));
            continue;
        };
        if *slot != r.slot {
            errors.push(format!("{SLOTS}: [unchecked-slot] {}: the row says +{:#x}, {declared} says +{slot:#x}", r.symbol, r.slot));
        }
        for (label, offset) in &r.sites {
            let Ok(&[at]) = ounce_core::labels::named(&labels, label).as_deref() else {
                errors.push(format!("{SLOTS}: [unchecked-slot] {}: {label} is no function's name in games/oot/labels.txt ({:?})", r.symbol, r.line));
                continue;
            };
            let Some(image) = &image else { continue };
            let word = image.word(at.address + offset).map(|w| w as u32);
            match word.and_then(ldr_offset) {
                Some(o) if o == r.slot => {}
                Some(o) => errors.push(format!("{SLOTS}: [unchecked-slot] {}: {label}+{offset:#x} loads +{o:#x}, not +{:#x}", r.symbol, r.slot)),
                None => errors.push(format!("{SLOTS}: [unchecked-slot] {}: {label}+{offset:#x} is no ldr of a slot", r.symbol)),
            }
        }
    }
    errors
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn decodes_ldr() {
        // ldr x8, [x8, #0x10]; ldr x8, [x8]; ldr w8, [x8, #0x10]
        assert_eq!(ldr_offset(0xf9400908), Some(0x10));
        assert_eq!(ldr_offset(0xf9400108), Some(0));
        assert_eq!(ldr_offset(0xb9401108), None);
    }

    #[test]
    fn reads_the_unchecked() {
        let inv = "virtual\t-+0x10\t0x00000000\tnone\tx0\t0\tgsys::A::F\tvoid()\tlibs/include/a.h:3\nvirtual\tvt_b+0x8\t0x84000000\tnone\tx0\t0\tgsys::B::G\tvoid()\tlibs/include/b.h:4\n";
        let u = unchecked(inv);
        assert_eq!(u.len(), 1);
        assert_eq!(u["gsys::A::F"].0, 0x10);
    }
}
