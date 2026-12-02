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

`--scene NAME` loads `games/oot/zoo/NAME.toml`, else the sample `games/oot/zoo/samples/NAME.toml`. A description names a base map,
and the library places its kept actors (`hr/map.cpp`). A sample adds the view of one game frame
(`tools/dump/sample_from_run.py` writes it from a capture run).

## The library boundary

Each file's head comment says what it holds; `docs/graphics/` pages say which game function it reproduces.

- `hr/` depends on Vulkan 1.4, VMA, the translator, Sirit, zstd and `libs/`. It includes nothing of the game, `runtime/`,
  `renderer/` (except `vk_spv_late`, `vk_barrier` and `api/nvn_api.h`) or `zoo/`. A host links `hr_dep` (`hr/meson.build`).
- **In `hr/`:** what a build inside the game also needs: file formats, the rules from files to draws, and the frame.
- **In `zoo/`:** arguments, scene descriptions and samples, captured test inputs, checks, goldens, sheets and dumps.
- Still in `zoo/main.cpp`: filling `BlankScene`, making the map's parts (`run_scene`), and the effect draws from the ELink
  users. Move a piece into `hr/` when you next change it.

Vulkan: only a 1.4 GPU is taken. Every core feature is on but `robustBufferAccess` and `dynamicRenderingLocalRead` (with local
read, validation warns for each fragment output without an attachment, which the game's programs have by design).
`VK_EXT_shader_object`, robustness2 and extended dynamic state 3 are required; mesh shaders and maximal reconvergence are not.

**Copied, not shared, from `renderer/`.** The translation settings come from `renderer/vk_shader.cpp`: `Code` and
`parse_bytes`, `Env`, `make_profile`, `host_info`, the vertex and fragment translation, and `finish`'s interface part.
`pool.cpp` follows `vk_pool.cpp`'s `make_set`, and the vertex fetch follows `vk_draw.cpp`'s `vertex_fetch`. They are
copied because those regions are stamped into the game's program cache (`renderer/meson/shader_stamp.py`). **When you
change the translation settings in `vk_shader.cpp`, make the same change in `hr/translate.cpp`.** The binding
contract is [shader-contract.md](../direct/shader-contract.md).

## The checks and the goldens

Goldens live in `work/zoo/goldens`, not in git: they are renders of the game's assets, and the repository never holds
anything made from the game.

- **Model items:** the second of two frames must equal `<goldens>/<item>.png` byte for byte. A missing golden is recorded; a
  mismatch writes `<item>.new.png` and `.diff.png`. An item also fails when it leaks, when no fragment ran, or when its
  coverage is outside its limits (`kCoverOfBoxMin`, `kCoverMax`).
- **Scenes:** the two frames must be equal, and the second must equal `<goldens>/scene_<name>.png`. Both log lines must say 0
  pixels. A mismatch writes `<out>/scene_<name>_frame0.png` or `<goldens>/scene_<name>.new.png`.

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

- **The scoreboard.** `work/venv/bin/python -I tools/verify/verify.py score` runs each scene of `tools/verify/scoreboard.json` that
  has a capture and compares every target in pass order. It prints the change; `--write` records it in
  [scoreboard.md](scoreboard.md). `--zoo DIR` scores existing outputs (made with `--dump-bloom --trace`).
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
| `--drawset FILE`, `--isolate FILE` | The game's draw set, or its value of each wrong word (both written by `verify.py`) |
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
| `ZOO_FOLIAGE_DUMP=FILE` | Write the foliage's fixed buffer as the last frame left it |
| `ZOO_NO_VFX=1` | Leave out the vfx draws |
| `ZOO_VFX_ONLY=TEXT` | Draw only the vfx draws whose name contains TEXT |
| `ZOO_VFX_DBG=c\|d` | Vfx draws without culling (`c`) or without the depth test (`d`) |
| `ZOO_VFX_BLACK=y\|t` | Vfx draws read black for every system texture (`y`) or for their own textures (`t`) |
| `ZOO_VFX_REFL=1`, `ZOO_VFX_MESH=1`, `ZOO_VFX_C13=1` | Print each vfx draw's reflected slots, its mesh streams, or its c13 |
| `ZOO_VFX_CB_DUMP=PREFIX` | Write each vfx pass's Context and Env blocks as bound |
| `ZOO_PIXEL_PROBE=X,Y`, `ZOO_INDIRECT_LOG=1` | Log one pixel's values, or the indirect draws |
| `HR_VFX_DRAWS=...`, `HR_CULL_LOG=FILE` | Log the effect draws, or the culling |
| `HR_CULL_FRAME_OFF`, `HR_JOBS_FRAME_OFF`, `HR_JOBS_CULL_OFF`, `HR_PASS_CULL_OFF`, `HR_CASCADE_CULL_OFF`, `HR_INST_OCC_OFF` | Turn off one part of hr's culling or job code (A/B) |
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

