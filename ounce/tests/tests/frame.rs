//! The frame's time: games/oot/patches/frame_rate.c's real-time clock, dlss_math.h, and the game's patches that step by the frame's time
//! (games/oot/patches: frame_whole.h, oot_probes.c's At rows as the lifter scans them), compiled from the source as it
//! is around authored clocks and registers.

use ounce_tests::*;

fn build(t: &Tmp, name: &str, src: &str, args: &[&str]) -> std::path::PathBuf {
    let c = t.write(name, src);
    let mut a: Vec<String> = args.iter().map(|s| s.to_string()).collect();
    a.push(c.display().to_string());
    a.push("-lm".into());
    let compiler = if name.ends_with(".cpp") { cxx() } else { cc() };
    compile(&compiler, &a, &t.join("fixture"))
}

/// from marker to the end of the first "\n}\n" after it
fn body<'a>(text: &'a str, marker: &str) -> &'a str {
    let s = find(text, marker);
    &text[s..s + find(&text[s..], "\n}\n") + 3]
}

/// The bench setting in the source: the real-time step keeps the whole 1/60 s step with no frame seconds at any cap, the
/// present interval is the game's, and the window's acquire waits for nothing.
#[test]
fn bench_fixed_step_and_unpaced() {
    let presents = read("libs/src/ounce/ounce_Presents.cpp");
    let oot = read("games/oot/patches/frame_rate.c");
    let step = body(&oot, "void game_frame_timing(int64_t now) {");
    // (a benchmark's fixed rate is 60; an input recording's, input.fixed_step, the cap's: 1/rate s through the nominal
    // rate up to 60, the frame's seconds above)
    assert!(step.contains("const int fixed = hos_bench_on() ? 60 : hos_input_fixed_step();"), "a benchmark steps 1/60 s");
    let branch = &step[find(step, "if (fixed) {")..];
    let branch = &branch[..find(branch, "return;")];
    assert!(branch.contains("uint32_t bits = 0;") && branch.contains("if (fixed > 60) {"), "no frame seconds up to 60");
    assert!(branch.contains("__atomic_store_n(&hos_frame_seconds_bits, bits, __ATOMIC_RELAXED);"), "the frame seconds");
    assert!(branch.contains("*slot = fixed > 60 ? 60 : fixed;"), "the nominal rate: a whole 1/60 s step");
    assert!(body(&presents, "bool IsPaced() {").contains("if (Bench::IsOn()) return false;"));
    assert!(body(&presents, "void OnPresented() {").contains("if (Bench::IsOn()) GetBench().OnPresent(shown, now);"));
    assert!(presents.contains("s_Interval.store(ounce::Bench::IsOn() ? std::clamp(requested, 1, 4) : 1,"));
}

/// Frame-time jitter does not make the real-time game clock run fast (realtime_rate: the debt kept and bounded, high
/// caps, a long stall dropped).
#[test]
fn realtime_rate() {
    let oot = read("games/oot/patches/frame_rate.c");
    assert!(block(&oot, "void game_frame_timing(").contains("realtime_rate("), "the present path does not use the tested clock quantizer");
    let t = Tmp::new("realtime-rate");
    let exe = build(&t, "fixture.c", &fixture("realtime_rate.c").replace("@RATE@", block(&oot, "static int realtime_rate(")),
                    &["-std=c11", "-O2", "-Wall", "-Wextra", "-Werror"]);
    run(&mut clean(&exe));
}

/// Counters that add the frame step, or the step times a whole number, cut to whole frames keep counting above 60 fps
/// (frame_whole.h): each counter keeps its own remainder (144 frames of 60/144 are 60, forty water surfaces each
/// count their 60), NaN and amounts below zero give 0, and without the carry the amount is cut as the game cuts it.
#[test]
fn frame_whole() {
    let t = Tmp::new("frame-whole");
    let exe = build(&t, "t.c", &fixture("frame_whole.c"), &["-std=gnu11", "-Wall", "-O1", &inc("games/oot/patches")]);
    run(&mut clean(&exe));
}

/// NVIDIA DLSS's camera math (runtime/dlss_math.h): the jitter's Halton sequence, the reprojection that makes the
/// motion vectors, the jitter taken off the motion, the jitter in DLSS's pixels and which projections get it; the
/// header also built as C, as rx_backend.c includes it.
#[test]
fn dlss_math() {
    let t = Tmp::new("dlss-math");
    let c = build(&t, "c.c", "#include \"dlss_math.h\"\nint main(void) { float j[2]; dlss_jitter_pixels(3, 16, j); return j[0] < 0.5f ? 0 : 1; }\n",
                  &["-std=c11", "-Wall", "-Wextra", "-Werror", &inc("runtime")]);
    run(&mut clean(&c));
    let exe = compile(&cxx(), &["-std=c++20".to_string(), "-Wall".into(), "-Wextra".into(), "-Werror".into(), inc("runtime"),
                               fixture_path("dlss_math_test.cpp").display().to_string()], &t.join("dlss-math"));
    run(&mut clean(&exe));
}

/// A frame-rate cap above 60 steps the game by the frames' own time: the engine's two step divides (oot_probes.c: the
/// At probe hos_oot_frame_step_probe, as the lifter scans it, and oot_frame_step, which libs' agl::DisplayFrame::RunFrame
/// asks for in place of frame_global_step's) take the time frame_rate.c publishes while the
/// cap is above 60; at 60 the bits stay 0 (the lifted code as shipped, a long unpaced stretch repaying bounded debt); at 30
/// the engine's rate follows the frames down to 30. Above 60 the rate the game asks of its limiter and the layer
/// (frame_rate.c oot_vrr_rate) is the cap, whatever its controller's; at 60 and 30 the controller's own.
#[test]
fn frame_rate_cap_step() {
    let sites: Vec<_> = scan().at.iter().filter(|r| r.fname.starts_with("hos_oot_frame_step")).collect();
    let mut pcs: Vec<u64> = sites.iter().map(|r| r.pc).collect();
    pcs.sort();
    assert_eq!(pcs, [0x80706cc4], "the frame's step divide, one probe (the global step's is libs')");
    let a = sites[0];
    assert_eq!((a.word, a.fname.as_str(), a.args.clone(), a.result.as_deref()), (0x1e201828, "hos_oot_frame_step_probe", vec!["s1".to_string(), "s8".into(), "x19".into()], Some("s8")),
               "the frame's step: s8 := hos_oot_frame_step_probe(s1, s8, x19) after fdiv s8, s1, s0");
    let oot = read("games/oot/patches/oot_probes.c");
    let definition = |m: &str| {
        let s = find(&oot, m);
        let line = &oot[s..s + find(&oot[s..], "\n")];
        if line.trim_end().ends_with('}') { line.to_string() } else { block_top(&oot, m).to_string() }
    };
    // (the freeze's flag and the step both hooks share, then the hooks)
    let line_of = |m: &str| {
        let s = find(&oot, m);
        oot[s..s + find(&oot[s..], "\n")].to_string()
    };
    let shared = [line_of("volatile int hos_oot_freeze_asked;"), line_of("static int frozen;"),
                  "static void frame_start(void) { frozen = hos_oot_freeze_asked; }".to_string(),
                  block_top(&oot, "static float frame_step(").to_string()]
        .join("\n");
    let hooks = shared + "\n" + &["float oot_frame_step(float base, float quotient) {",
                                  "PATCH_AT(0x80706cc4, word(0x1e201828), after, s8, hos_oot_frame_step_probe,"]
        .map(definition)
        .join("\n");
    let frame = read("games/oot/patches/frame_rate.c");
    let host = [block_top(&frame, "PATCH_AT(0x804fc110, word(0x2a0203f5), instead, w21, oot_vrr_rate,"),
                { let s = find(&frame, "static float text_scale("); &frame[s..s + find(&frame[s..], "\n")] }, block_top(&frame, "static int realtime_rate("),
                block_top(&frame, "void game_frame_timing(")]
        .join("\n");
    let t = Tmp::new("cap-step");
    let exe = build(&t, "fixture.c", &fixture("frame_rate_cap_step.c").replace("@HOST@", &host).replace("@PROBES@", &hooks),
                    &["-std=c11", "-Wall", "-Wextra", "-Werror", &inc("runtime")]);
    for (mode, rate) in [("cap 120", Some("2")), ("cap 60", None), ("cap 30", Some("0"))] {   // (frame_rate's choice index)
        let mut c = clean(&exe);
        c.arg(mode);
        if let Some(v) = rate {
            c.env("FIXTURE_SET", format!("frame_rate={v}"));
        }
        run(&mut c);
    }
}

/// Above a 60 cap a movie's frame count grows by the frames' time, so a cutscene's cues stay with its movie: the At
/// probe after the player update's add (oot_probes.c hos_oot_movie_count) makes the step frame_rate.c hos_movie_frames,
/// 1 with no frame time (a cap of 60) and the frames' time in 60ths otherwise, each player its own
/// carry, any number of players. The game's own step fails the same checks (they prove something).
#[test]
fn movie_frame_count() {
    const LOAD_ADD: &str = "    c->x[8]=recomp_load32(c,c->x[20] + 760);\n    { uint64_t _a=c->x[8], _b=1ULL; uint64_t _r=_a+_b; _r&=0xFFFFFFFFULL; c->x[8]=_r; }\n";
    const STORE: &str = "    recomp_store32(c,c->x[20] + 760,c->x[8]);\n";
    let rows = rows_of("hos_oot_movie_count");
    assert_eq!(rows.len(), 1, "one probe");
    let p = rows[0];
    assert_eq!((p.pc, p.word, p.args.clone(), p.result.as_deref()), (0x83b7c7c8, 0x11000508, vec!["w8".to_string(), "x20".into()], Some("w8")),
               "the probe is w8 := hos_oot_movie_count(w8, x20) after the update's add w8, w8, #1");
    let oot = read("games/oot/patches/oot_probes.c");
    let s = find(&oot, "PATCH_AT(0x83b7c7c8, word(0x11000508), after, w8, hos_oot_movie_count,");
    let count = &oot[s..s + find(&oot[s..], "\n")];
    let vi = read("games/oot/patches/frame_rate.c");
    let host = format!("{}\n{}", block_top(&vi, "static uint32_t movie_log("), block_top(&vi, "uint32_t hos_movie_frames(uint64_t player) {"));
    let lifted = format!("{LOAD_ADD}    c->x[8] = hos_oot_movie_count((uint32_t)c->x[8], c->x[20]);\n{STORE}");
    let t = Tmp::new("movie-count");
    let flags = ["-std=c11", "-Wall", "-Wextra", "-Werror", &inc("runtime")];
    let exe = build(&t, "fixture.c", &fixture("movie_frame_count.c").replace("@HOST@", &format!("{host}\n{count}")).replace("@LIFTED@", &lifted), &flags);
    run(&mut clean(&exe));
    // (the negative control: the game's own step of one an update fails the same checks at 120 fps)
    let t2 = Tmp::new("movie-count-plain");
    let plain = build(&t2, "plain.c", &fixture("movie_frame_count.c").replace("@HOST@", &host).replace("@LIFTED@", &format!("{LOAD_ADD}{STORE}")),
                      &[&flags[..], &["-Wno-unused-function"]].concat());
    let r = output(&mut clean(&plain));
    assert!(!r.status.success() && text(&r.stderr).contains("FAIL:"), "the unpatched count passes the checks: they prove nothing");
}

/// The save picture's viewport (oot_probes.c hos_oot_save_picture_viewport, which libs' viewport call asks): past 16:9 the
/// 543 x 306 SetViewport widens, centred, so the middle 16:9 fills the texture; narrower it grows taller, centred, so the
/// middle band fills it at its own shape; every other viewport, and 16:9, as the game set them.
#[test]
fn oot_wide_save_picture() {
    let src = read("games/oot/patches/oot_probes.c");
    let s = find(&src, "void hos_oot_save_picture_viewport(");
    let site = &src[s..s + find(&src[s..], "\n}\n") + 3];
    let t = Tmp::new("oot-wide-save-picture");
    let exe = build(&t, "fixture.c", &fixture("oot_wide_save_picture.c").replace("@SITE@", site), &["-std=c11", "-O2", "-Wall", "-Wextra", "-Werror", &inc("runtime")]);
    run(&mut clean(&exe));
}
