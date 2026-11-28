# hr in the game's process

This page covers how the renderer library `hr/` runs inside the game's process. It does not cover what feeds hr:
the seam where game logic hands its scene to hr is still being researched. Read this page before you connect hr
to a seam.

The setup has these properties:

- hr runs beside the game's own renderer (`runtime/` NVN procs → `renderer/`).
- It has its own Vulkan device.
- It reads the game's files from the same RomFS.
- It reads no game memory, hooks no game function and records nothing.
- It is off by default. With the setting off, the game's process loads nothing new.

## Run it

1. Build the module, which needs the zoo build directory (`-Dzoo=true`):

   ```
   meson compile -C build/zoo hookshot_hrhost
   ```

2. Build the game as usual: `ounce build oot`.
3. Run with `--set hr.host=1`. Add `--set hr.host_validate=1` to turn on the validation layer on hr's device.

The run log then shows these lines:

```
hr host: loaded <checkout>/build/zoo/hrhost/hookshot_hrhost.so; hr starts on its own thread (...)
hr host: up: device <GPU> (Vulkan 1.4), validation on; RomFS ...; store ..., N textures; the Model archive, N shading models; cache ...
hr host: init done after N ms
hr host at present 600: up; validation: 0 errors, 0 warnings
```

| Setting | Default | Effect |
|---|---|---|
| `hr.host` | 0 | Loads hr's module at the first present and sets hr up. |
| `hr.host_lib` | empty | The module's path. When empty, it is `build/zoo/hrhost/hookshot_hrhost.so` of the checkout that holds the game folder (`<checkout>/work/<game>/game`). |
| `hr.host_validate` | 0 | Creates hr's device with the validation layer. |
| `hr.mirror` | 0 | Feeds hr's model mirror (`hr/mirror.h`): lifetime from the creation hooks, per-frame state from the setter calls. At `debug.dump`'s frame it cross-checks the calls' state against the engine's fields at the fence and logs both. Loads the module at the first model, without `hr.host`. 2 also logs every lifetime event. |

## Build: a module of its own

hr is a static library that is defined only with `-Dzoo=true`. The game build (`ounce build oot`) configures the
renderer without that option. The executable comes from the builder (`ounce/builder`), and `ounce_renderer.so`
from `work/renderer`.

hr goes into the process as a third binary, **`hookshot_hrhost.so`**, built under `build/zoo`. The files are:

| File | Contents |
|---|---|
| `hrhost/hr_host.h` | The C interface between the executable and the module. Plain C, with no runtime and no `renderer/` types. `HR_HOST_API` lists the module's functions (its table), `HR_HOST_EXE_IMPORTS` what the module calls in the executable. |
| `hrhost/hr_host.cpp` | The module. It links `hr_dep` and implements `hr_host_init` and `hr_host_status`. |
| `hrhost/meson.build` | The module's target. The top-level `meson.build` adds it next to `hr/` and `zoo/`. |
| `hr/mirror.h`, `hr/mirror.cpp` | The model mirror: hr's record of the game's models, groups and their frame state. |
| `games/oot/patches/model_mirror.c` | The executable's side of the mirror: the lifetime hooks and the snapshot. |
| `games/oot/patches/hr_host.c` | The executable's side. It runs from `game_frame` (`hooks.c`), opens the module with `os_lib_open` (no lookup by name: the module's constructor hands it the table through `hr_host_register`) and starts hr's init. |

Why the module is separate:

- **hr stays independent.** hr includes nothing of `runtime/`, `renderer/` or `zoo/`, and this setup changes nothing
  in `hr/`. Only `hrhost/` and the patch know both sides. Of the two, only the patch includes runtime headers.
- **It does not go into `ounce_renderer.so`.** That module is built with `VK_NO_PROTOTYPES` and its own Vulkan
  loader. hr links the Vulkan loader (`dependency('vulkan')`) and is built only under `-Dzoo`. Putting hr into
  `ounce_renderer.so` would make every game build compile hr and mix the two Vulkan bindings in one module.
- **It is self-contained.** Like `ounce_renderer.so`, the module:
  - links the C++ library statically and binds its own symbols first (`-Bsymbolic`), so hr's C++ and VMA symbols
    cannot bind to the renderer's;
  - is linked with `--no-undefined`, except for weak references to the executable: `HR_HOST_EXE_IMPORTS`
    (`hr_host_register`, `hr_host_log`) and the image's names (`games/oot/patches/image_symbols.h`, compiled with
    `HOS_IMAGE_IMPORT`). The dynamic linker binds them when the module is opened, to the executable's exports of
    those names. The builder adds those names to the executable's export list (`ounce/builder/src/link.rs`,
    `module_exports`).

  Its only dynamic dependencies are `libvulkan.so.1`, `libm`, `libc` and the loader.
- **The game build does not change.** `ounce build oot` does not build the module. A game built without it runs as
  before, and with `hr.host=1` it logs that the module did not load and continues.

Open for later:
- Building the module from `ounce build`, when hr becomes part of the shipped game.
- The Windows side: a DLL, and an `os_lib_open` path with `.dll`.

## Device: hr's own

hr creates its own `VkInstance` and `VkDevice` (`hr::Device::create`) in the game's process. It does not use the
legacy renderer's device.

| | hr's own device | The legacy device |
|---|---|---|
| What hr requires | Vulkan 1.4, shader objects, robustness2 (null descriptors), extended dynamic state 3, descriptor indexing with update-after-bind, buffer device addresses; the mesh shader and maximal reconvergence when present (`hr/gpu.cpp`) | The legacy device (`renderer/vk_main.cpp` `create_device`) enables every core feature the GPU has, apart from robust buffer access, plus nearly the same extensions: swapchain, shader object, robustness2, extended dynamic state 3, maximal reconvergence, mesh shader, maintenance 5 and 7, provoking vertex, atomic float, stencil export, conditional rendering, calibrated timestamps, memory budget |
| Access from hr | `hr::Device` as the zoo uses it | Only through a new export of `ounce_renderer.so`: its device, queue, VMA allocator and loader. That is a `renderer/` interface hr would depend on, and the end state deletes `renderer/` |
| Comparing images | Through dumped images. The game side dumps with `debug.dump`, the hr side writes its trace in the zoo's format, and `tools/verify` compares them | Without readback, as two images on one device. This needs a shared queue or cross-queue synchronisation with the legacy back end's submissions |
| Isolation | A fault or a lost device in hr does not take the game's device with it. The validation layer sees only hr's calls | Validation mixes both renderers' messages |
| Cost | A second device's memory (hr's VMA heaps) and a second queue on the same GPU | None extra |

The choice is hr's own device. The verifier already compares dumped images, and hr's device requirements are met
without touching `renderer/`. When hr replaces the legacy renderer, hr's device becomes the only one, so nothing
here is throwaway. Revisit this if a later stage needs hr's image in the game's swapchain before the cut. That
interop is one image a frame, and it can go through an exported memory handle and a semaphore between the two
devices.

## Assets and the shader cache

| Input | Where hr reads it | Mark |
|---|---|---|
| RomFS | `hos_romfs_dir`, the folder the game itself mounts (`runtime/nn_fs.c`). `fs.overlay` and mods are not applied; hr reads the base files | C |
| Prepared texture store | `<game folder>/prepared/tex`, the store the game's back end uses, opened read-only by `hr::TexStore` | C |
| Shader archives | `hr::Assets::archive`, from the RomFS. The decompressed copies are kept in hr's cache folder | C |
| Translated SPIR-V | `hr::set_translation_cache(<cache>/spirv)`. The cache is keyed by hr's translation stamp, like the zoo's | C |
| hr's cache folder | `<game folder>/hr_cache`. It is separate from the zoo's `work/zoo/cache`, so a zoo run and a game run never write the same files | C |

The init loads the Model archive and the store's index to show that the files are reachable. It translates no
program yet.

## Threads and lifetime

- **Init.** At the first present, the patch loads the module and starts one host thread, "hr host init". That thread
  runs `hr_host_init`: the assets, the Model archive and the device. The game does not wait for it. The present
  thread only reads the state.
- **Status.** Every 600 presents, `hr_host_status` logs the state (not started, initialising, up or failed) and the
  validation layer's message counts.
- **Reads.** None of the game's memory and none of its objects. hr's only inputs are the files above.
- **Shutdown.** The run ends in `os_exit` (`_exit`), and the legacy renderer does not tear its device down either.
  hr's device and assets live until the process ends, and no teardown runs. If a later stage needs a clean
  validation report at exit (object leaks), add an exit hook to `runtime/game_hooks.h` and a `hr_host_shutdown`.

## Check it

- `ounce build oot` and `ounce test oot` pass with `hr.host=0`. No module is loaded and no hook is installed.
- With `hr.host=1 hr.host_validate=1` on the HF verify settings, the log shows hr up and 0 validation errors and
  warnings. Before and after the run, `journalctl -k | grep -ci "page fault"` is 0.
- `meson compile -C build/zoo zoo` and the zoo goldens are unaffected: no file of `hr/` changed.
