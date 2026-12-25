//! runtime/nn_hid.c (host's pads, rumble and motion: libs/tests/test_media.cpp and test_motion.cpp), and the game's mouse
//! camera (games/oot/patches/mouse_native.c): the controls' bindings, the rumble, the sticks, the motion sensors,
//! compiled from the source as it is around fake key states, pads and SDL.

use ounce_tests::*;
use regex::Regex;

/// a function's definition (not a declaration): name, its parameters, its body
fn function(text: &str, name: &str) -> String {
    let re = Regex::new(&format!(r"{}\([^;{{]*\)\s*\{{", regex::escape(name))).unwrap();
    let m = re.find(text).unwrap_or_else(|| panic!("no definition of {name}"));
    block(&text[m.start()..], name).to_string()
}

/// a block, with the `;` and the line end that close it (a table's initialiser, a statement)
fn block_stmt<'a>(text: &'a str, marker: &str) -> &'a str {
    let start = find(text, marker);
    let b = text.as_bytes();
    let mut end = start + block(&text[start..], marker).len();
    while matches!(b[end], b';' | b'\n') {
        end += 1;
        if b[end - 1] == b'\n' {
            break;
        }
    }
    &text[start..end]
}

/// from the line that holds first to the end of the block or statement that starts at last
fn lines_to_block<'a>(text: &'a str, first: &str, last: &str) -> String {
    let start = text[..find(text, first)].rfind('\n').unwrap() + 1;
    format!("{}{}", &text[start..find(text, last)], block_stmt(text, last))
}

fn build_run(t: &Tmp, src: &str, args: &[&str]) {
    let c = t.write("fixture.c", src);
    let mut a: Vec<String> = args.iter().map(|s| s.to_string()).collect();
    a.push(c.display().to_string());
    a.push("-lm".into());
    run(&mut clean(&compile(&cc(), &a, &t.join("fixture"))));
}

/// Alt+Enter toggles fullscreen and presses no button (Enter is Plus by default, and any button can be bound to it):
/// nn_hid.c's kmap_down against fake key states, and host_Window.cpp toggling on Alt+Enter.
#[test]
fn alt_enter() {
    let window = read("libs/src/host/media/host_Window.cpp");
    assert!(window.contains("scancode == SDL_SCANCODE_RETURN && (event.key.mod & SDL_KMOD_ALT)"), "host_Window.cpp: Alt+Enter no longer toggles fullscreen");
    let hid = read("runtime/nn_hid.c");
    assert!(hid.contains("kmap_down(key_bind[i][k], key)"), "nn_hid.c: the bound keys no longer go through kmap_down");
    let t = Tmp::new("alt-enter");
    build_run(&t, &fixture("alt_enter.c").replace("@KMAP_DOWN@", block(&hid, "static int kmap_down(")), &["-std=c11", "-Wall", "-Wextra", "-Werror"]);
}

/// The keys-only controls (the left stick's and the camera's directions) and the mouse's buttons are bindings like the
/// Switch's buttons: nn_hid.c's binding table and bound_down against fake key states and settings (the defaults, a mouse
/// button only while captured and once the capturing click was let go, key_move_up from its setting, a key taken from the
/// control that had it, Enter with Alt no key).
#[test]
fn bound_keys() {
    let hid = read("runtime/nn_hid.c");
    let code = [
        block(&hid, "static int kmap_down(").to_string(),
        lines_to_block(&hid, "_Static_assert(SET_PAD_DOWN - SET_PAD_A + 1", "void hos_bind("),
        lines_to_block(&hid, "static int mouse_vk_slot(", "static int bound_down("),
    ]
    .join("\n");
    let read_input = block(&hid, "static void read_input(");
    for needle in ["bound_down(HOS_KEY_MOVE_UP,", "bound_down(HOS_KEY_CAM_RIGHT,", "mouse_buttons_arm(", "bound_down(i, 1)"] {
        assert!(read_input.contains(needle), "read_input does not read the bound keys: {needle}");
    }
    assert!(!read_input.contains("key('W')"), "read_input still reads WASD itself");
    let t = Tmp::new("bound-keys");
    let c = t.write("t.c", &fixture("bound_keys.c").replace("@CODE@", &code));
    let exe = compile(
        &cc(),
        &["-std=gnu11".to_string(), "-Wall".into(), "-Wno-unused-function".into(), inc("libs/include/vk"), inc("libs/src/vk"),
          inc("libs/include/host"), inc("runtime"), c.display().to_string()],
        &t.join("t"),
    );
    run(clean(&exe).env("FIXTURE_SET", "key_move_up=90,0"));
}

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
    t.write("hos_guest.h", &read("runtime/hos_guest.h"));
    let c = t.write("t.c", &fixture("mouse_native.c"));
    let exe = compile(
        &cc(),
        &["-std=gnu11".to_string(), "-Wall".into(), "-O1".into(), "-g".into(), format!("-I{}", t.path().display()),
          inc("libs/include/host"), c.display().to_string(), t.join("mouse_native.c").display().to_string(), "-lm".into()],
        &t.join("t"),
    );
    run(&mut clean(&exe));
}

/// The game's HD rumble to a controller's heavy and light motors by frequency (nn_hid.c rumble_map: all heavy up to 160
/// Hz, all light from 200 Hz, a constant-power log-scale crossfade between; at the default and OoT's frequencies as
/// before), and the vibration's way to host: the motors through rumble_map, HD rumble as it is.
#[test]
fn rumble_mapping() {
    let hid = read("runtime/nn_hid.c");
    let send = function(&hid, "static void vibration_send");
    assert!(send.contains("hos_sdl_rumble_hd(dev, v);") && send.contains("rumble_map(v, amp[dev])"), "{send}");
    let defs: Vec<&str> = Regex::new(r"(?m)^#define RUMBLE_\w* .*$").unwrap().find_iter(&hid).map(|m| m.as_str()).collect();
    let src = fixture("rumble_mapping.c")
        .replace("@DEFINES@", &defs.join("\n"))
        .replace("@MOTOR@", &function(&hid, "static float rumble_motor"))
        .replace("@SHARE@", &function(&hid, "static float rumble_heavy_share"))
        .replace("@MAP@", &function(&hid, "static void rumble_map"));
    let t = Tmp::new("rumble-mapping");
    build_run(&t, &src, &["-std=c11", "-Wall", "-Wextra", "-Werror"]);
}

