//! The game's mouse camera (games/oot/patches/mouse_native.c), compiled alone around a fake guest memory. The rest of the input:
//! libs/tests/test_hid.cpp, test_media.cpp and test_motion.cpp.

use ounce_tests::*;

/// Native mouse look turns the player camera's own angles (games/oot/patches/mouse_native.c, compiled alone against a
/// fake guest memory holding one camera): until the camera's update has run the motion is the stick's; then yaw and
/// pitch turn 0.1 degrees a count, pitch within its limits, yaw wrapped, Invert mouse vertical swaps; off without the
/// menu's Mouse camera or on a non-camera; 150 ms without the camera gives the motion back; only camera states 3 and 4.
#[test]
fn mouse_native() {
    let t = Tmp::new("mouse-native");
    // (the stand-in hos.h beside the patch, so its #include "hos.h" finds that one)
    t.write("hos.h", &fixture("mouse_native_hos.h"));
    t.write("mouse_native.c", &read("games/oot/patches/mouse_native.c"));
    t.write("patch.h", &read("runtime/patch.h"));
    let c = t.write("t.c", &fixture("mouse_native.c"));
    let exe = compile(
        &cc(),
        &["-std=gnu11".to_string(), "-Wall".into(), "-O1".into(), "-g".into(), format!("-I{}", t.path().display()),
          inc("libs/include"), inc("libs/include/host"), c.display().to_string(), t.join("mouse_native.c").display().to_string(), "-lm".into()],
        &t.join("t"),
    );
    run(&mut clean(&exe));
}
