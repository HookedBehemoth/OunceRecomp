//! The game's labels in the executable's symbol table (tools/re/labels.py): f_<address> becomes <label>.f_<address>.
//! Only .symtab's names change: the new names are added to .strtab, which lld writes last before the section
//! headers, so the loaded bytes, the map and every other section stay where they are.

use std::collections::HashMap;
use std::path::Path;

/// {address: label} of a label file: `<8 hex digits> <label> [# note]` lines, '#' comments
pub fn read(path: &Path) -> Result<HashMap<u64, String>, String> {
    let text = std::fs::read_to_string(path).map_err(|e| format!("{}: {e}", path.display()))?;
    let mut labels = HashMap::new();
    let mut seen = HashMap::new();
    for (n, line) in text.lines().enumerate() {
        let body = line.split('#').next().unwrap().trim();
        if body.is_empty() {
            continue;
        }
        let bad = || format!("{}:{}: not '<8 hex digits> <label> [# note]': {line:?}", path.display(), n + 1);
        let mut w = body.split_whitespace();
        let (Some(a), Some(name), None) = (w.next(), w.next(), w.next()) else { return Err(bad()) };
        let ok_name = name.starts_with(|c: char| c.is_ascii_lowercase())
            && name.chars().all(|c| c.is_ascii_lowercase() || c.is_ascii_digit() || c == '_');
        if a.len() != 8 || !ok_name {
            return Err(bad());
        }
        let a = u64::from_str_radix(a, 16).map_err(|_| bad())?;
        if labels.insert(a, name.to_string()).is_some() || seen.insert(name.to_string(), a).is_some() {
            return Err(format!("{}:{}: an address or a label listed twice: {line:?}", path.display(), n + 1));
        }
    }
    Ok(labels)
}

fn u16_at(b: &[u8], o: usize) -> usize {
    u16::from_le_bytes(b[o..o + 2].try_into().unwrap()) as usize
}
fn u32_at(b: &[u8], o: usize) -> usize {
    u32::from_le_bytes(b[o..o + 4].try_into().unwrap()) as usize
}
fn u64_at(b: &[u8], o: usize) -> usize {
    u64::from_le_bytes(b[o..o + 8].try_into().unwrap()) as usize
}

/// Renames in place: (functions named, the labels' addresses with no f_<address> symbol). Reads only the headers, the
/// symbol table and its names, and writes only what changes: the symbols' name offsets, the new names after the old
/// ones (where the section headers were) and the section headers after them, then the ELF header's offset of them.
/// The loaded bytes are not read: a 230 MB executable is labelled in milliseconds, not a rewrite of the whole file
pub fn apply(exe: &Path, labels: &HashMap<u64, String>) -> Result<(usize, Vec<u64>), String> {
    use std::io::{Read, Seek, SeekFrom, Write};
    let err = |e: std::io::Error| format!("{}: {e}", exe.display());
    let mut f = std::fs::OpenOptions::new().read(true).write(true).open(exe).map_err(err)?;
    let read_at = |f: &mut std::fs::File, o: usize, n: usize| -> Result<Vec<u8>, String> {
        let mut b = vec![0u8; n];
        f.seek(SeekFrom::Start(o as u64)).and_then(|_| f.read_exact(&mut b)).map_err(err)?;
        Ok(b)
    };
    let len = f.metadata().map_err(err)?.len() as usize;
    let eh = read_at(&mut f, 0, 64.min(len))?;
    if eh.len() < 64 || &eh[..4] != b"\x7fELF" || eh[4] != 2 || eh[5] != 1 {
        return Err(format!("{}: not a little-endian ELF64 file", exe.display()));
    }
    let (shoff, shentsize, shnum) = (u64_at(&eh, 0x28), u16_at(&eh, 0x3a), u16_at(&eh, 0x3c));
    if shoff + shnum * shentsize > len {
        return Err(format!("{}: the section headers are past its end", exe.display()));
    }
    let headers = read_at(&mut f, shoff, shnum * shentsize)?;
    let sh = |k: usize| k * shentsize;
    let symtab = (0..shnum).find(|&k| u32_at(&headers, sh(k) + 4) == 2).ok_or("no .symtab")?;
    let strtab = u32_at(&headers, sh(symtab) + 0x28);
    let (str_off, str_size) = (u64_at(&headers, sh(strtab) + 0x18), u64_at(&headers, sh(strtab) + 0x20));
    if str_off + str_size > shoff {
        return Err("the symbol names are not the last section before the section headers".into());
    }
    let gap = read_at(&mut f, str_off + str_size, shoff - str_off - str_size)?;
    if gap.iter().any(|&x| x != 0) {
        return Err("the symbol names are not the last section before the section headers".into());
    }
    let (sym_off, sym_size) = (u64_at(&headers, sh(symtab) + 0x18), u64_at(&headers, sh(symtab) + 0x20));
    let mut syms = read_at(&mut f, sym_off, sym_size)?;
    let strs = read_at(&mut f, str_off, str_size)?;
    let name_at = |o: usize| -> &[u8] {
        let s = strs.get(o..).unwrap_or(&[]);
        &s[..s.iter().position(|&c| c == 0).unwrap_or(s.len())]
    };
    let mut added: Vec<u8> = Vec::new();
    let (mut named, mut found) = (0usize, std::collections::HashSet::new());
    for s in (0..sym_size).step_by(24) {
        let name = name_at(u32_at(&syms, s));
        let hex = if let Some(h) = name.strip_prefix(b"f_") {
            h
        } else if let Some(k) = name.windows(3).position(|w| w == b".f_") {
            &name[k + 3..]
        } else {
            continue;
        };
        let Some(a) = std::str::from_utf8(hex).ok().filter(|h| h.len() == 8).and_then(|h| u64::from_str_radix(h, 16).ok()) else { continue };
        let Some(label) = labels.get(&a) else { continue };
        found.insert(a);
        if !name.starts_with(b"f_") {
            named += 1;   // (labelled already: a second run changes nothing)
            continue;
        }
        let at = (str_size + added.len()) as u32;
        added.extend_from_slice(format!("{label}.f_{a:08x}").as_bytes());
        added.push(0);
        syms[s..s + 4].copy_from_slice(&at.to_le_bytes());
        named += 1;
    }
    let mut missing: Vec<u64> = labels.keys().copied().filter(|a| !found.contains(a)).collect();
    missing.sort();
    if !added.is_empty() {
        // (the new names where the section headers were, then the headers, aligned; the strtab's size in its header)
        let mut tail = added;
        let names_len = str_size + tail.len();
        while (str_off + str_size + tail.len()) % 8 != 0 {
            tail.push(0);
        }
        let new_shoff = str_off + str_size + tail.len();
        let mut headers = headers;
        let st = sh(strtab);
        headers[st + 0x20..st + 0x28].copy_from_slice(&(names_len as u64).to_le_bytes());
        tail.extend_from_slice(&headers);
        let mut write_at = |o: usize, b: &[u8]| -> Result<(), String> { f.seek(SeekFrom::Start(o as u64)).and_then(|_| f.write_all(b)).map_err(err) };
        write_at(sym_off, &syms)?;
        write_at(str_off + str_size, &tail)?;
        write_at(0x28, &(new_shoff as u64).to_le_bytes())?;
        f.set_len((new_shoff + shnum * shentsize) as u64).map_err(err)?;
    }
    Ok((named, missing))
}

#[cfg(test)]
mod tests {
    use super::*;

    fn read_symbols(p: &Path) -> Vec<String> {
        let b = std::fs::read(p).unwrap();
        let (shoff, shentsize, shnum) = (u64_at(&b, 0x28), u16_at(&b, 0x3a), u16_at(&b, 0x3c));
        let sh = |k: usize| shoff + k * shentsize;
        let symtab = (0..shnum).find(|&k| u32_at(&b, sh(k) + 4) == 2).unwrap();
        let strtab = u32_at(&b, sh(symtab) + 0x28);
        let (str_off, str_size) = (u64_at(&b, sh(strtab) + 0x18), u64_at(&b, sh(strtab) + 0x20));
        let (sym_off, sym_size) = (u64_at(&b, sh(symtab) + 0x18), u64_at(&b, sh(symtab) + 0x20));
        (sym_off..sym_off + sym_size)
            .step_by(24)
            .map(|s| {
                let s = &b[str_off + u32_at(&b, s)..str_off + str_size];
                String::from_utf8_lossy(&s[..s.iter().position(|&c| c == 0).unwrap()]).into_owned()
            })
            .collect()
    }

    /// The labels on an executable linked as the game's is (lld): f_<address> becomes <label>.f_<address>, only the
    /// symbol table changes (the loaded bytes and every other section stay), readelf reads the file, and a second run
    /// changes nothing
    #[test]
    fn labels_rename_the_symbols_in_place() {
        let d = std::env::temp_dir().join(format!("ounce-labels-{}", std::process::id()));
        let _ = std::fs::remove_dir_all(&d);
        std::fs::create_dir_all(&d).unwrap();
        let src = "void f_80001000(void) {}\nvoid f_80002000(void) {}\nvoid other(void) {}\nint main(void) { f_80001000(); f_80002000(); other(); return 0; }\n";
        std::fs::write(d.join("x.c"), src).unwrap();
        let cc = std::env::var("CC").ok().filter(|s| !s.is_empty()).unwrap_or_else(|| "clang".into());
        let st = std::process::Command::new(&cc).args(["-O0", "-fuse-ld=lld"]).arg(d.join("x.c")).arg("-o").arg(d.join("x")).status().unwrap();
        assert!(st.success());
        let before = std::fs::read(d.join("x")).unwrap();
        let labels: HashMap<u64, String> = [(0x80001000, "first_one".to_string()), (0x80003000, "absent".to_string())].into();
        let (n, missing) = apply(&d.join("x"), &labels).unwrap();
        assert_eq!((n, missing), (1, vec![0x80003000]));
        let names = read_symbols(&d.join("x"));
        assert!(names.contains(&"first_one.f_80001000".to_string()) && names.contains(&"f_80002000".to_string()) && !names.contains(&"f_80001000".to_string()), "{names:?}");
        let after = std::fs::read(d.join("x")).unwrap();
        // (the file up to the old names' end is the same, but the symbols' name offsets)
        let b = &before;
        let (shoff, shentsize, shnum) = (u64_at(b, 0x28), u16_at(b, 0x3a), u16_at(b, 0x3c));
        let symtab = (0..shnum).find(|&k| u32_at(b, shoff + k * shentsize + 4) == 2).unwrap();
        let (sym_off, sym_size) = (u64_at(b, shoff + symtab * shentsize + 0x18), u64_at(b, shoff + symtab * shentsize + 0x20));
        // (the ELF header but its section headers' offset, and every byte after it up to the symbols)
        assert!(before[..0x28] == after[..0x28] && before[0x30..sym_off] == after[0x30..sym_off], "a byte before the symbols changed");
        let strtab = u32_at(b, shoff + symtab * shentsize + 0x28);
        let str_end = u64_at(b, shoff + strtab * shentsize + 0x18) + u64_at(b, shoff + strtab * shentsize + 0x20);
        assert!(before[sym_off + sym_size..str_end] == after[sym_off + sym_size..str_end], "a byte between the symbols and the new names changed");
        let ok = std::process::Command::new("readelf").arg("-sW").arg(d.join("x")).output().unwrap();
        assert!(ok.status.success() && String::from_utf8_lossy(&ok.stdout).contains("first_one.f_80001000"));
        let st = std::process::Command::new(d.join("x")).status().unwrap();
        assert!(st.success(), "the labelled executable runs");
        assert_eq!(apply(&d.join("x"), &labels).unwrap().0, 1);
        assert_eq!(std::fs::read(d.join("x")).unwrap(), after, "a second run changes nothing");
        let _ = std::fs::remove_dir_all(&d);
    }
}
