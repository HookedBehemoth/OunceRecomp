# Windows

**OoT does not run on Windows now:** `libs/boundary` is not built there (`ounce/builder/src/commands.rs` `renderer`), and OoT needs it. What is missing
is in [the module](graphics/hr-in-process.md). The rest of this page is from before; the commands are the
[development guide](development.md)'s.

## Install

- Visual Studio 2022 or newer with the C++ desktop workload;
- LLVM 23's Windows archive (`clang+llvm-23.1.5-x86_64-pc-windows-msvc.tar.xz`) unpacked anywhere: `LLVM_CONFIG` its
  `bin/llvm-config.exe`, its `bin/` on the PATH;
- Rust (the MSVC toolchain), ISPC, Python 3 with `pip install meson ninja`, the Vulkan SDK (`VULKAN_SDK`), and Git for Windows.

The first build downloads FFmpeg and SDL (pinned) into the cache folder. The game links MSVC's static C runtime.

## Build

Use Git Bash with the Visual Studio developer environment (`vcvars64.bat`'s variables), MSVC's `bin/Hostx64/x64` before Git's `/usr/bin` on
the PATH: Git's `link` is not the linker. If your virus scanner stops freshly built programs, put `CARGO_TARGET_DIR` and `OUNCE_WORK` in an
excluded folder.

The config is `%APPDATA%\ounce\config.toml`, the cache `%LOCALAPPDATA%\ounce\cache`, the data `%LOCALAPPDATA%\ounce\data`.

## Known problem

3D scenes were slow (about 5 fps in Kokiri Forest on an RTX 3500 laptop): a few async-compute programs loop over CPU-visible
pools with loads and atomics, which cost 4.5 and 75 times their VRAM counterparts there. With every pool in VRAM (the
CPU-visible data then wrong) the scene ran at 100 fps.
