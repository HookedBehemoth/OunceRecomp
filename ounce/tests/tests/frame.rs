//! What holds a benchmark's frames to nothing, read from the source. (The frame's time itself: libs/tests/test_frame_time.cpp)

use ounce_tests::*;

/// from marker to the end of the first "\n}\n" after it
fn body<'a>(text: &'a str, marker: &str) -> &'a str {
    let s = find(text, marker);
    &text[s..s + find(&text[s..], "\n}\n") + 3]
}

/// A benchmark: each frame steps 1/60 s, the present interval is the game's, and the window's acquire waits for nothing.
#[test]
fn bench_fixed_step_and_unpaced() {
    let presents = read("libs/src/ounce/ounce_Presents.cpp");
    assert!(body(&presents, "bool IsPaced() {").contains("if (Bench::IsOn()) return false;"));
    let presented = body(&presents, "void OnPresented() {");
    assert!(presented.contains(".fixed = Bench::IsOn() ? 60 : hos_input_fixed_step()"), "a benchmark steps 1/60 s, an input recording its own");
    assert!(presented.contains("if (Bench::IsOn()) GetBench().OnPresent(shown, now);"));
    assert!(presents.contains("s_Interval.store(ounce::Bench::IsOn() ? std::clamp(requested, 1, 4) : 1,"));
}
