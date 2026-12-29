//! Checks of the source text alone, across the runtime and the renderer.

use ounce_tests::*;
use regex::Regex;
use std::path::Path;

fn walk(dir: &Path, out: &mut Vec<std::path::PathBuf>) {
    for e in std::fs::read_dir(dir).unwrap() {
        let p = e.unwrap().path();
        if p.is_dir() {
            walk(&p, out);
        } else {
            out.push(p);
        }
    }
}

/// Paths are UTF-8: runtime/ and libs/src/vk/ convert no text with an ANSI code page (CP_ACP and the like), as the game's
/// char strings are UTF-8 and a folder named outside a legacy code page (Japanese, an emoji) must work.
#[test]
fn utf8_paths() {
    let ansi = Regex::new(r"\b(CP_ACP|CP_OEMCP|CP_THREAD_ACP|CP_MACCP|SetFileApisToOEM|SetFileApisToANSI)\b").unwrap();
    let mut files = vec![];
    for top in ["runtime", "libs/include/vk", "libs/src/vk", "libs/include/host", "libs/src/host"] {
        walk(&path(top), &mut files);
    }
    files.sort();
    let mut bad = vec![];
    for p in files {
        let rel = p.strip_prefix(root()).unwrap().to_string_lossy().replace('\\', "/");
        let code = p.extension().is_some_and(|x| ["c", "h", "cpp", "hpp"].iter().any(|e| x == *e));
        // (the game's own sources: not the vendored compiler code)
        if !code || rel.starts_with("third_party/eden/") {
            continue;
        }
        let text = String::from_utf8_lossy(&std::fs::read(&p).unwrap()).into_owned();
        for (i, line) in text.lines().enumerate() {
            if ansi.is_match(line) {
                bad.push(format!("{rel}:{}: {}", i + 1, line.trim()));
            }
        }
    }
    assert!(bad.is_empty(), "text converted with the ANSI code page (the game's char strings are UTF-8: CP_UTF8):\n{}", bad.join("\n"));
}

/// The build compiles the patches without the headers that it makes (settings/, `ounce tool settings`): a release has none.
/// No header of libs that a patch includes may ask for one
#[test]
fn the_patches_include_no_made_header() {
    let folders = ["games/oot/patches", "libs/include", "libs/include/host", "runtime"];
    let mut open: Vec<(String, Vec<String>)> = std::fs::read_dir(path(folders[0])).unwrap().flatten()
        .map(|e| format!("{}/{}", folders[0], e.file_name().to_string_lossy()))
        .filter(|f| f.ends_with(".cpp"))
        .map(|f| (f, vec![]))
        .collect();
    assert!(!open.is_empty());
    let mut seen = std::collections::HashSet::new();
    while let Some((file, from)) = open.pop() {
        let text = read(&file);
        let trail = [from, vec![file]].concat();
        for name in text.lines().filter_map(|l| l.trim().strip_prefix("#include \"")?.split('"').next()) {
            assert!(!name.starts_with("settings/"), "{name} is made by the build: {}", trail.join(" -> "));
            let found = folders.iter().map(|d| format!("{d}/{name}")).find(|f| path(f).is_file());
            if let Some(f) = found.filter(|f| seen.insert(f.clone())) {
                open.push((f, trail.clone()));
            }
        }
    }
}
