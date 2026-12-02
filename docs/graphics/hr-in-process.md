# hr in the game's process

The renderer library `hr/` can run inside the game's process, beside the game's own renderer. This page says how to run it and
why it is built this way. The interface is commented in `hrhost/hr_host.h`.

## Run it

```
meson compile -C build/zoo hookshot_hrhost      # needs -Dzoo=true
ounce build oot
ounce run oot --set hr.host=1
```

The settings are the `hr.*` rows of `renderer/api/settings.h`. With all of them off nothing is loaded. In order of reach:

| Setting | What |
|---|---|
| `hr.host`, `hr.host_lib`, `hr.host_validate` | load the module at the first present; its path; its device with validation |
| `hr.mirror` | the model mirror: what game logic does to its models reaches hr (`games/oot/patches/model_mirror.c`, `hr/mirror.h`) |
| `hr.mirror_draw` | hr draws what the mirror holds (`hrhost/mirror_draw.cpp`) |
| `hr.compare`, `hr.compare_every`, `hr.compare_inputs` | hr's frame against the game's, pass by pass |

The log shows `hr host: up: ...`, and every 600 presents the state and the validation counts.

## Decisions

- **A module of its own, `hookshot_hrhost.so`.** hr stays independent of `runtime/` and `renderer/`: only `hrhost/` and the patches
  know both sides. `ounce_renderer.so` has its own Vulkan loader and is built for every game, so hr does not go in there. The
  game build does not build the module; without it, the game logs that and goes on.
- **Self-contained:** the C++ library is linked in, its own symbols bind first, and only names that the executable exports are
  left open (`HR_HOST_EXE_IMPORTS`, the names of `image_symbols.h`). `link.rs` `module_exports` adds them to the export list.
- **hr's own Vulkan device.** The comparison works on copied images, a fault in hr does not take the game's device with it,
  and validation sees only hr's calls. The cost is a second device's memory. Look at this again if hr's picture must reach
  the game's window while both run: one image a frame can cross through an exported memory handle and a semaphore.
- **Files:** hr reads the base RomFS (no `fs.overlay`, no mods) and the game folder's `prepared/tex`, read-only. Its cache is
  `<game folder>/hr_cache`, apart from the zoo's.
- **Threads:** init runs on its own thread; the game does not wait. The run ends in `_exit`, so nothing is torn down.

Open: building the module from `ounce build`; Windows (a DLL).

## Check it

- `ounce test oot` passes with `hr.host=0`.
- With `hr.host=1 hr.host_validate=1` there are 0 validation errors and warnings, and no new "page fault" line in the kernel log.
