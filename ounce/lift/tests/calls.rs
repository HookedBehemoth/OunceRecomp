//! The guest functions' calling convention, run: tests/calls/guest.words (guest.s) lifted, compiled by clang with the
//! host's setjmp (libs/src/guest/guest_Jump), and called from C++ (calls/host.cpp). Without a
//! clang on the PATH the run is left out, and says so.

use ounce_lift::part::{lift_part, Worker};
use ounce_lift::session::Base;
use std::collections::HashSet;
use std::path::Path;
use std::process::Command;

const BASE: u64 = 0x8000_1000;

/// the functions of guest.words, one after another from BASE: (entry, words), and their names
#[allow(clippy::type_complexity)]
fn guest() -> (Vec<(u64, Vec<u32>)>, Vec<(u64, String)>) {
    let (mut code, mut names, mut at) = (Vec::new(), Vec::new(), BASE);
    for line in include_str!("calls/guest.words").lines() {
        let mut w = line.split_whitespace();
        let name = w.next().unwrap().trim_start_matches("my_").to_string();
        let words: Vec<u32> = w.map(|x| u32::from_str_radix(x, 16).unwrap()).collect();
        let n = words.len() as u64;
        code.push((at, words));
        names.push((at, name));
        at += 4 * n;
    }
    (code, names)
}

fn lift() -> (String, Vec<(u64, String)>) {
    let root = Path::new(env!("CARGO_MANIFEST_DIR")).join("../..");
    let (code, names) = guest();
    let b = Base::synthetic_named(&code, &names, &[], &root).unwrap();
    let pa = b.patches(&b.ps).unwrap();
    let targets: HashSet<u64> = pa.parts.code_targets.iter().copied().collect();
    let mut w = Worker::default();
    assert_eq!(pa.parts.parts.len(), 1);
    let l = lift_part(&mut w, &pa.meta, b.img.base, &targets, &pa.callees, &pa.parts.parts[0], false, &pa.names.fns, &[]);
    assert_eq!(l.lifted, code.len());
    (String::from_utf8([&l.head[..], &w.body[..]].concat()).unwrap(), names)
}

fn body<'a>(text: &'a str, names: &[(u64, String)], name: &str) -> &'a str {
    let e = names.iter().find(|n| n.1 == name).unwrap().0;
    let at = text.find(&format!("@f_{e:08x}(i64 %a.sp, i64 %a.x30, i64 %a.x0")).unwrap();
    &text[at..at + text[at..].find("\n}").unwrap()]
}

#[test]
fn a_call_hands_over_what_the_abi_does() {
    let (text, names) = lift();
    assert!(!text.contains("(ptr %ctx)"), "{text}");
    // (a leaf saves callee-saved registers whose values it never got)
    assert!(body(&text, &names, "clobbers").contains("[ undef, %entry ]"));
    // (the cut functions' branches stay inside them)
    for f in ["cut", "falls"] {
        assert!(!body(&text, &names, f).contains("musttail"), "{}", body(&text, &names, f));
    }
    assert!(body(&text, &names, "tail").contains("musttail"));
    let owner = body(&text, &names, "owner");
    assert!(owner.contains("@guest_JumpSave") && owner.contains("@hos_sj_release"), "{owner}");
}

#[test]
fn lifted_code_runs() {
    if Command::new("clang++").arg("--version").output().is_err() {
        eprintln!("no clang++: the lifted code is not run");
        return;
    }
    let lift_dir = Path::new(env!("CARGO_MANIFEST_DIR"));
    let root = lift_dir.join("../..");
    let dir = std::env::temp_dir().join(format!("ounce_lift_calls_{}", std::process::id()));
    std::fs::create_dir_all(&dir).unwrap();
    let (text, names) = lift();
    std::fs::write(dir.join("guest.ll"), text).unwrap();
    let mut h = format!("#include <cstdint>\nconstexpr uint64_t kBase = {BASE:#x};\n");
    for (e, n) in &names {
        h += &format!("extern \"C\" void f_{e:08x}();\ninline const uint64_t g_{n} = reinterpret_cast<uint64_t>(&f_{e:08x});\n");
    }
    std::fs::write(dir.join("guest_names.h"), h).unwrap();
    let system = if cfg!(windows) { "windows" } else { "linux" };
    let guest = root.join("libs/src/guest");
    for opt in ["-O0", "-O1", "-O2"] {
        let exe = dir.join(format!("calls{opt}.exe"));
        let out = Command::new("clang++")
            .args([opt, "-std=c++2b", "-Wno-override-module"])
            .arg("-I")
            .arg(&dir)
            .arg("-I")
            .arg(root.join("libs/include"))
            .arg("-I")
            .arg(&guest)
            .arg(lift_dir.join("tests/calls/host.cpp"))
            .arg(dir.join("guest.ll"))
            .arg(guest.join("guest_Jump.cpp"))
            .arg(guest.join(format!("guest_Jump.{system}.S")))
            .args(cfg!(windows).then(|| guest.join("guest_Call.windows.S")))
            .arg("-o")
            .arg(&exe)
            .output()
            .unwrap();
        assert!(out.status.success(), "{opt}: {}\n{}", String::from_utf8_lossy(&out.stderr), dir.display());
        let run = Command::new(&exe).output().unwrap();
        let said = [run.stdout, run.stderr].concat();
        assert!(run.status.success(), "{opt}: {:?}\n{}\n{}", run.status, String::from_utf8_lossy(&said), dir.display());
    }
    std::fs::remove_dir_all(&dir).unwrap();
}
