# Windows

OoT builds and runs on Windows 11 (x86-64, clang for the MSVC target): the title scene at 60 fps on an RTX 4070 laptop. The
commands are the [development guide](development.md)'s. Not done there: the smoke tests' goldens, `meson test --suite libs`,
the twin, coverage and statecmp builds, `ounce debug`, and a release.

## Install

- Visual Studio 2022 or newer with the C++ desktop workload;
- LLVM 23's Windows archive (`clang+llvm-23.1.5-x86_64-pc-windows-msvc.tar.xz`) unpacked anywhere: `LLVM_CONFIG` its
  `bin/llvm-config.exe`, its `bin/` on the PATH;
- Rust (the MSVC toolchain), ISPC, Python 3 with `pip install meson ninja`, the Vulkan SDK (`VULKAN_SDK`), and Git for Windows.

LLVM's `bin/` is needed at every build, not only for `ounce` itself: Meson compiles the renderer and libs with its
`clang++`, and the link reads the objects' names with its `llvm-nm`.

The first build downloads FFmpeg and SDL (pinned) into the cache folder. The game links MSVC's static C runtime.

## Build

Use Git Bash with the Visual Studio developer environment (`vcvars64.bat`'s variables), MSVC's `bin/Hostx64/x64` before Git's `/usr/bin` on
the PATH: Git's `link` is not the linker. If your virus scanner stops freshly built programs, put `CARGO_TARGET_DIR` and `OUNCE_WORK` in an
excluded folder.

The config is `%APPDATA%\ounce\config.toml`, the cache `%LOCALAPPDATA%\ounce\cache`, the data `%LOCALAPPDATA%\ounce\data`.

## What differs from Linux

The game's ABI is the one Linux has (Itanium's); MSVC's differs in a few places, each held by the code's own asserts:

- **A class's tail padding.** A class that extends another starts in the other's tail padding there, never on Windows.
  `NN_TAIL_OPEN_BEGIN`/`_END` (`nn/types.h`) pack such a base to the end of its fields; the settings classes
  (`ounce tool settings`) are all written so. Such a class's size is then without the padding: `NN_TAIL_OPEN_SIZEOF`.
- **Empty bases.** More than one needs `NN_EMPTY_BASES`. A class with virtual functions of its own puts its table
  pointer before an empty base, which then starts at +0x08: such a class has the pointer as a member instead
  (`gsys::ShapeListItem`). No assert sees this one: the record layouts (`-Xclang -fdump-record-layouts-complete`
  over the boundary's scan files) show a base that is `(empty)` at an offset other than 0.
- **Pointers to members** are 8 bytes for a class without bases, with the game's other 8 as a member beside them
  (`gsys::ShadowCascadeRecord`).
- **Two words as a result.** Windows returns a struct of 16 bytes in memory and an `unsigned __int128` as a vector. A
  host call of the game that reads x0 and x1 goes through `guest_Call.windows.S`; an entry that gives them has its body
  return a vector and an entry in assembly beside it (`ounce/core/src/boundary.rs`); the lifted code takes an SVC's
  result as the vector (`ounce/lift/src/emit.rs`).
- **64 bits are a `long long`**, a `long` in the label file's overloads (`boundary.rs` `parameters`).
- **The image's C++ names.** MSVC's name of a variable has its type, which the image header does not say: the link gives
  each such undefined name the image object's symbol with `/alternatename` (`ounce/builder/src/link.rs`).
- **Names nothing defines.** libs declare functions of the game that no live code calls. lld's ELF driver asks only for
  what is left after `--gc-sections`; lld-link asks for all, so the link has `/force:unresolved` and lists them as
  warnings in the build log. A new name in that list that live code does use is a call of address 0 at run time.
- **A declaration that may stay undefined** (`NN_MAY_BE_UNDEFINED`, the settings classes' `s_pType`) is a plain one on
  Windows, so a program without the image (libs' tests) has to define each.
- **GPU addresses below 1 GiB.** A translated program takes a storage buffer's address below 1 GiB for an unbound one's
  and reads zeros (`bda_emit.h` `kNullEnd`). NVIDIA's Windows driver gives pools addresses from 158 MB up: every light
  and the 2D elements were gone. `memory_init` (`libs/src/vk/vk_memory.cpp`) holds those addresses with untouched system
  memory, 64 MB a block (6 blocks on an RTX 4070 laptop).
- **A developer's build started by its executable** has no `romfs/` beside it and stops with a message: `ounce run` gives
  the dump's, or link it there (`mklink /J work\oot\game\romfs work\dump\romfs`).
- **The GPU's clock** is read in the performance counter's domain; Windows' drivers have no `CLOCK_MONOTONIC` one.

## NVIDIA: the pools the CPU reads back

3D scenes were slow on NVIDIA (Kokiri Forest on an RTX 4070 laptop: 12 fps in `ounce profile`, one async compute
dispatch 54 ms of the frame's 81): a few async-compute programs loop over the pools in system memory with loads and
atomics, which cost many times their video memory counterparts there. On NVIDIA those pools are in the CPU-visible video
memory, as the CPU-written ones are (`libs/src/vk/vk_memory.cpp` `memory_init`): the same profile runs at 67 fps (15 ms a frame). Measured on
Windows only.
