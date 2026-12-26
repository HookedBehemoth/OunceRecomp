//! The renderer's typed commands and texture layout, and the runtime's guest ranges, compiled from the source as it is
//! around authored memory. No game or GPU.

use ounce_tests::*;
use std::path::PathBuf;

/// The direct typed Vulkan commands (libs/include/vk/vk_Commands.h + libs/src/vk/vk_Commands.cpp): per-frame lists
/// execute directly without packet buffering, load-time packets replay faithfully, and a null list is a bad op.
#[test]
fn vk_commands() {
    let t = Tmp::new("vk-commands");
    let cxx = cc().replace("clang", "clang++").replace("gcc", "g++");
    let exe = compile(
        &cxx,
        &["-std=c++20", "-O2", "-Wall", "-Wextra", "-Werror", "-Wno-unused-parameter",
          &inc("libs/src/vk"), &inc("libs/include/vk"), &inc("libs/include"), &inc("libs/include/host"), &inc("third_party/headers"),
          fixture_path("vk_commands_test.cpp").to_str().unwrap(),
          path("libs/src/vk/vk_Commands.cpp").to_str().unwrap(),
          path("libs/src/vk/vk_Texture.cpp").to_str().unwrap(),
          path("libs/src/vk/vk_TextureLayout.cpp").to_str().unwrap()],
        &t.join("fixture"),
    );
    run(&mut clean(&exe));
}

/// writes text as name into t and compiles it: flags, the source, then tail (more sources, libraries)
fn build(t: &Tmp, compiler: &str, name: &str, text: &str, flags: &[&str], tail: &[&str]) -> PathBuf {
    let src = t.write(name, text);
    let mut args: Vec<String> = flags.iter().map(|s| s.to_string()).collect();
    args.push(src.display().to_string());
    args.extend(tail.iter().map(|s| s.to_string()));
    compile(compiler, &args, &t.join("fixture"))
}

/// The block-linear to linear copy (libs/include/vk/vk_TextureLayout.h; fixtures/texture_layout_test.cpp).
#[test]
fn deswizzle() {
    let t = Tmp::new("deswizzle");
    let exe = compile(
        &cxx(),
        &["-std=c++20", "-O2", "-Wall", "-Wextra", "-Werror", &inc("libs/include"), &inc("libs/include/vk"),
          fixture_path("texture_layout_test.cpp").to_str().unwrap(), path("libs/src/vk/vk_TextureLayout.cpp").to_str().unwrap()],
        &t.join("fixture"),
    );
    run(&mut clean(&exe));
}

/// hos.h's check of a guest range: one in the null page or one that wraps is refused.
#[test]
fn guest_ranges() {
    let hos = read("runtime/hos.h");
    let pieces = block(&hos, "static inline void *hos_guest_range(");
    let t = Tmp::new("nvn-guest-ranges");
    let exe = build(&t, &cc(), "fixture.c", &fixture("nvn_guest_ranges_test.c").replace("@PIECES@", pieces),
                    &["-std=gnu11", "-O1", "-fno-strict-aliasing", &inc("libs/include/vk"), &inc("runtime")], &[]);
    run(&mut clean(&exe));
}
