# The translated frame in the game's process

`hrhost/` holds the translated frame ([frame spine](seam/frame-spine.md)). It links libs and nothing else of ours. The
interface is commented in `hrhost/hr_host.h`; the game's side is `games/oot/patches/frame_spine*.c`. The names `hrhost`,
`hr_host` and `hr.*` are from the old renderer, which is deleted (last commit `526ab61ce`).

- **Linked into the game:** a game with `spine = true` in its `game.toml` gets it, and runs only with it. `ounce build`
  links the archives into the executable (`ounce/builder/src/commands.rs`).
- **The weak check** (`ounce/builder/src/weakcheck.rs`) runs after the link. It fails the build on a weak body of libs' that
  `hrhost/weak_allowed.txt` does not list, and on a weak reference of libs' (`__attribute__((weak)) extern`) that nothing
  in the link defines, which would be 0 at run time (`weak_undefined_allowed.txt` lists those in code the link drops).
  Define such a name with the image header's `IMAGE_ALIAS`.
- **No shared module:** hrhost/ calls the game patches' functions, the runtime's and the image's names
  (`image_symbols.h`) directly, as the one executable they are linked into.
- **What libs asks of the game,** `hrhost/spine_system.cpp` answers. A function without a body is a link error.

Open: Windows. The builder turns `spine` off there. What is missing: the Meson build of libs and hrhost with clang for MSVC
(static libraries the executable links), and the weak check on its link map.
