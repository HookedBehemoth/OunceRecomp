# The zoo

The zoo is a standalone executable and the reference implementation of the game's renderer. It loads the game's own
files (BFRES models, BNTX textures through the prepared store, BFSHA and SHARCB shader archives with their binaries),
runs the game's frame passes in the game's order with the game's programs, and compares each presented frame with a
golden image. It contains no recompiled game code, no NVN bridge and no player.

Each zoo function names the game function it reproduces (label and address) and the order and conditions it
reproduces. Every value the zoo does not yet compute as the game does carries a `STOPGAP(<id>)` tag; the register of
those ids is [zoo-inputs.md](zoo-inputs.md).

## Build and run

1. Configure once:

   ```sh
   meson setup --native-file renderer/meson/clang.ini -Dzoo=true build/zoo
   ```

2. Build:

   ```sh
   meson compile -C build/zoo zoo
   ```

3. Run from the repository root:

   ```sh
   build/zoo/zoo/zoo                        # the built-in model items (kItems in zoo/main.cpp)
   build/zoo/zoo/zoo Model/<file>.bfres.zs  # the given romfs models
   build/zoo/zoo/zoo --scene kokiri_day     # a scene
   ```

- `-Dzoo` is off by default, so a game's build never configures the zoo. `meson compile -C build/zoo zoo` builds only
  the zoo and what it links (the translator, Sirit, zstd's decoder), not `ounce_renderer.so`.
- The zoo needs `libvulkan` and `zlib` from the system.
- Defaults: `--romfs work/dump/romfs`, `--store work/oot/game/prepared/tex` (the prepared texture store that
  `ounce build` makes), `--goldens work/zoo/goldens`, `--out work/zoo/out`, `--slot 0` (the pass slot),
  `--cache work/zoo/cache`.

### Scenes

`--scene NAME` loads `games/oot/zoo/NAME.toml`, else the sample `games/oot/zoo/samples/NAME.toml`.

- A description (`zoo_static`, `zoo_anim`, `zoo_physics`, `zoo_shadows`) names a base map; the zoo places its kept
  actors from the Static and Dynamic bancs. Without a sample it uses the Sage Room capture's camera
  (`STOPGAP(capture-camera)`).
- A sample adds the view of a game frame: its `[capture]`, `[camera]`, `[environment]` and `[volume_fog]` tables.
  `tools/dump/sample_from_run.py` writes a sample from a capture run. The samples are `dekutree`, `hyrulefield_adult`,
  `hyrulefield_child`, `kakariko_child` and `kokiri_day`.

## Layout

| File | What |
|---|---|
| `zoo/main.cpp` | Arguments, the item loop, the sweep, the scene mode, the checks and the goldens |
| `zoo/png.*` | The RGBA8 PNG writer and reader |
| `zoo/scene.*` | `--scene`: a description or a sample; the bancs' kept actors as placed models; the effect locators and fog areas |
| `zoo/sheet.*` | `--sheet(s)`: contact-sheet pages, with a 5x7 bitmap font for the labels |
| `zoo/captured.*` | The A/B substitution inputs from a capture (`--captured-*`); test inputs, not part of the library |
| `zoo/render/reader.h` | A consuming reader over a file in memory, with NintendoWare strings and dictionaries |
| `zoo/render/romfs.*` | romfs files; `.zs` decompressed with the dictionaries from `Pack/ZsDic.pack.zs` |
| `zoo/render/assets.*` | The romfs, the external strings, the shader archives (parsed once, kept), the texture store |
| `zoo/render/bfres.*`, `bfsha.*`, `sharcb.*` | Ports of `tools/dump/bfres.py`, `bfsha.py` and `sharcb.py` |
| `zoo/render/byml.*` | BYML in both byte orders (bancs, bake files, effect files) |
| `zoo/render/meshlet.*` | Meshlet shapes decoded to triangles at load ([meshlets.md](meshlets.md)) |
| `zoo/render/select.*` | Program selection, a port of `tools/dump/program_select.py` |
| `zoo/render/texstore.*` | The prepared texture store (`ounce/tex/src/store.rs`) |
| `zoo/render/gpu.*` | The device: headless, shader objects, null descriptors, EDS3; VMA |
| `zoo/render/pool.*` | The pools' descriptor set and the storage-buffer window table that the translated programs read |
| `zoo/render/translate.*`, `gen_stamp.py` | Stage binaries to SPIR-V shader objects; the translation stamp |
| `zoo/render/model.*` | A model on the GPU: buffers, textures, the program per shape, vertex fetch, material block, state |
| `zoo/render/scene_inputs.*`, `gen_layouts.py` | The engine's blocks (camera, environment, shape, per view) and system textures; `layouts.h` from `tools/dump/block_layouts.json` |
| `zoo/render/palette.*` | The WorldParam and EnvPalette chain: palette values, the sun, exposure, the fog sets |
| `zoo/render/sky.*` | The sky: its parameter files, the sky LUT bake and the sky draw's blocks |
| `zoo/render/ambient.*` | The ambient record's sky SH and light block |
| `zoo/render/probes.*`, `bake.*` | The baked light probes (`gsys_user5`) and the baked AO and SH lightmaps (`gsys_user2`) |
| `zoo/render/shadows.*` | The sun cascades, the static depth shadow and the projection shadows |
| `zoo/render/terrain.*` | The terrain: tile selection, height and normal maps, its blocks |
| `zoo/render/foliage.*` | The foliage: placement files, the compute chain's blocks, the draw lists |
| `zoo/render/vfx.*`, `vfx_stopgap.h` | Vfx3 effect files, the TinyMT, the single-particle emitter's blocks |
| `zoo/render/renderer.*` | The frame: targets, the frame arena, the passes in the game's order, the draw binding, present and read back |
| `zoo/render/shaders/*.comp` | The zoo's own computes: the stand-in tonemap and the ZOO-ONLY passes (see [Exact checks](#exact-checks)) |

**The library boundary.** `zoo/render` (namespace `hr`) depends only on Vulkan, VMA, the translator, Sirit and zstd. It
does not depend on the zoo's `main`, the game, `runtime/` or `renderer/`. A host gives it a `Device` and calls:

- `Renderer::create`, `render` and `present`;
- `GpuModel::load` and `unload`;
- `SceneInputs`, which the host implements (`BlankScene` is the zoo's).

**Copied, not shared, from `renderer/`.** The translation settings come from `renderer/vk_shader.cpp`: `Code` and
`parse_bytes`, `Env`, `make_profile`, `host_info`, the vertex and fragment translation, and `finish`'s interface part.
`pool.cpp` follows `vk_pool.cpp`'s `make_set`, and the vertex fetch follows `vk_draw.cpp`'s `vertex_fetch`. They are
copied because those regions are stamped into the game's program cache (`renderer/meson/shader_stamp.py`). **When you
change the translation settings in `vk_shader.cpp`, make the same change in `zoo/render/translate.cpp`.** The binding
contract is [shader-contract.md](../direct/shader-contract.md).

## The checks and the goldens

Goldens live in `work/zoo/goldens`, not in git: they are renders of the game's assets, and the repository never holds
anything made from the game.

### Model items

For each item, the zoo does the following:

1. Load the model and frame its bounding box.
2. Render two frames and present the second.
3. Compare the frame byte for byte with `<goldens>/<item>.png`. When the golden is missing, the zoo records the frame
   as the golden. On a mismatch it writes `<item>.new.png` and `<item>.diff.png`, and the item fails.
4. Unload everything and check for leaks (VMA allocations, pool image ids, window ranges).

An item also fails when no fragment ran or when its coverage is outside 10-60%. The item's line gives the hash, the
load and render times, the draws, programs and textures, the pipeline statistics and the coverage.

### Scenes

The scene goldens are `scene_zoo_static`, `scene_kokiri_day`, `scene_dekutree` and `scene_hyrulefield_child`. For a
scene, the zoo does the following:

1. Render and present two frames.
2. Compare the two frames byte for byte. When they differ, the zoo writes `<out>/scene_<name>_frame0.png` and the scene
   fails.
3. Compare the second frame byte for byte with `<goldens>/scene_<name>.png`. When the golden is missing, the zoo
   records it. On a mismatch it writes `<goldens>/scene_<name>.new.png` and the scene fails.

The log line `scene <name>: the two frames: N pixels differ` and `scene <name>: the golden: N pixels differ` must
both say 0.

### Exact checks

The checks are exact: never loosen them, and never accept a near match. Two passes exist only to make the game's
run-to-run variation deterministic. Both are ZOO-ONLY: the game has no such pass.

- **The foliage list sort** (`shaders/list_sort.comp`, `renderer.cpp` `foliage_sort`, `foliage.cpp` `sort_specs`).
  The game fills the foliage lists with atomic appends, so their order changes from run to run. The sort orders each
  list between its last writer and its readers by the record content.
- **The ordered adds** (`shaders/slot_sum.comp`). The analyses (`sky_analyze`, `cube_map_probe_analyze`) add with float
  atomics. The zoo sums them in subgroup order instead.

### When you change the frame

1. Before each GPU run, record the kernel's page-fault count: `journalctl -k | grep -ci "page fault"`. After the run,
   check that it has not grown.
2. Run with `--validate` and check that validation reports no errors.
3. Run the four scenes and the model items. Every check must report 0 pixels.
4. Regenerate goldens only for a change meant to change the image:
   1. Move the current set to `work/zoo/goldens_<name>`.
   2. Run the zoo; it records the missing goldens.
   3. Run it again; every check must pass.
5. Leave no `.new.png` or `_frame0.png` files in `work/zoo/goldens`.

### Comparing with the game

- `python3 -I work/handover/tools/sample_vs_game.py <sample>` compares a sample's frame with the game's, with the
  game-only mask (`game_only_mask.py`) leaving out Link and Navi.
- `python3 -I work/handover/tools/zoo_vs_game.py` compares the Sage Room scene with its capture.
- `python3 -I work/handover/tools/vfx_blocks_cmp.py` checks the output of `--vfx-blocks` against a block dump.

## Debug switches

### Run modes

| Switch | What |
|---|---|
| `--validate` | Enable `VK_LAYER_KHRONOS_validation`; errors fail the run |
| `--scene NAME` | Render a scene (see [Scenes](#scenes)) |
| `--scene-limit N`, `--scene-only PREFIX` | Place only the first N actors, or only those whose name starts with PREFIX (repeatable) |
| `--sweep [N\|all]`, `--sweep-filter TEXT`, `--sweep-limit N`, `--sweep-after MODEL`, `--seconds S`, `--png` | Every model of `romfs/Model`, a row each in `work/zoo/out/sweep.tsv`. A crash restarts the zoo with `--sweep-after` |
| `--sheets`; `--sheet NAME --sheet-filter PREFIX`, `--sheet-every N`, `--sheet-grid CxR`, `--sheet-zoom F` | Contact sheets in `work/zoo/out/sheets` |
| `--vfx-dump NAME` | Print the Vfx3 loader's view of an effect file; no GPU |
| `--vfx-blocks FILE [--vfx-time T]` | Write the single-particle emitters' per-draw blocks as hex and exit before the GPU |
| `--cache DIR`, `--no-cache` | The archive, SPIR-V and shader-binary caches |

### Inputs

| Switch | What |
|---|---|
| `--palette NAME`, `--world NAME` | Another EnvPalette or WorldParam (default `KokiriForest_Noon` and `KokiriForest_Child`) |
| `--sun I`, `--sun-dir X,Y,Z` | Override the sun's intensity or direction of travel |
| `--slot N` | The pass slot for the model items |
| `--no-captured-ambient` | No effect: the ambient now comes from the game's files |

### Passes off (A/B tests)

`--no-bloom`, `--no-dof`, `--no-smaa`, `--no-shadows`, `--no-static-shadow` (or `--static-shadow`),
`--no-projection-shadow`, `--no-volume-fog`, `--no-terrain`, `--no-foliage`, `--no-env-cube`, `--no-bake`,
`--no-probes`, `--no-xlu` and `--skip-shape NAME` (repeatable) each leave out one part of the frame.
`--bakeable-cascades` draws the Bakeable casters into the cascades. `--flat-normals` replaces the normal maps with a
flat normal. `--standin` also runs the stand-in tonemap (`shaders/tonemap.comp`) and reports its distance from the
game's programs.

### Dumps

| Switch | What |
|---|---|
| `--dump-draws` | `<out>/scene_<name>_draws.txt`: each scene draw's program, state and blocks |
| `--dump-depth` | `<out>/scene_<name>_depth.f32` (float32, W x H, top row first) |
| `--dump-bloom` | The intermediate targets as texdump files under `<out>/bloom/`: the bloom levels, the cascades, the static map, the water targets, the SMAA images, the fog volumes and noise |
| `--tie-mark` | `<out>/scene_<name>_ties.png`: the pixels where foliage draw order decides the colour; a diagnostic, not a check |

### Capture substitutions (scene mode)

These replace zoo inputs with a capture's, to find which input makes a difference. They are test inputs, not
stopgaps.

| Switch | What |
|---|---|
| `--captured-env` | The capture's environment block |
| `--captured-systex DIR` | The system textures of a `debug.texdump` capture (`DIR/systex.tsv` from `work/handover/tools/systex_map.py`) |
| `--captured-shape FILE`, `--captured-material FILE` | The game's per-draw c4 and c5 bytes (`work/handover/tools/captured_blocks.py`) |
| `--captured-storage FILE` | Named blocks and storage buffers (`work/handover/tools/captured_storage.py`) |

## Environment variables

| Variable | What |
|---|---|
| `ZOO_NO_LIST_SORT=1`, `ZOO_NO_ORDERED_ADDS=1` | Turn off the ZOO-ONLY passes; the checks are then no longer exact |
| `ZOO_PATCH=block:0xA-0xB,...` | Copy those byte ranges of `gsys_context`, `gsys_environment` or `gsys_scene_material` from the `--captured-storage` entry `cap_<block>` |
| `ZOO_DUMP_STAGES=DIR` | Write each translated stage as `DIR/<code key>.bin` |
| `HR_DUMP_SPIRV=DIR` | Write each translated stage's SPIR-V as `DIR/<code key>.spv` |
| `ZOO_SHORT_BLOCKS=1` | Report a bank the program reads past its bytes |
| `ZOO_SKY_BLOCKS=1` | Print the sky's blocks |
| `ZOO_FOG_SCX_DUMP=FILE` | Write the volume fog's SceneContext as bound |
| `ZOO_UBOCTX_DUMP=FILE`, `ZOO_FOLIAGE_DUMP=FILE` | Write the foliage UboCtx as built, or the foliage's fixed buffer as the last frame left it |
| `ZOO_NO_VFX=1` | Leave out the vfx draws |
| `ZOO_VFX_ONLY=TEXT` | Draw only the vfx draws whose name contains TEXT |
| `ZOO_VFX_DBG=c\|d` | Vfx draws without culling (`c`) or without the depth test (`d`) |
| `ZOO_VFX_BLACK=y\|t` | Vfx draws read black for every system texture (`y`) or for their own textures (`t`) |
| `ZOO_VFX_REFL=1`, `ZOO_VFX_MESH=1`, `ZOO_VFX_C13=1` | Print each vfx draw's reflected slots, its mesh streams, or its c13 |
| `ZOO_VFX_CB_DUMP=PREFIX` | Write each vfx pass's Context and Env blocks as bound |
| `ZOO_SWEEP_CRASH=MODEL` | Raise SIGSEGV in that model, to test the sweep's restart |
