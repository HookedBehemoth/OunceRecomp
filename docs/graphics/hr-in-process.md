# The translated frame in the game's process

- **Linked into the game:** a game with `spine = true` in its `game.toml` gets libs' engine code ([frame spine](seam/frame-spine.md)), and
  runs only with it. `ounce build` links the archives into the executable (`ounce/builder/src/commands.rs`).
- **What only the game links** is `libs/boundary` (`libboundary.a`): the generated calls and entries of [the boundary](../boundary.md), and the
  files of libs that name the game's image. What libs asks of the system, the settings and the renderer is `engine_System.h`; the tests give
  their own.
- **No weak symbols** in libs (`ounce lint`): a function or a global that nothing defines is a link error where the
  linked code uses it. Name a global with the image header's `IMAGE_ALIAS`; a test defines its own.

Open: Windows. The builder turns `spine` off there. What is missing: the Meson build of libs with clang for MSVC
(static libraries the executable links).
