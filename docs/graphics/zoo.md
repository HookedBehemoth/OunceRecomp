# The renderer library and the zoo

The renderer library (`hr/`, namespace `hr`, static library `hookshot_render`) is the reference implementation of the
game's renderer on Vulkan 1.4. It loads the game's own files (BFRES models, BNTX textures through the prepared store,
BFSHA and SHARCB shader archives with their binaries) and runs the game's frame passes in the game's order with the
game's programs.

The zoo (`zoo/`) is a standalone executable that tests the library: it reads the arguments, the scene descriptions and
the samples, drives the library, and compares each presented frame with a golden image. Neither contains recompiled
game code, the NVN bridge or a player.

Each library function names the game function it reproduces (label and address) and the order and conditions it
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

- `-Dzoo` is off by default, so a game's build never configures the library or the zoo. `meson compile -C build/zoo zoo`
  builds only the zoo and what it links (the library, the translator, Sirit, zstd's decoder), not `ounce_renderer.so`.
- The library needs `libvulkan` from the system, and a GPU and driver with Vulkan 1.4. The zoo also needs `zlib`.
- After you move or rename library files, run `meson setup --reconfigure build/zoo`.
- Defaults: `--romfs work/dump/romfs`, `--store work/oot/game/prepared/tex` (the prepared texture store that
  `ounce build` makes), `--goldens work/zoo/goldens`, `--out work/zoo/out`, `--slot 0` (the pass slot),
  `--cache work/zoo/cache`.

### Scenes

`--scene NAME` loads `games/oot/zoo/NAME.toml`, else the sample `games/oot/zoo/samples/NAME.toml`.

- A description (`zoo_static`, `zoo_anim`, `zoo_physics`, `zoo_shadows`) names a base map; the library places its kept
  actors from the Static and Dynamic bancs (`hr/map.cpp`). Without a sample it uses the Sage Room capture's camera
  (`STOPGAP(capture-camera)`).
- A sample adds the view of a game frame: its `[capture]`, `[camera]`, `[environment]` and `[volume_fog]` tables.
  `tools/dump/sample_from_run.py` writes a sample from a capture run. The samples are `dekutree`, `hyrulefield_adult`,
  `hyrulefield_child`, `kakariko_child` and `kokiri_day`.

## Layout

### The zoo (`zoo/`): test orchestration

| File | What |
|---|---|
| `zoo/main.cpp` | Arguments, the item loop, the sweep, the scene mode, the checks and the goldens |
| `zoo/png.*` | The RGBA8 PNG writer and reader |
| `zoo/scene.*` | `--scene`: the TOML of a description or a sample; it asks the library for the map (`hr/map.h`) |
| `zoo/sheet.*` | `--sheet(s)`: contact-sheet pages, with a 5x7 bitmap font for the labels |
| `zoo/captured.*` | The A/B substitution inputs from a capture (`--captured-*`); test inputs, not part of the library |

### The library (`hr/`)

| File | What |
|---|---|
| `hr/reader.h` | A consuming reader over a file in memory, with NintendoWare strings and dictionaries |
| `hr/romfs.*` | romfs files; `.zs` decompressed with the dictionaries from `Pack/ZsDic.pack.zs` |
| `hr/assets.*` | The romfs, the external strings, the shader archives (parsed once, kept), the texture store |
| `hr/bfres.*`, `bfsha.*`, `sharcb.*` | Ports of `tools/dump/bfres.py`, `bfsha.py` and `sharcb.py` |
| `hr/byml.*` | BYML in both byte orders (bancs, bake files, effect files) |
| `hr/meshlet.*` | Meshlet shapes decoded to triangles at load ([meshlets.md](meshlets.md)) |
| `hr/select.*` | Program selection, a port of `tools/dump/program_select.py` |
| `hr/texstore.*` | The prepared texture store (`ounce/tex/src/store.rs`) |
| `hr/gpu.*` | The Vulkan 1.4 device: headless, shader objects, null descriptors, EDS3; VMA |
| `hr/pool.*` | The pools' descriptor set and the storage-buffer window table that the translated programs read |
| `hr/translate.*`, `gen_stamp.py` | Stage binaries to SPIR-V shader objects; the translation stamp |
| `hr/model.*` | A model on the GPU: buffers, textures, the program per shape, vertex fetch, material block, state |
| `hr/map.*` | A map from the romfs: the bancs' kept actors as placed models (Presence flags, the pre-actor rule), the effect locators and fog areas, the GameBancParam chain's settings (static depth shadow, terrain scenes, projection shadow B, SSAO); the world offset rule |
| `hr/scene_inputs.*`, `gen_layouts.py` | The engine's blocks (camera, environment, shape, per view) and system textures; `layouts.h` from `tools/dump/block_layouts.json` |
| `hr/palette.*` | The WorldParam and EnvPalette chain: palette values, the sun, exposure, the fog sets |
| `hr/sky.*` | The sky: its parameter files, the sky LUT bake and the sky draw's blocks |
| `hr/ambient.*` | The ambient record's sky SH and light block |
| `hr/probes.*`, `bake.*` | The baked light probes (`gsys_user5`) and the baked AO and SH lightmaps (`gsys_user2`) |
| `hr/shadows.*` | The sun cascades, the static depth shadow and the projection shadows |
| `hr/terrain.*` | The terrain: tile selection, height and normal maps, its blocks |
| `hr/foliage.*` | The foliage: placement files, the compute chain's blocks, the draw lists |
| `hr/vfx.*`, `vfx_stopgap.h` | Vfx3 effect files, the TinyMT, the single-particle emitter's blocks |
| `hr/renderer.*` | The frame: targets, the frame arena, the passes in the game's order, the draw binding, present and read back |
| `hr/shaders/*.comp` | The library's own computes: the stand-in tonemap and the ZOO-ONLY passes (see [Exact checks](#exact-checks)) |

### The library boundary

`hr/` depends only on Vulkan 1.4, VMA, the translator, Sirit and zstd. It includes nothing from `zoo/`, the game,
`runtime/` or `renderer/` (except `renderer/vk_spv_late.*`, which it compiles in). `hr/meson.build` defines `hr_dep`;
a host links it and includes the headers as `"hr/<name>.h"`. A host gives the library a `Device` and calls:

- `load_map`, with the actors to keep, the game flags and the pre-actor judge points (`MapQuery`);
- `Renderer::create`, `render` and `present`;
- `GpuModel::load` and `unload`;
- `SceneInputs`, which the host implements (`BlankScene` is the library's).

What belongs where:

- **`hr/`:** everything a build inside the game also needs: file formats, the rules that turn the game's files into
  draws, and the frame.
- **`zoo/`:** arguments, descriptions and samples, captured state inputs, checks, goldens, sheets and dumps.

Scene assembly is not yet moved: `zoo/main.cpp` still fills `BlankScene` from the palette, the sky files and the map
(`main`), creates the map's models, terrain, foliage, bake and probes (`run_scene`), and builds the vfx draws from the
ELink users. Move a piece into `hr/` when you next change it.

### Vulkan 1.4

- `Device::create` asks for API 1.4 and takes only a 1.4 GPU. VMA and the library's own shaders
  (`glslangValidator --target-env vulkan1.4`) use the same version.
- The device enables every core feature that the GPU reports, except `robustBufferAccess` and
  `dynamicRenderingLocalRead`. The library doesn't use local read; with it on, the validation layer warns for each
  fragment output without a colour attachment, which the game's programs have by design.
- These stay extensions, because 1.4 doesn't include them: `VK_EXT_shader_object`, `VK_KHR_robustness2` (or the `EXT`
  one), `VK_EXT_extended_dynamic_state3`, `VK_KHR_shader_maximal_reconvergence` (optional) and `VK_EXT_mesh_shader`
  (optional).
- The translated programs keep the SPIR-V version that the translation settings copied from `renderer/` give.

**Copied, not shared, from `renderer/`.** The translation settings come from `renderer/vk_shader.cpp`: `Code` and
`parse_bytes`, `Env`, `make_profile`, `host_info`, the vertex and fragment translation, and `finish`'s interface part.
`pool.cpp` follows `vk_pool.cpp`'s `make_set`, and the vertex fetch follows `vk_draw.cpp`'s `vertex_fetch`. They are
copied because those regions are stamped into the game's program cache (`renderer/meson/shader_stamp.py`). **When you
change the translation settings in `vk_shader.cpp`, make the same change in `hr/translate.cpp`.** The binding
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

### Acceptance

The game's own output is the target. The goldens are snapshots of the zoo's own output, not a target.

- **The scoreboard.** `work/venv/bin/python -I tools/verify/verify.py score` runs the zoo for each scene with an
  unprobed reference capture (`tools/verify/scoreboard.json`: `hyrulefield_child` on `verify_hf_batch15`,
  `seed_kokiri_day` on `verify_seed_kokiri_day`, `seed_dekutree` on `verify_seed_dekutree`, `hyrulefield_adult` on
  `verify_hyrulefield_adult`). It compares every target in pass order, plus the Hyrule Field scene regions. It prints
  the delta against the last recorded entry, and `--write` records the entry in
  [scoreboard.md](scoreboard.md). `--zoo DIR` scores existing zoo outputs (`DIR/<scene>`, from
  `--dump-bloom --trace`).
- **A capture can't be reproduced by running its recipe again.** Even with `input.fixed_step` and `debug.seed`, the
  scene finishes loading at a different present from run to run. For example, the Water Temple's first effect sets
  were made at present 278 in one run and at present 291 in the next. So at the dumped present, the game state that
  depends on game time differs: the wind, the water simulation and the drawn programs. Each scene's sample
  (`sample_from_run.py`) must come from the same run as its capture. If you recapture a scene, regenerate its sample.
- **A change is accepted on its scoreboard delta:** per target that moved, before → after. No target may get worse,
  unless the report explains the worsening (for example, a wrong value that hid a later error).
- **The goldens** are a side-effect check only. After an accepted change, `tools/verify/gold.sh <name> --accept`
  replaces the scene goldens that moved and keeps each replaced one in `work/zoo/goldens_prev`. Report them only when
  a scene moved that the change should not have touched, or to show that a refactor is neutral (0 pixels). Scenes
  without a capture (`zoo_static`, `kokiri_day`, `dekutree`) are side-effect checks only.

### When you change the frame

1. Before and after each GPU run, check the kernel log:
   `journalctl -k --since "-5min" | grep -ci "page fault\|gpu reset\|ring .* timeout\|VRAM is lost"` must print 0.
2. Run with `--validate` and check that validation reports no errors.
3. Run `verify.py score` and report the delta (see "Acceptance").
4. Run `tools/verify/gold.sh <name>`: every scene the change should not touch must report 0 pixels. After the
   scoreboard is accepted, run it with `--accept`.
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
| `HR_FSPROBE=<fs key>:<N>=<opcode>[,...]`, `HR_FSPROBE_IR=FILE` | The shader value probe (below); `HR_FSPROBE_IR` writes the probed stage's IR before the probe |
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

## The shader value probe

The probe writes up to three IR values of one fragment stage to its colour target 0, in every draw of that stage, in
place of the stage's own colour. Compare the same values in the zoo and the game to find the first operand that
differs. It is `HR_FSPROBE` in the zoo and `debug.fsprobe` in the game, with the same spec:
`<fs code key hex>:<N>=<opcode>[,<N>=<opcode>[,<N>=<opcode>]]`. One value is written as (v, v, v, 1); two or three
as (v0, v1, v2 or 0, 1). The code is `third_party/eden/shader_recompiler/ir_opt/value_probe.h`.

1. Dump the stage's IR from a zoo run with any spec for that key (for example `<key>:1=None`) and
   `HR_FSPROBE_IR=FILE`. In the game, set `debug.spvdump=DIR` as well; the IR goes to `DIR/<key>.ir`.
2. Pick the values in the dump. N is the `%N` that `IR::DumpProgram` prints, and the opcode is the name after `=`,
   for example `%537 = FPAdd32`. The probe refuses a number whose opcode differs, so a spec cannot silently probe
   another value when the two translations differ. Only F32 and U32 values qualify (a U32 is written as its bits).
   Follow `Identity` to its source and probe the source.
3. Run the zoo with the spec, `--validate` and `--dump-bloom`, and check the values against what the CPU expects.
   The log line `HR_FSPROBE: ... probed: ...` names what was written.
4. Run the game with `debug.fsprobe` and the standard settings of the sample's capture. Read the target the stage
   writes in the pass dump right after the stage's pass (`work/zoo/probe_game.py <run> <zoo out>` does this for the
   curb FS).

Caveats:

- The game's scene colour target is R11G11B10F: unsigned, with 6 or 5 mantissa bits. A negative value reads as 0,
  so probe its negation (for example `FPNeg32` of a view depth). The zoo's targets are float16.
- A probed value written in a block that does not run leaves its channel unwritten there.
- Later passes still blend on the target, and the probed colour feeds every pass that reads it, the exposure
  readbacks among them. Values that depend on those readbacks differ in a probed game run's later frames.
- The probed colour also reaches later frames through the previous frame's scene colour, in both renderers. So a value
  that depends on earlier frames changes with the spec: the rock FS `f39934ecaff85634`'s `%9236` read 0.018 and 0.025
  at one zoo pixel, and 0.069 and 0.042 on the game's left rock, in two runs that probed it with different
  companions. Constants (cbuf words), texture samples at the mesh's own coordinates and storage loads do not depend
  on earlier frames, and they probe the same in every run. Compare a frame-dependent value only between the zoo and
  the game runs of one spec. A `Phi` cannot be probed; an operand of a `Phi` holds that operand's register on paths
  that do not define it, so read it only at pixels whose block defines it.
- The probed program is neither read from nor written to the program cache, in both renderers. Changing the
  translator's files changes the game's shader stamp, so the game's program cache translates again once.

