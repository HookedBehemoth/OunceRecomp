//! The twin harness (hrhost/twin_core.cpp, docs/twin.md) without the game: a fixture forks, runs a "game's body" and a
//! port over a buffer that stands for guest memory, and the report must name what a wrong port did differently

use ounce_tests::*;

fn reports() -> std::collections::BTreeMap<String, String> {
    let t = Tmp::new("twin");
    let exe = compile(
        &cxx(),
        &["-std=c++20".to_string(), "-O1".into(), "-g".into(), inc("runtime"), inc("hrhost"), path("hrhost/twin_core.cpp").display().to_string(), fixture_path("twin_test.cpp").display().to_string()],
        &t.join("twin_test"),
    );
    let o = run(&mut clean(&exe));
    let text = text(&o.stdout);
    let mut out = std::collections::BTreeMap::new();
    for case in text.split("== ").skip(1) {
        let (name, rest) = case.split_once(' ').unwrap();
        out.insert(name.to_string(), rest.to_string());
    }
    out
}

/// A right port is the same; a wrong field, a wrong result and a global the port leaves alone differ, named by where
/// they are; one ulp is rounding; one GPU call more is one difference; a host-side field is left out but named; a system call or a fault fails; a range
/// unmapped in part is protected where it is mapped; memory both free is the same, freed by one side only a difference;
/// memory shared with the GPU is each side's own, from the same bytes; the parent's memory is never written
#[test]
fn a_wrong_port_is_caught() {
    let r = reports();
    eprintln!("{r:#?}");
    let get = |k: &str| r.get(k).unwrap_or_else(|| panic!("no case {k}: {r:?}")).as_str();
    for (k, v) in &r {
        assert!(!v.contains("the parent's memory changed"), "{k}: {v}");
    }
    assert!(get("right").starts_with("same\nright call 1: same (2 pages by the game, 2 by the port)"), "{}", get("right"));
    let f = get("wrong_field");
    assert!(f.starts_with("differs\n") && f.contains("wrong_field call 1: differs: 1 runs, 1 bytes") && f.contains("  x0+0x8: 1 bytes: game 0000803f 00000040 03000000 00000000, port 0000803f 00000040 04000000 00000000 (from -8)"), "{f}");
    let w = get("wrong_result");
    assert!(w.starts_with("differs\n") && w.contains("0 runs, 0 bytes, the result") && w.contains("result x0 (4 bytes): game 0x7, port 0x8"), "{w}");
    let d = get("rounding");
    assert!(d.starts_with("rounding\n") && d.contains("x0+0x18: 1 bytes (rounding)") && d.contains("(1 ulp)"), "{d}");
    let g = get("missed_global");
    assert!(g.starts_with("differs\n") && g.contains("  g_80000020: 1 bytes: game 05000000 00000000 00000000 00000000, port 00000000 00000000 00000000 00000000"), "{g}");
    let h = get("host_field");
    assert!(h.starts_with("same\nhost_field call 1: same") && h.contains("  host-side x0+0xc: 4 bytes (d: the host's): not compared"), "{h}");
    let hw = get("host_field_wrong");
    assert!(hw.starts_with("differs\n") && hw.contains("  x0+0x8: 1 bytes") && !hw.contains("host-side"), "{hw}");
    let gr = get("gpu_right");
    assert!(gr.starts_with("same\ngpu_right call 1: same (2 pages by the game, 2 by the port; 2 GPU calls by the game, 2 by the port)"), "{gr}");
    let gw = get("gpu_wrong_count");
    assert!(gw.starts_with("differs\n") && gw.contains("0 runs, 0 bytes, GPU calls") && gw.contains("  GPU call 2: game nvnDraw(0x") && gw.contains(", 4, 2, 0x") && gw.contains(", 5, 2, 0x") && gw.contains(" (a local))"), "{gw}");
    let gm = get("gpu_missing");
    assert!(gm.starts_with("differs\n") && gm.contains("  GPU call 2: game nvnDraw(") && gm.contains(", port none"), "{gm}");
    let ge = get("gpu_extra");
    assert!(ge.contains("GPU calls (") && ge.contains("  GPU call (the port's 2): game none, port nvnDraw(") && !ge.contains("  GPU call 2"), "{ge}");
    // (the game's body on a stack of its own: an argument below the context's SP is the caller's, not the body's frame)
    let st = get("stale_sp");
    assert!(st.starts_with("same\nstale_sp call 1: same"), "{st}");
    // (arguments on the stack at the call's SP: copied to the top of the body's own stack, where it reads them)
    let sa = get("stack_args");
    assert!(sa.starts_with("same\nstack_args call 1: same"), "{sa}");
    let s = get("calls_the_os");
    assert!(s.starts_with("failed\n") && s.contains("failed: the port: made the system call"), "{s}");
    let x = get("faults");
    assert!(x.starts_with("failed\n") && x.contains("failed: the port: faulted at 0x10"), "{x}");
    let u = get("unmapped_range");
    assert!(u.starts_with("same\nunmapped_range call 1: same"), "{u}");
    // (the two sides start from one state, the host's books too: the port frees what the game's body freed)
    let fr = get("frees");
    assert!(fr.starts_with("same\nfrees call 1: same (3 pages by the game, 3 by the port)"), "{fr}");
    let fk = get("frees_not");
    assert!(fk.starts_with("differs\n") && fk.contains(": the page: unmapped by the game's body, mapped by the port"), "{fk}");
    // (memory shared with the GPU: the port reads what the game's body read, though the body cleared it; a write of the
    // port's alone there differs, named one pointer away from x0: the object's +0x20 points at it)
    let sr = get("shared_right");
    assert!(sr.starts_with("same\nshared_right call 1: same"), "{sr}");
    let sw = get("shared_wrong");
    assert!(sw.starts_with("differs\n") && sw.contains("  x0+0x20->+0x1008: 1 bytes: game"), "{sw}");
}
