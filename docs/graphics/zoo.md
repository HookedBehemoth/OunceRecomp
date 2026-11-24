# The zoo

The zoo is a standalone executable for iterating on the native renderer. It loads the game's own files (BFRES models,
BNTX textures through the prepared store, BFSHA shader archives with their shader binaries), renders them with the
renderer library in `zoo/render/`, and compares each presented frame with a golden image. It contains no game code,
no recompiled code, no NVN bridge, no player and no map.

## Build and run

```sh
meson setup --native-file renderer/meson/clang.ini -Dzoo=true build/zoo    # once
meson compile -C build/zoo zoo                                             # clean ~26 s, one file ~2 s
build/zoo/zoo/zoo                     # the built-in items; or pass romfs paths: Model/<file>.bfres.zs ...
build/zoo/zoo/zoo --validate          # with VK_LAYER_KHRONOS_validation; errors fail the run
```

- `-Dzoo` is off by default, so a game's build never configures the zoo. `meson compile ... zoo` builds only the zoo and
  what it links (the translator, Sirit, zstd's decoder), not `ounce_renderer.so`.
- Run it from the repository root. Defaults: `--romfs work/dump/romfs`, `--store work/oot/game/prepared/tex` (the
  prepared texture store that `ounce build` makes), `--goldens work/zoo/goldens`, `--slot 0` (the pass slot).
- It needs `libvulkan` and `zlib` from the system.

For each item, the loop does the following:

1. Load the model.
2. Render two frames and present the second.
3. Hash the RGBA8 frame (FNV-1a 64).
4. Compare it byte for byte with `<goldens>/<item>.png`. When the golden is missing, the frame is recorded as the
   golden. On a mismatch the zoo writes `<item>.new.png` and `<item>.diff.png` and the item fails.
5. Unload everything.

Each item's line gives:

- the hash and the load time, split into parse, archive, textures and translation;
- the render and present time;
- the draws, programs and textures;
- the pipeline statistics: vertex shader invocations, clipped primitives and fragment shader invocations;
- the pixels covered (not the clear colour);
- a `LEAK` flag when VMA allocations, pool image ids or window ranges differ from before the item.

**Goldens live in `work/`, not in git.** They are renders of the game's assets, and the repository never holds anything
made from the game (`.gitignore`).

## Layout

| File | What |
|---|---|
| `zoo/main.cpp`, `zoo/png.*` | the loop, the goldens, the RGBA8 PNG writer and reader |
| `zoo/render/reader.h` | a consuming reader over a file in memory, with NintendoWare strings and dictionaries |
| `romfs.*` | romfs files, `.zs` decompressed with the dictionaries from `Pack/ZsDic.pack.zs` (SARC) |
| `assets.*` | the romfs, the external strings, the shader archives (parsed once, kept), the texture store |
| `bfres.*`, `bfsha.*` | ports of `tools/dump/bfres.py` and `bfsha.py` |
| `select.*` | port of `tools/dump/program_select.py` ([program-selection.md](program-selection.md)) |
| `texstore.*` | the prepared texture store (`ounce/tex/src/store.rs`; the format `renderer/vk_assets.cpp` reads) |
| `gpu.*` | the device: headless, every core feature but robust buffer access, shader objects, null descriptors, EDS3; VMA |
| `pool.*` | the pools' descriptor set and the storage-buffer window table that the translated programs read |
| `translate.*` | stage binaries to SPIR-V shader objects (copied from `renderer/vk_shader.cpp`, see below) |
| `model.*` | a model on the GPU: buffers, textures, the program per shape, vertex fetch, material block, state |
| `scene_inputs.*` | the interface for what the files do not give, and the placeholder |
| `renderer.*` | the targets, the frame arena, the draw binding, present and read back |

**The library boundary.** `zoo/render` (namespace `hr`) depends only on Vulkan, VMA, the translator, Sirit and zstd. It
does not depend on the zoo's `main`, the game, `runtime/` or `renderer/`. A host gives it a `Device` and calls:

- `Renderer::create` / `render` / `present`;
- `GpuModel::load` / `unload`;
- `SceneInputs`, which the host implements.

To link it into the game later, `Device` would be made from the host's own instance, device and queue, rather than
created by the library.

**Copied, not shared, from `renderer/`.** The translation settings come from `renderer/vk_shader.cpp`: `Code` and
`parse_bytes`, `Env`, `make_profile`, `host_info`, the vertex and fragment translation, and `finish`'s interface part.
`pool.cpp` follows `vk_pool.cpp`'s `make_set`, and the vertex fetch follows `vk_draw.cpp`'s `vertex_fetch`. They are
copied because those regions are stamped into the game's program cache (`renderer/meson/shader_stamp.py`), and they
read the back end's globals. **A change to the translation settings in `vk_shader.cpp` must be made in
`zoo/render/translate.cpp` too.** The binding contract is [shader-contract.md](../direct/shader-contract.md).

## How a draw is bound

- **Program.** Chosen per shape for the pass slot by the ported selection. Its vertex and fragment binaries from the
  archive are translated as the game's back end translates them.
- **Uniform blocks.** A block at location L of a stage is that stage's c(3+L), through the program's own location
  table. `gsys_material` is the archive's default data with the BFRES shader params over it, placed by the reflected
  member offsets. A texture SRT becomes two rows of a 2x4 matrix (G3d's Maya formula, ASSUMED).
- **Samplers.** A sampler at location L puts its handle (image id | sampler id << 20) at c2 + 0x20 + 8L.
- **Storage buffers.** A storage buffer at location L puts its guest address and size at c0's table, entry L. The
  frame arena is mapped in the window table, so every storage buffer has a guest address.
- **c1 and other banks.** c1 holds the program's constants. Any bank nothing provides reads a zeroed 64 KB.
- **Vertices.** Every attribute is fetched as UINT, and its conversion code is pushed. An unset attribute reads
  (0, 0, 0, 1).
- **Targets.** B10G11R11 colour and D32 depth at 640x360. The viewport is y-flipped. Cull, depth test, depth write and
  depth compare come from the render infos. Blending is off (opaque only).
- **Present.** The colour target is blitted to RGBA8 and read back.

## What is placeholder (slice 1)

- **`PlaceholderScene`.** These blocks are zero-filled, at the sizes the game binds:
  - `gsys_context` (camera), `gsys_environment`, `gsys_scene_material`, `gsys_shape` (world matrix) and
    `gsys_skeleton`;
  - every storage buffer (64 KB each);
  - every `gsys_*` system texture reads a white 1x1.

  With a zero camera every vertex lands on one point and every triangle is clipped. **The frame is the clear colour
  (black) for every item**, so the three goldens are identical. The statistics show the draws ran: vertex invocations
  equal the vertex counts, fragment invocations are 0.

  The RE results (`tools/dump/block_layouts.json`, [blocks-camera.md](blocks-camera.md),
  [blocks-environment.md](blocks-environment.md)) plug in as another `SceneInputs`.
- **Samplers.** Every texture uses one default sampler (linear, repeat, all mips). The BFRES sampler records are not
  read yet.
- **`srt3d` params** keep the archive default. `texsrt` modes other than Maya are taken as Maya.
- **Scope.** Static, non-skinned, non-meshlet `Model/model` shapes, LOD 0, opaque. Other shapes are skipped with a note.
- **Programs.** Translated per model load and destroyed at unload. There is no program cache.
