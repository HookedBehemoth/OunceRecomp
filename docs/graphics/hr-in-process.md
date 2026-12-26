# The translated frame in the game's process

`hrhost/` holds the translated frame ([frame spine](seam/frame-spine.md)). It links libs and nothing else of ours. The
interface is commented in `hrhost/hr_host.h`; the game's side is `games/oot/patches/frame_spine*.c`. The names `hrhost`,
`hr_host` and `hr.*` are from the old renderer, which is deleted (last commit `526ab61ce`).

- **Linked into the game:** a game with `spine = true` in its `game.toml` gets it, and runs only with it. `ounce build`
  links the archives into the executable (`ounce/builder/src/commands.rs`).
- **No weak symbols** in libs or hrhost (`ounce lint`): a function or a global that nothing defines is a link error where the
  linked code uses it. Name a global with the image header's `IMAGE_ALIAS`; a test defines its own.
- **No shared module:** hrhost/ calls the game patches' functions, the runtime's and the image's names
  (`image_symbols.h`) directly, as the one executable they are linked into.
- **What libs asks of the game,** `hrhost/spine_system.cpp` answers. A function without a body is a link error.

Open: Windows. The builder turns `spine` off there. What is missing: the Meson build of libs and hrhost with clang for MSVC
(static libraries the executable links).
