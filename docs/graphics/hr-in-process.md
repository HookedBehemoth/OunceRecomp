# The module in the game's process

`hookshot_hrhost.so` (`hrhost/`) holds the translated frame ([frame spine](seam/frame-spine.md)). It links libs and the
renderer library `hr/`. The interface is commented in `hrhost/hr_host.h`.

```
meson compile -C build/zoo hookshot_hrhost      # needs -Dzoo=true
ounce build oot
ounce run oot --set hr.spine=1
```

The first use of `hr.spine` loads it (`games/oot/patches/hr_host.c`); `hr.host_lib` gives another path. With `hr.spine=0` nothing is
loaded. hr no longer draws in the game: the model mirror and its drawing (`hr.host`, `hr.mirror`, `hr.mirror_draw`) were deleted on 2026-12-03.

- **A module of its own:** the game build does not build it. Without it the game logs that and goes on.
- **Self-contained:** the C++ library is linked in, its own symbols bind first, and only names that the executable exports are
  left open (`HR_HOST_EXE_IMPORTS`, the names of `image_symbols.h`). `link.rs` `module_exports` adds them to the export list.
- **Functions linked by name:** `hrhost/meson.build` pulls in three hr files that nothing else does. libs has weak, empty
  versions of 13 of their functions; those would be used silently.
- **`hr.compare`, `hr.compare_every`** read and hash the frame's targets in the renderer (`renderer/vk_fence.cpp`) and log
  them. They need neither the module nor hr.

Open: building the module from `ounce build`; Windows (a DLL).
