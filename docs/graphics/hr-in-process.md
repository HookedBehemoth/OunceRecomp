# The translated frame in the game's process

`hrhost/` holds the translated frame ([frame spine](seam/frame-spine.md)). It links libs and nothing else of ours. The
interface is commented in `hrhost/hr_host.h`; the game's side is `games/oot/patches/hr_host.c` and `frame_spine*.c`.
The old renderer hr and its drawing in the game were deleted on 2026-12-03 (`526ab61ce`); the names `hrhost`, `hr_host`
and `hr.*` stay.

```
ounce build oot
ounce run oot
```

- **Linked into the game:** a game with `spine = true` in its `game.toml` gets it. On Linux `ounce build` links
  `hrhost/libhrhost.a` with libs' `libounce.a` and `libnn.a` into the executable (`ounce/builder/src/commands.rs`), so
  the game runs only with it. After the link, `weak_check.py` fails the build on a weak body of libs' that
  `weak_allowed.txt` does not list, and on a weak reference of libs' (`__attribute__((weak)) extern`) that nothing in
  the link defines, which would be 0 at run time: one the link keeps always, one in code the link drops (a port not yet
  wired into the game) unless `weak_undefined_allowed.txt` lists it. Define such a name with the image header's
  `IMAGE_ALIAS`.
- **The shared module:** the Meson target `hookshot_hrhost` still builds `hookshot_hrhost.so` (`hrhost/meson.build`); a
  release build ships it as `prebuilt/hookshot_hrhost.so` (`appdir.rs`). It links the C++ library in, binds its own
  symbols first, and leaves open only the names the executable exports (`HR_HOST_EXE_IMPORTS`, the names of
  `image_symbols.h`; `link.rs` `module_exports` adds them to the export list). `weak_check.py` fails that build when one
  of libs' weak bodies is used that `weak_allowed.txt` does not list.
- **What libs needs:** what libs asks of the game, `hrhost/spine_system.cpp` answers. A function without a body is a link
  error.
- **`hr.compare`, `hr.compare_every`** read and hash the frame's targets in the renderer (`renderer/vk_fence.cpp`) and log
  them.
- **Debug symbols:** a developer's build keeps them with `-Dmodule_symbols=true` (`meson configure <build dir>
  -Dmodule_symbols=true`). Without it they are stripped. `-Dzoo` is its old name, kept only so that old build directories
  still reconfigure.

Open: Windows. The builder turns `spine` off there (`commands.rs`). What is missing: the Meson build of libs with clang
for MSVC (a DLL, with the executable's exports as an import library instead of weak references), a link map check for
it, and the copy in the builder.
