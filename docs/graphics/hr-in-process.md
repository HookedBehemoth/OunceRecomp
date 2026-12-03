# The module in the game's process

`hookshot_hrhost.so` (`hrhost/`) holds the translated frame ([frame spine](seam/frame-spine.md)). It links libs and
nothing else of ours. The interface is commented in `hrhost/hr_host.h`.

```
ounce build oot      # builds the module too and puts it beside the game
ounce run oot        # hr.spine is on; --set hr.spine=0 runs the game's own frame
```

The game loads it at its first use (`games/oot/patches/hr_host.c`): from beside the executable, else from the checkout's
`build/zoo` (a build directory's name, nothing else). `hr.host_lib` gives another path. If it is missing, does not load, or is of another build, the game stops and
says so. With `hr.spine=0` nothing is loaded. The old renderer hr and its drawing in the game were deleted on 2026-12-03; the names `hrhost`, `hr_host` and `hr.*` stay.

- **A module of its own:** a game with `spine = true` in its `game.toml` gets it. It is built in the renderer's Meson build, with its C++ library and sysroot. A release ships it as `prebuilt/hookshot_hrhost.so`.
- **Self-contained:** the C++ library is linked in, its own symbols bind first, and only names that the executable exports are
  left open (`HR_HOST_EXE_IMPORTS`, the names of `image_symbols.h`). `link.rs` `module_exports` adds them to the export list.
- **What libs needs:** what libs asks of the game, `hrhost/spine_system.cpp` answers. A function without a body is a link
  error, and `weak_check.py` fails the build when one of libs' weak bodies is used that `weak_allowed.txt` does not list.
- **`hr.compare`, `hr.compare_every`** read and hash the frame's targets in the renderer (`renderer/vk_fence.cpp`) and log
  them. They do not need the module.

- **Debug symbols:** a developer's build keeps them with `-Dmodule_symbols=true` (`meson configure <build dir> -Dmodule_symbols=true`).
  Without it they are stripped. `-Dzoo` is its old name, kept only so that old build directories still reconfigure.

Open: Windows. What is missing there: the Meson build of libs with clang for MSVC (a DLL, with the executable's
exports as an import library instead of weak references), a link map check for it, and the copy in the builder. Until
then the Windows game stops at start and says so; `hr.spine=0` runs.
