# The translated frame in the game's process

`hrhost/` holds the translated frame ([frame spine](seam/frame-spine.md)). It links libs and nothing else of ours. The
interface is commented in `hrhost/hr_host.h`; the game's side is `games/oot/patches/frame_spine*.c`, `texdata.c` and `assets.c`.
The old renderer hr and its drawing in the game were deleted on 2026-12-03 (`526ab61ce`); the names `hrhost`, `hr_host`
and `hr.*` stay.

```
ounce build oot
ounce run oot
```

- **Linked into the game:** a game with `spine = true` in its `game.toml` gets it. On Linux `ounce build` links
  `hrhost/libhrhost.a` with libs' `libounce.a` and `libnn.a` into the executable (`ounce/builder/src/commands.rs`), so
  the game runs only with it. After the link, the weak check (`ounce/builder/src/weakcheck.rs`) fails the build on a weak body of libs' that
  `weak_allowed.txt` does not list, and on a weak reference of libs' (`__attribute__((weak)) extern`) that nothing in
  the link defines, which would be 0 at run time: one the link keeps always, one in code the link drops (a port not yet
  wired into the game) unless `weak_undefined_allowed.txt` lists it. Define such a name with the image header's
  `IMAGE_ALIAS`.
- **No shared module:** hrhost/ calls the game patches' functions (declared in `hr_host.h`), the runtime's (`hos.h`,
  the settings) and the image's names (`image_symbols.h`) directly, as the one executable they are linked into.
- **What libs needs:** what libs asks of the game, `hrhost/spine_system.cpp` answers. A function without a body is a link
  error.
- **`hr.compare`, `hr.compare_every`** read and hash the frame's targets in the renderer (`renderer/vk_fence.cpp`) and log
  them.
- **Debug symbols:** the archives are built with `-g`; the executable keeps them.

Open: Windows. The builder turns `spine` off there (`commands.rs`). What is missing: the Meson build of libs and hrhost
with clang for MSVC (static libraries the executable links), and the weak check on its link map.
