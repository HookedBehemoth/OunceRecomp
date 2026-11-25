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
build/zoo/zoo/zoo --standin           # also run the stand-in tonemap and report how far it is from the game's programs
build/zoo/zoo/zoo --no-xlu            # skip translucent shapes (an A/B test)
build/zoo/zoo/zoo --skip-shape NAME   # skip the shape NAME (repeatable; an A/B test; items only, not the sweep)
build/zoo/zoo/zoo --palette NAME --world NAME   # another EnvPalette / WorldParam (default KokiriForest_Noon / KokiriForest_Child)
build/zoo/zoo/zoo --sweep [--sweep-filter TEXT] [--sweep-limit N] [--validate] [--png]   # every model: a census
build/zoo/zoo/zoo --sheets            # the standard contact sheets: work/zoo/out/sheets/{humanoids,creatures,items,objects}_NN.png
build/zoo/zoo/zoo --sheet NAME --sheet-filter PREFIX [--sheet-filter PREFIX ...] [--sheet-every N] [--sheet-grid CxR] [--sheet-zoom F]
build/zoo/zoo/zoo --scene zoo_static [--dump-draws] [--captured-env] [--scene-limit N]   # the in-game zoo scene, the capture's camera
build/zoo/zoo/zoo --scene dekutree [--scene-only PREFIX ...] [--dump-depth]   # a sample (games/oot/zoo/samples/*.toml), slice 17
python3 -I work/handover/tools/sample_vs_game.py dekutree   # the sample's frame against the game's (and the game-only mask)
build/zoo/zoo/zoo --scene zoo_static --no-bake   # without the base map's baked AO / SH lightmaps (slice 13)
build/zoo/zoo/zoo --scene kokiri_day --no-tie-mark   # without the foliage tie mark: foliage pixels compared like the rest (slice 46)
build/zoo/zoo/zoo --no-dof              # without the depth of field (slice 13)
build/zoo/zoo/zoo --scene zoo_static --dump-depth   # also <out>/scene_<name>_depth.f32 (float32 W x H, top row first)
build/zoo/zoo/zoo --scene zoo_static [--captured-systex DIR] [--captured-shape FILE] [--captured-material FILE]   # substitution tests (slice 10)
python3 -I work/handover/tools/zoo_vs_game.py blocks_sage work/zoo/out zoo_static <drawseq output>   # against the game's frame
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
| `zoo/scene.*` | `--scene`: a games/oot/zoo/*.toml description or a samples/*.toml, the base map's kept actors (Static and Dynamic bancs, models by the actor packs' ModelInfo) as placed models |
| `zoo/sheet.*` | `--sheet(s)`: contact-sheet pages, a 5x7 bitmap font for the labels |
| `zoo/render/reader.h` | a consuming reader over a file in memory, with NintendoWare strings and dictionaries |
| `romfs.*` | romfs files, `.zs` decompressed with the dictionaries from `Pack/ZsDic.pack.zs` (SARC) |
| `assets.*` | the romfs, the external strings, the shader archives (parsed once, kept), the texture store |
| `bfres.*`, `bfsha.*` | ports of `tools/dump/bfres.py` and `bfsha.py` |
| `meshlet.*` | meshlet shapes decoded to triangles at load ([meshlets.md](meshlets.md)) |
| `select.*` | port of `tools/dump/program_select.py` ([program-selection.md](program-selection.md)) |
| `texstore.*` | the prepared texture store (`ounce/tex/src/store.rs`; the format `renderer/vk_assets.cpp` reads) |
| `gpu.*` | the device: headless, every core feature but robust buffer access, shader objects, null descriptors, EDS3; VMA |
| `pool.*` | the pools' descriptor set and the storage-buffer window table that the translated programs read |
| `translate.*` | stage binaries to SPIR-V shader objects (copied from `renderer/vk_shader.cpp`, see below) |
| `model.*` | a model on the GPU: buffers, textures, the program per shape, vertex fetch, material block, state |
| `scene_inputs.*` | the interface for what the files do not give, and the placeholder |
| `byml.*` | BYML in both byte orders (`YB` bancs, `BY` bake files) as a tree |
| `bake.*` | a map's baked AO and SH lightmaps (`Bake/Scene/*.bkres.zs`): textures in the pools, `gsys_user2` records |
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

## Scene inputs (slice 2)

`BlankScene` (`zoo/render/scene_inputs.*`) fills what the engine writes in the game. Its offsets come from
`tools/dump/block_layouts.json` through `zoo/render/gen_layouts.py`, which the build runs to make `layouts.h`; no offset
is hand-copied. The values follow [blocks-camera.md](blocks-camera.md) and [blocks-environment.md](blocks-environment.md):

- **Camera (`gsys_context`).**
  - m0, and m4 = m0: view, view-projection, projection and inverse view.
  - m1 depth scalars, m2 sizes, the m21 "no local lights" grid.
  - Everything else at the notes' neutral values.
  - The camera frames the model's bounding box from a fixed direction (`frame_box`).
  - The conventions are right-handed, with view-space depth -z. Clip z is -w..w, the game's depth mode; the
    translated vertex stage converts it. Clip y is up; the draw's viewport flips it.
- **Shape (`gsys_shape`).** An identity world matrix.
- **Per view (`gsys_scene_material`, c7).** The neutral values, by the archive's member names.
- **Environment.**
  - The procedural struct's defaults, then the must-fill list.
  - One sun: m5 is the world-space direction its light travels. Lighting with the sun along -y, -x and -z lights the
    top, +x and +z faces, as the notes' L = -m5 says.
  - The hemisphere ambient, no fog, no probe SH, no local lights.
- **System textures.** Bound by sampler name, which is the game's own slot-to-location mapping, to the notes'
  neutral 1x1 substitutes:
  - white, black or a flat normal;
  - a D32 depth of 1.0 for the "1.0" slots. The cascade's compare sampler compares ALWAYS (GUESS);
  - each 1x1 is also readable as a cube and as 3D.
- **Material samplers.** Made from the BFRES sampler records. The field meanings are ASSUMED from nn::gfx `SamplerInfo`.

**The zoo's own choices** are the sun's direction, colour and intensity, and the ambient colours (slice 2 had no
tonemap; slices 3 and 4 add it). `--sun I` and `--sun-dir X,Y,Z` change the sun.

### Checks and outputs

- **Coverage.** An item fails, and no golden is recorded, when no fragment ran or when its coverage is outside 10-60%.
  Coverage is the share of pixels whose depth a draw wrote.
- **Flat colour.** A covered area of one flat colour is flagged `UNLIT/UNTEXTURED`.
- **Outputs.** Every frame is written to `work/zoo/out/<item>.png`, and all of them to `work/zoo/out/contact.png`.
- **Program cache.** Translated programs are kept across items for the run.

## Slice 3

- **Texture SRT packing.** The material block's texture SRTs (`ns_tex_mtx*`) are 2x3 matrices stored as three float2
  columns `[m00 m10 m01 m11 m02 m12]`. That is the layout of the archive's own identity default,
  `(1, -0, 0, 1, 0, 0)`. Slice 2 wrote two float4 rows, so v became a constant and every texture smeared into stripes.
  Each load notes the `_u0` range, before and through `ns_tex_mtx0`, and each sampler's decoded wrap and filter.
- **Skinning in bind pose** (`zoo/render/model.cpp`, the skeleton palette).
  - The FSKL bones (SRT, Euler XYZ or quaternion) give each bone's world matrix.
  - The palette, in `gsys_skeleton`: smooth entries are the model's world matrix (identity); rigid entries are the
    bone's world matrix.
  - A shape with no skin weights is placed by its bone's world matrix.
  - Translucent shapes were skipped (slice 4 draws them). Each item's line counts the shapes skipped, by reason.
- **Checks.**
  - The projection check draws the model off centre again and compares the covered pixels' bounds and depths with
    the box's corners projected on the CPU. A flipped y, a transposed matrix or another depth range fails it; a
    deliberate y flip in the CPU projection was used to confirm that.
  - Coverage must be at least 1% of the projected box and 64 pixels, and at most 60% of the frame.
  - `--flat-normals` replaces the normal maps (samplers `_n*`) with a flat normal, as a test.
- **Tonemap and present.**
  - The scene target is RGBA16F, as the game's.
  - `zoo/render/shaders/tonemap.comp` is a STAND-IN for the game's tonemap program `e3e07e0e75b0b6ca`, which lives in
    an unparsed sharcb container. It applies the decoded formula with M = identity, a black bloom, p = 1 and
    k = 2^-ExposureValue.
  - It writes sRGB-encoded RGBA8. That image is what is presented, hashed and kept as the golden.
- **Lighting.** The sun and hemisphere follow the SageRoom palette per the notes' recipe:
  - the sun is `dir_main`'s direction, coloured BgDifColor x BgDifIntensity;
  - the hemisphere intensity is 0, so faces away from the sun are black (the cube map is black too).

## Slice 4

- **The game's tonemap and present programs.**
  - `zoo/render/sharcb.*` ports `tools/dump/sharcb.py` ([sharcb.md](sharcb.md)) to the consuming reader. `load_post`
    takes:
    - AglShader's `hdr_compose`, variation 1920 for the fragment stage and 0 for the vertex stage;
    - agl_common's `texture` copy.

    Both are checked by their stage code keys (7429ff0f / 73320e72, f2f1fee7 / 8a0f095a) and translated like any
    program.
  - `present` runs them as raster passes over agl's screen quad:
    - **the tonemap**: HdrComposeParam at the fragment stage's c3 and the vertex stage's c4; cHDRImage at sampler 0;
      a black cBloom at sampler 1. Its target is RGBA16F;
    - **the copy**: uProjViewWorld at c3+0x20. Its target is RGBA8 sRGB, and that image is presented and hashed.
  - The quad's layout and the UV orientation come from the two vertex stages' SPIR-V (`HR_DUMP_SPIRV=<dir>`).
  - HdrComposeParam is SageRoom's captured one where the notes settle it: p and k from `cBaseParam`
    (`reference_sage_room.tonemap_HdrComposeParam`, through `gen_layouts.py`), so **k = p = 1**: the Model shaders
    apply the exposure, the tonemap does not ([palette-chain.md](palette-chain.md)). M is the identity
    (slice 5: M is the captured white-balance matrix, below).
  - The stand-in, `shaders/tonemap.comp`, runs only with `--standin`, as a cross-check. It is not byte-identical: over
    the 9 items 27,679 colour bytes differ, each by 1. The likely cause is the RGBA16F intermediate and the hardware
    versus shader sRGB rounding.
- **Translucent shapes** are drawn after the opaque ones. Blend and depth state come from the render infos
  (`gsys_color_blend_*`, `gsys_depth_test_*`). The order is back to front by the shape's box centre (GUESS: the notes do
  not give the game's order).
  - The program is the same pass slot's (0, material): the render-state mode (translucent = 2) is part of the static
    key, so selection gives the translucent variant. The `xlu_zprepass` slot (9) is not drawn (GUESS that the game
    draws it only for materials that ask for it).
  - Each translucent shape's load note gives its blend and depth state. Talon has two: `Eye_Outer_L` (one + one,
    additive) and `Eye_Shadow` (src_alpha, one_minus_src_alpha). Both test lequal and write no depth.
- **Caches under `work/zoo/cache`:**
  - the shader archive, kept decompressed and mapped (`<archive>.raw`, checked against the source's size and mtime);
  - per program, the translated SPIR-V and interface, keyed by the stages' code keys, the device's answers and the
    translation stamp (`gen_stamp.py`: the translator's and `translate.cpp`'s sources, the compiler and flags);
  - the driver's shader-object binaries, keyed by its shader binary UUID and version. The bytes are copied to 16-byte
    aligned memory before `vkCreateShadersEXT` and `vkGetShaderBinaryDataEXT`, which validation requires.

  `--no-cache` turns them off.

## What is still placeholder

- **Images.** The cube map is black (no image-based light). Shadows, projections and the G-buffer reads are neutral.
- **Inferred values.** Values the notes mark inferred are marked GUESS in `scene_inputs.cpp`.
- **Params.** `srt3d` params keep the archive default. `texsrt` modes other than Maya are taken as Maya.
- **Scope.** `Model/model` shapes, LOD 0, in bind pose; meshlet shapes decoded to triangles (slice 8). Other shapes are
  skipped with a note.
- **Bind pose only.** Bone animation is not applied.
- **Tonemap inputs.** The bloom is black. The post passes' sampler is linear and clamped (GUESS). The scene target is
  RGBA16F; the capture says the game's is B10G11R11 (see palette-chain.md).
- **Ambient.** The cube map is black and the Sage Room's hemisphere is 0, so faces away from the sun are black (slice 7:
  that is what the Sage Room's inputs give).

## Slice 5

Slice 7 replaced the captured exposure, sun colour, tonemap matrix and m19 below with values computed from the palette
and the WorldParam.

- **Captured scene values** (`reference_sage_room` in `block_layouts.json`, through `gen_layouts.py`, which now also
  emits the capture's environment and exposure-record words, the camera members and the numeric must-fill values in
  `layout::sage_room_capture`):
  - **Exposure.** A fixed E = 0.125: env 0x380 (`exposure`) = 0x384 (`exp2_neg_ev`) = E, 0x388 (`exposure_ratio`) = 1,
    0x38c (`ev`) = 3, and the exposure record (`gsys_user1`) +0x10..+0x2c = E. Those are the Sage Room's words. The
    old must-fill "0x384 = 0, the probe SH weight" was wrong ([blocks-environment.md](blocks-environment.md)).
  - **The sun** as the CPU writes it: intensity BgDifIntensity x E (2.25, env 0x04c), also in the colour fields' .w;
    colour (0.974, 0.990, 1.176), the capture's colour x intensity over its intensity (from BgDifTemperature, not
    BgDifColor). m2[0].dir is the view-space form of m5 (view3x3 x m5), as captured.
  - **Tonemap M** is the captured white-balance matrix (rows (0.983, -0.025, -0.004), (0.001, 1.005, -0.002),
    (0.002, 0.007, 1.082)); p = k = 1.
  - **Camera.** m12 = (1, 1, 1, 1) as captured. m19 = the Sage Room's captured bytes (the identity, then a debug
    colour table; the Kokiri capture has (0, 0, 0, 1)s there). m9 = 1 / the cascade's size (1 for the zoo's 1x1).
    m22's view, inverse view and inverse projection are filled.
- **`--no-xlu`** skips translucent shapes. On Talon it changes 32 pixels, all in the eyes (x 306-325, y 104-108),
  each darker with the translucent shapes, by up to 157. Without them the blue irises show; with them the eyes are
  near-black. Settled in slice 6: it is `Eye_Shadow` (below).
- **A vertex format the zoo cannot fetch** now skips the shape. Before, the shape was counted as skipped but still drawn
  with that attribute unset.
- **The frame arena** is also the zero vertex buffer (binding 15) and now has the vertex-buffer usage (a validation
  error the sweep found on Animal_Shark).
- **Arena overflow faulted the GPU.** The frame arena (then 16 MB) wrapped round when full. That overwrote the zero bank at
  its start while the frame's earlier draws still read it, and the frame was submitted anyway. On
  Enemy_DungeonBoss_Barinade, a shader then read a garbage address: a GPU page fault (SQC data), a ring timeout and a
  mode-1 GPU reset, which also took down the desktop's compositor. Now:
  - the arena is 64 MB;
  - an allocation that does not fit writes to a host-side sink;
  - `render` stops recording at the first draw that does not fit, and the frame fails with "arena overflowed";
  - the sweep stops at the first lost device (`--sweep-after <model>` resumes past it).

  Verified in slice 6 (below): Barinade draws, and the full sweep ran without a GPU fault. The overflow path itself
  has not been forced on the GPU.
- **Sweep.** `--sweep` runs every model of `romfs/Model` except animation and skeleton files. `--sweep-filter TEXT`
  keeps the names that contain TEXT, and `--sweep-limit N` stops after N models. Each model is loaded, framed by its
  box, rendered and presented twice, checked and unloaded. Then one row goes to `work/zoo/out/sweep.tsv`:
  - the class, the first of these that applies:
    - `crash`: an exception, or a fatal signal;
    - `load failed`;
    - when nothing is drawn, the class of most of its shapes' skips: `meshlet shape`, `program not found`,
      `translation failure`, `unhandled vertex format`;
    - `render failed`;
    - `non-deterministic` (the two frames differ);
    - `zero coverage` or `not seen` (the projection or coverage check);
    - `flat colour`;
    - `validation message` (the detail gives the last VUID);
    - `leak` (VMA allocations, pool images or windows not back to the start);
    - `missing texture`;
    - `partial` (some shapes skipped);
    - `ok`;
  - every class that applies, in `flags`;
  - the detail, the shape counts, each skip reason with its count, the time, the coverage and the RSS.

  A fatal signal appends a `crash` row, and the zoo starts itself again with `--sweep-after <model>`; that run appends
  to the same file. The summary is read back from the whole TSV: the models by class, the models by flag, the shapes
  by class, and the top 20 full skip reasons. `ZOO_SWEEP_CRASH=<model>` raises SIGSEGV in that model, to test the
  restart. Translated programs are dropped from memory past 512 (the disk cache keeps them).

## Slice 6

- **GPU safety.** Read-through of what a frame can make the GPU read out of bounds (the device has no robust buffer
  access):
  - **The arena's sink** is one block per failed allocation. Before, one vector was reassigned per allocation, so
    `bind_banks`, which writes c0's storage table and c2's handles after later allocations, wrote to freed host memory
    once the arena was full.
  - **The arena keeps its last 1 MB free.** A bank read with a register offset has no bound in the translation: the
    bank's used size is 64 KB then, but banks c0/c2 are given 4 KB. The tail keeps such reads inside the buffer even
    for the frame's last allocation. Indirect bank reads beyond 1 MB past a bank are still unbounded (the profile's
    `has_broken_robust` would bound them; not set, to keep the game's translation).
  - **Geometry is checked against the file.** A shape whose indices, or whose vertices up to its largest index (and
    `vertex_count`, which the box and `_u0` loops read on the host), lie past the BFRES's bytes is skipped:
    `geometry out of range: ...`. The full sweep found none.
  - **Texture uploads are checked.** A texture whose mips (by format, extent and layers) do not fit its raw data is not
    uploaded; its sampler reads the neutral white, and it counts as a missing texture.
  - Storage buffers are read through the window table, so stray reads land in a null granule; they were safe already.
- **Arena use.** `FrameStats::arena_bytes`; the sweep prints the run's peak and its model. The most in the sweep is
  34.5 MB (Enemy_DungeonBoss_Barinade, 103 shapes: about 330 KB a draw; what takes it is not broken down). A frame of
  several such models would overflow the 63 MB usable; it fails cleanly.
- **`--skip-shape NAME`** (repeatable; items only) skips the named shape, an A/B test.
- **Census.** `work/handover/tools/census.sh [out]` runs the sweep 200 models a chunk, appending to one
  `<out>/sweep.tsv` (each chunk resumes after the file's last row), and stops on a new kernel page fault, a lost
  device or a non-zero exit. All 6,409 models ran in 475 s without a GPU fault, crash or render failure (validation
  off). By class: ok 4,378; missing texture 958; meshlet shape 779; not seen 107; flat colour 98; zero coverage 72;
  not a vertex + fragment shading model 14 (the Foliage models); no shapes 3. 22,508 of 23,418 shapes drawn.
- **Talon's eyes.** `--skip-shape Eye_Outer_L__Mt_Eye_Outer` gives the same frame byte for byte, so the additive shape
  adds nothing there. `--skip-shape Eye_Shadow__Mt_EyeShadow` brings back the same 32 pixels as `--no-xlu`. The shadow's
  albedo, `Mt_EyeShadow_Npc_Hylia_MU_Talon_Alb`, is not in `romfs/Tex` at all, so its sampler reads the neutral white:
  alpha 1, an opaque shadow over the eye. What the game binds for a material texture that does not exist is not known
  (open, RE).

## Slice 7

- **Scene values from the palette** (`zoo/render/palette.cpp`, [palette-chain.md](palette-chain.md)). The zoo reads
  `game::wm::ResEnvPalette` from `romfs/Pack/EnvPalette.pack` (BYML, `$parent` chain merged) and computes:
  - the tonemap matrix M: UE4 white balance from WhiteBalanceTemperature / Tint;
  - the sun's colour: the Planckian white at BgDifTemperature (linear sRGB, Y = 1) when BgDifUseTemperature, else
    BgDifColor; its intensity BgDifIntensity x 2^-EV';
  - the exposure words: env 0x380 = 2^-EV, 0x384 = 2^-EV', 0x388 their ratio, 0x38c = EV'; `gsys_user1` +0x10..+0x2c =
    2^-EV; c7 `p_dynamic_exposure` = min(EV'/18 + 1/9, 1) (it was the neutral 1);
  - the hemisphere: HemiLightColorTop / Bottom x HemiLightIntensity, x 2^-EV' when HemiLightIsEnableExposureLink (I,
    from the field's name). SageRoom's is 0.

  EV' = EV: the zoo has no adaptation pass. That is exact for palettes whose ExposureBakeLightCorrect and
  ExposureShadowCorrect are 0 (SageRoom); for others (KokiriForest_Night: EV 8, the game settles at 6.08) it is an
  approximation, and the zoo says so.
- **Self-test.** Every run first computes SageRoom's values and compares them with `reference_sage_room`: M, env
  0x04c..0x06c (sun intensity and colour), 0x170..0x178 (m5), 0x380..0x38c, `gsys_user1` +0x10..+0x2c and c7
  `p_dynamic_exposure`, each within 1e-5. A mismatch fails the run. Worst now: 2.1e-6 (env 0x060, the sun colour).
- **The sun's direction** comes from the world's WorldParam (`main_light_travel` (`zoo/render/palette.h`)), `--world NAME`
  (default SageRoom, which inherits Dungeon: straight down, (0, -1, 1.6e-7), as captured). `dir_main` is no longer
  used. The pictures changed most from this: vertical faces now get no sun.
- **m19** is the default: identity, then 18 x (0, 0, 0, 1). The Sage Room's debug colour table is per-view data.
- **Ambient.** env 0x490 / 0x4a0 (hemisphere) are 0 in the capture and in SageRoom's palette. The exposure record's
  +0x30..+0xbf, and the env words that weigh them (0x220..0x224 and 0x440..0x444, (1, 1) each as captured), are now
  the Sage Room capture's when the palette is SageRoom (`--no-captured-ambient` zeroes them; superseded in slice 20:
  the env words and the sky SH are now computed for every scene). Effect (measured before the
  sun-direction change): at most 1 level on at most 25 pixels an item. So black back faces are what the Sage Room's inputs give; the remaining ambient source is
  the cube map, which is black.
- **Texture unification.** 457 of the 458 texture names the census could not find are keys of
  `romfs/System/Gfx/UnifyTex.Product.100.byml`: 5,186 names of textures the game does not ship, each mapped to a
  shipped texture with the same content (e.g. Talon's `Mt_EyeShadow_Npc_Hylia_MU_Talon_Alb` ->
  `Mt_EyeShadow_Npc_Hylia_MM_001_Alb`, `DummyBlack_Gn2` -> `CmnTex_Map_IceCaveFloorA_Alb`). No target is itself a
  key, and every target is in `romfs/Tex`. The zoo looks a name up there when the store lacks it (a note says so).
  Talon's eyes now show their irises under the shadow. The one name left, `Mt_Body_Item_Navigation_DestinationPoint_Rgh`,
  is in neither.
- **sweep.tsv** has a 12th column, `missing_textures` (the names), and the summary ranks them.
  `work/handover/tools/missing_tex.py` splits them: in `romfs/Tex` but not in the store / mapped by UnifyTex / neither.
- **Census** (6,409 models, 356 s, no GPU fault): ok 5,329 (was 4,378); meshlet shape 779; not seen 107; flat colour
  104; zero coverage 72; not a vertex + fragment shading model 14; no shapes 3; missing texture 1.
- **Not seen and flat colour, sampled** (8 each, rendered with `--png`):
  - Flat colour: pure black surfaces. Most are water planes and waterfalls (about 70 of the class by name), whose look
    comes from system textures the zoo binds as neutral (scene colour, reflection), and vertical planes that the
    overhead sun no longer lights. Also black-by-design fades (`RoofBlackFade`). A render defect for water, lighting for
    the rest.
  - Not seen: framing. Ceilings are seen from above, so culling leaves slivers; procedural ivy is a few thin alpha-tested
    strands; fractured debris spreads over a box much bigger than its pieces. Nothing seen looked like a broken draw.

## Slice 8

- **Meshlet shapes are drawn.** The 896 shapes with flag 0x10 hold bit-packed meshlets that the game draws with the
  task + mesh programs of `model_meshlet_taskmesh_override`. The format, read from that model's mesh stage through
  `tools/shaders/meshtool` and checked against all 896 shapes, is in [meshlets.md](meshlets.md).
  - **Choice: decode to triangles at load, not mesh shaders.** `zoo/render/meshlet.*` decodes LOD 0 into a float
    vertex buffer (`_p0` float3, `_n0` float3, `_t0` float4, `_c0`/`_c1` float4, UVs float2) and u32 indices, appended
    after the file's bytes in the model buffer, with a made-up vertex buffer and mesh record; the shape is then drawn
    like any other, with the material's `model` program (`select_program(..., base_only)`: the override sets are
    skipped). Reasons: the zoo's draw path, range checks and goldens stay the same; the native task stage needs the
    culling inputs and a compute step (direct/task-mesh.md) that the zoo does not have; and the CPU decode is the check
    that the format is understood. A native task + mesh path is the next step for the renderer, not the zoo.
  - **Range checks.** Every bit-stream read is checked against the blob and the blob against the file; a meshlet index
    past its meshlet's vertex count, a stride that the attribute widths do not fill, or an unknown attribute bit fails
    the shape (`meshlet geometry not decoded: ...`). The decoded indices and vertices then go through the existing
    "geometry out of range" check against the model buffer. None of the 896 fails.
  - 44 meshlet shapes (37 models: the `Cubemap_Model` files and some `Land_*`) have no program in `model` for their
    material's static key: class `program not found`. The game draws them with the override set, which the zoo cannot.
- **Engine dummies for system textures** (texture-fallback.md, `block_layouts.json` system_textures.dummies). New neutrals:
  BlackOpaque (Black2D, (0,0,0,1)) for `gsys_gbuffer_shadow`, `gsys_sssss`, `gsys_user2`; WaterVolume (RGBA32F
  (50000, 50000, 0, 0), the WaterVolumeDataDummy) for `gsys_gbuffer_albedo`; Gray (Gray2D, (0.502, 0.502, 0.502, 1))
  for a material texture the zoo has not got (the one name in neither Tex nor UnifyTex). The table's other entries
  already matched (projection0/1 white, normal_modify zero). No item's frame changed with them; the Sage Room water
  plane is still flat black.
- **Default scene: Kokiri Forest at noon** (`--palette KokiriForest_Noon --world KokiriForest_Child`): the sun travels
  (0.284, -0.775, -0.565) (the WorldParam the Kokiri capture checks, `main_light_travel`), EV 10, sun colour (1.30, 0.95,
  0.65) x 10000, a small hemisphere. The Sage Room's own inputs (sun straight down, no ambient) left vertical faces black.
  KokiriForest_Noon adapts in the game, so EV' = EV is an approximation; the frames are well exposed (Navi's body still
  saturates white). The other candidate, `FixedField_Bluesky_3_Noon` with `KakarikoVillage_Child` (EV 14), looked
  nearly the same, slightly cooler (`work/zoo/lighting/*_contact.png`). The Sage Room self-test against its capture is
  unchanged and runs first in every run.
- **Items:** two meshlet models were added (a rubble rock, mask 0x11061; Dampe's grave cliffs, two shapes with
  colours). Goldens re-recorded (the previous set in `work/zoo/goldens_slice7`).
- **Framing rule** (sweep only): when a model is not seen from the default view (front right, above), the sweep tries
  from below, from behind, and from behind and below, in that order, keeps the first view that passes, else the one with
  the most covered pixels (ties: the earlier view). The flag `view N` records a non-default view.
- **Census** (`work/zoo/census4`, 6,409 models, 372 s, no GPU fault, validation off):

  | class | slice 7 | slice 8 |
  |---|---|---|
  | ok | 5,329 | 6,099 |
  | meshlet shape | 779 | 0 |
  | not seen | 107 | 96 |
  | flat colour | 104 | 98 |
  | zero coverage | 72 | 54 |
  | program not found | 0 | 37 |
  | not a vertex + fragment shading model | 14 | 14 |
  | partial | 0 | 7 |
  | no shapes | 3 | 3 |
  | missing texture | 1 | 1 |

  23,360 of 23,418 shapes drawn. Of the 779 former meshlet models: 685 ok, 49 not seen, 7 partial (one shape without a
  program), 37 program not found, 1 zero coverage. Of the others: 57 not seen, 9 zero coverage and 20 flat colour became
  ok (the framing rule and the side light); 14 went to flat colour (13 of them not seen or zero coverage before). 164 models needed a non-default view.

## Slice 9

### The scene mode and the first ground truth

- **`--scene NAME`** reads `games/oot/zoo/NAME.toml` (the TOML subset `tools/dump/make_zoo.py` reads: `base`, `keep`,
  `[[actor]]` with `translate`, `rotate` in degrees, `scale`, `grid`) and the base map's Static banc
  (`Banc/<base>/<base>_Static.bcett.byml.zs`, a small BYML tree reader in `zoo/scene.cpp`) for the kept actors. An
  actor's model is `Model/<anything>.<actor>.bfres.zs` (ASSUMED: the actor pack's model info is not read). World =
  T x Rz Ry Rx x S (GUESS for more than one axis; the capture's shape blocks confirm Ry(+45 degrees)).
  - All instances render in one frame at 1920x1080 (the capture's render size), with SageRoom's palette and world,
    and the Sage Room capture's camera (`BlankScene::captured_camera`: m0 = m4, m1 and m22 from
    `reference_sage_room`; the translucent order from its inverse view).
  - `Renderer::render` takes `Instance`s (a model and a world matrix; draw world and skeleton palette = instance x the
    model's own). The frame arena now shares identical uniform blocks and storage buffers within a frame (by content,
    checked byte for byte): zoo_static's 304 draws take 5.3 MB, 103 MB shared. The items' goldens were byte-identical
    with the sharing.
  - The frame is checked like an item (two frames equal, `<goldens>/scene_NAME.png`). `--dump-draws` writes
    `<out>/scene_NAME_draws.txt`: per draw the program's code keys, world, every block's bytes, textures with
    sampler state, storage buffers. `--captured-env` (A/B) puts the capture's environment words 0..0x83f and c7 in.
- **zoo_static against the game** (`blocks_sage`, present 1500; the game's frame is `shots/vk_001500.png`, the
  1280x720 window, so the zoo's frame is box-filtered to that size). Outputs `work/zoo/out/scene_zoo_static_vs_game.png`
  (zoo left) and `_diff.png` (|difference| x 4), by `work/handover/tools/zoo_vs_game.py`.
  - **Geometry and camera: exact.** The edge maps of the rock band correlate best at a shift of (0, 0) pixels. The 290
    instances (96 of each prop, the two Base_A models) land where the game's shape blocks put them.
  - **Programs: identical.** Every prop and map draw the game made has the same vertex / fragment code keys in the
    zoo (247 game draws matched by keys and position within 1 cm). Draws the zoo has not got: Link and Navi (about 30
    programs), the map's meshlet draws (task + mesh), shadow and depth prepasses.
  - **Textures: the same images, size, mips and format, at every material slot.** Wrap repeat/repeat/clamp-to-edge
    in both (the drawlog prints NVN wrap enums: 1 is REPEAT, 7 CLAMP_TO_EDGE).
  - **Fixed: sampler LOD bias and anisotropy.** 1093 of 1093 material samplers the game binds have LOD bias -0.5 and
    anisotropy 2, where the BFRES records give 0 and 4. The zoo now applies both (model.cpp `sampler_of`; the rule
    behind it is not read). Every item's golden changed (sharper mips); the slice-8 set is in `work/zoo/goldens_slice8`.
  - **c5 (`gsys_material`): equal but for three members the engine writes:** `gsys_material_id` (+0x2ec: 7 and 6 for
    two Sage Room map materials, 0 in the zoo); `p_world_wind_affect_ratio` (+0x35c: 1 in every game draw, the
    archive default 0 in the zoo); `p_stop_effect_color_scale` (+0x3a8: 0 in the game for the map and BrokenRock, 1
    (the default) in the zoo; LiftRock and TBoxPedestal equal).
  - **c4 (`gsys_shape`): the zoo writes only the world matrix.** The game also fills +0x34 (a float, 0.33 to 0.88),
    +0x38, +0x4c, +0x5c (small integers), +0x60 = (1, 0, 0, 0), +0x84/+0x88 (props 0x02000000; the map 0x80004206 /
    0x8001a206: bit 31 and a record index, i.e. the storage lookups), +0x90 = (1, 1, 1, 1), +0xa0..+0xbc the shape's
    local bounding box (min, max), +0xd0 the placement's translation, +0xe0 (an integer, 0x129 on the map),
    +0xf0 = (1, 1, 1, 1). The placement is split differently: world rows hold the position relative to a cell origin at
    +0x40 (multiples of 10, or the whole position for some props); the zoo puts it all in the rows (same result).
  - **c7 (`gsys_scene_material`): 11 words differ**, all `p_dynamic_cloud_ratio` (game 1) and the debug visualisation
    members (`p_dynamic_vis_*`). The zoo's neutral values come from the notes.
  - **c6 (`gsys_environment`): 248 words differ.** The known blank-scene choices: the 0.5 grey hemisphere at +0x10..+0x2c,
    view-space vectors, fog (start 22.5, end 25), the player / focus position, the cube's LOD scale (7: a 128x128
    8-mip cube) and the light lists. `--captured-env` changes the frame little (the rocks slightly lighter).
  - **System textures: the game binds real images where the zoo has neutrals:** `gsys_cube_map` (128x128x6, 8 mips,
    B10G11R11; the zoo's is black), `gsys_projection0` (1024x1024 BC4-class, 11 mips; the zoo white),
    `gsys_gbuffer_material_id` (512x512x64 vk64), `gsys_normal_modify` and `gsys_projection1` (4x4 RGBA8),
    `gsys_shadow_prepass` (1920x1080 RGBA8; the zoo white).
  - **The picture.** Rock rows close in shape and texture, darker and warmer in the zoo (game mean RGB 60, 64, 73; zoo
    31, 23, 18). The pedestal floor and the Sage Room floor are far darker in the zoo (game about 125-150, zoo about
    25-35): same programs, textures and material block, so the difference is the scene inputs; the floors are glossy
    and the game's floor colour is the room's blue, which points at the black cube map (I). The water cubes are black
    (the water inputs are neutral). Expected and not the zoo's: Link, Navi, the hearts (UI), fog, bloom, DOF, SMAA,
    shadows.
- **Raster state:** the game's colour pass writes no depth (a depth prepass ran); the zoo has no prepass and writes
  depth. Cull and compare match.

### Sheets

- `--sheet NAME --sheet-filter PREFIX...` renders every model whose file name starts with a filter at 1280x720, framed
  tight (`frame_points` over about 1024 bind-pose positions a shape from view 0's direction, then two refinements on
  the frame itself: the covered pixels' bounds centred and scaled to 90% of the frame in the limiting dimension;
  `--sheet-zoom F` then moves closer). Pages of `--sheet-grid CxR` (default 6x6, 7680x4464) go to
  `<out>/sheets/NAME_NN.png`, 1:1, a label under each cell (red with the failure class: load failed, the skip class,
  render failed, non-deterministic, zero coverage, flat colour, missing texture, partial). Each cell is also
  `<out>/sheets/NAME/<model>.png`. Empty cells take the background colour.
- `--sheets`: humanoids (`Npc_`, `Player`), creatures (`Enemy_`, `Horse`, `Animal_`), items (`Item_`, `Weapon`,
  `Armor`), objects (`Obj_`, `Land_`, spread to 150). `CENSUS_SHEETS=1 work/handover/tools/census.sh` runs it after a
  census.
- The items' contact sheet (`contact.png`) fills empty cells with the background colour too.

### SMAA

Done in slice 15 (below).

## Slice 10

### Texture contents from the game: `debug.texdump`

The bridge renderer has `debug.texdump=<present>` (renderer/vk_draw.cpp `texdump_draw`, vk_dump.cpp `texdump_pass`).
In the frame after that present, each distinct texture handle that a scene-colour draw samples is recorded. A
scene-colour draw is one whose pass's first colour target is at least 1280x720, with colour written; jobs' draws count
too. For each handle:

- `texdump/index.tsv` gets a line: the handle, the word it was read from, the program, the list, what the pool id holds
  and the sampler's state.
- When the image has no asset name, its texels are copied as the rendering ends. A job's rendering is a secondary, so
  its textures are copied as the caller's next matching rendering ends. The copy is all levels and layers, written to
  `texdump/img<image id>.bin`: an 80-byte header (format, extent, levels, layers, block size, aspect, image id, texture
  id, guest address), a level table, then the levels.

The switch is inert when unset. Capture: `ounce run oot --headless --exclusive --seconds 40 --name texdump2_sage --set
fs.overlay=$PWD/work/overlay/zoo_static --set debug.blockdump=1500 --set debug.drawlog=1500 --set debug.texdump=1500`.
It wrote 26 images (170 MB). `work/handover/tools/systex_map.py <run> <drawseq>` joins the index with the reflection
into `texdump/systex.tsv`: sampler name, image, sampler state. 18 gsys samplers were found; `gsys_projection0` is the
ShadowClouds asset.

### Substitution switches (`--scene zoo_static` only)

| Switch | What it puts in |
|---|---|
| `--captured-systex DIR` | DIR/systex.tsv's images, with the captured sampler state |
| `--captured-shape FILE` | the matched game draw's c4, except the storage-lookup words +0x84 / +0x88 |
| `--captured-material FILE` | the matched draw's c5 `gsys_material_id`, `p_world_wind_affect_ratio`, `p_stop_effect_color_scale` |

`FILE` comes from `work/handover/tools/captured_blocks.py`: 234 of 304 zoo draws match. The Sage Room map's metal
pieces (Mark, TriForce, PillarSurf) and the near water (`water_07`) are not matched. `work/handover/tools/zoo_regions.py`
measures the frame: mean |zoo − game| on 0..255 RGB, at 1280x720.

| Variant | Overall | Water cube | Rock wall | Stone floor | Marble/water floor |
|---|---|---|---|---|---|
| slice 9 (before) | 78.6 | 93.6 | 39.8 | 113.4 | 103.7 |
| `--captured-systex` (slice 9 code) | 80.4 | 93.6 | 42.1 | 113.6 | 108.6 |
| `--captured-shape` (slice 9 code) | 58.8 | 93.8 | 39.8 | 21.8 | 103.7 |
| `--captured-material` (slice 9 code) | 78.6 | 93.6 | 39.8 | 113.4 | 103.7 |
| `--captured-env` (slice 9 code) | 77.6 | 93.6 | 33.9 | 113.4 | 103.7 |
| all four (slice 9 code) | 54.4 | 20.9 | 35.3 | 22.5 | 108.6 |
| **now** (c4 constants, half-size colour, user5) | 61.0 | 92.9 | 39.7 | 21.8 | 119.9 |
| now + `--captured-systex` | 46.5 | 20.8 | 41.7 | 22.5 | 58.6 |
| now + `--captured-shape` or `--captured-material` | 61.0 | 92.9 | 39.7 | 21.8 | 119.9 |
| now + `--captured-env` | 59.9 | 92.9 | 33.8 | 21.8 | 119.9 |
| now + all four | 45.3 | 20.9 | 35.3 | 22.5 | 58.7 |

How the inputs were found: by bisecting c4 words, then leaving one system texture out at a time.

- **c4 +0xf0 = (1, 1, 1, 1)** caused the dark floors (C). Every captured colour draw has it. Left 0, the lit colour is
  0. It accounted for the stone floor (113 → 22) and most of the props' darkness. The zoo now writes it, and +0x90 =
  (1, 1, 1, 1) as the game has it.
- **c4 +0x60 = 1.0** (`f60`): the water draws need it (C). Every captured draw has it. The zoo now writes it.
- **The water (cubes and the near water floor) needs `gsys_color_buffer`** and `gsys_user5` (C, by leaving each out).
  - `gsys_user5` is 960x540 RGBA16F, (0, 0, 0, 1) everywhere. The zoo now binds BlackOpaque.
  - `gsys_color_buffer` is the game's 960x540 scene colour, which already holds the lit water: the previous frame's
    whole scene, a feedback. The zoo now copies its own opaque colour at half size before the translucent draws. That
    lifts the near water a little (149.8 → 119.9 with user5), but the water cubes stay black: what they show is mostly
    themselves through the feedback.
  - A feedback mode was tried: the previous frame's whole colour, rendered until two frames agree. It did not converge
    in 24 frames, and it reached only 84.5 on the cube. It was removed.
- **No effect on the picture:**
  - the cube map, projection0 (ShadowClouds), material_id, normal_modify, projection1, gbuffer_albedo, the shadow maps
    and depths;
  - c4's bounding box, the placement translation, +0x34 … +0x5c, the record index;
  - the three c5 members.
- **`gsys_shadow_prepass`** (the game's screen-space shadow, with Link's shadow) makes the rock wall worse by 2.
- **The environment block** (`--captured-env`) improves the rock wall by 6 (the hemisphere and fog words).

**With everything captured, what remains** (region by region, `scene_zoo_static_vs_game.png`):

- Expected, and not the zoo's: Link, Navi, the hearts, bloom (the rock wall and floors brighter and bluer in the game),
  fog, DOF, SMAA, particles.
- **Not on the expected list:**
  1. The map's metal pieces are much darker and browner than the game's gold and silver: the medallion pedestals' rims
     (`Mt_Rock_SageRoom_Mark_A`), the TriForce, and the central triangle. These draws are not matched to game draws, so
     their programs and blocks are not compared. In the game they are probably meshlet draws.
  2. A dark smear on the stone floor along the centre line, below the far medallion. It is not in the game.
  3. On the near water floor, white refraction streaks that the game's smoother water does not have. The cause is the
     opaque-only colour buffer.

### Not done this slice

- **The bloom chain (task 3).** Nothing is implemented. The comparison above still has no bloom.
- **The colour buffer's feedback.** The game's water converges over frames through its own colour; the zoo's does not.

## Slice 11

### The bloom chain

`Renderer::present` now runs the game's bloom (post-chain.md 12-14) before the tonemap. The programs are
agl_technique_pfx's, translated like the tonemap and checked by their code keys:

- bloom_mask var 3;
- bloom_compose var 2 (reduce) and var 0 (upsample);
- bloom_gaussian var 0 / 1.

The targets are B10G11R11 like the game's. The mask is a quarter of the frame (480x270 at 1920x1080), then four levels
of half size each (floor), each with a ping image for the Gaussian. Level 1 is hdr_compose's `cBloom`.

- **One register file.** A RegisterUBO block (c3 of both stages) holds every member the chain sets, as the game's does:
  - `cLuminanceWeight` +0x00: Rec. 601 weights, w = −`BloomThreshold`;
  - `cThresholdParam` +0x10: (`BloomClampedLuminance`, 0, `BloomIntensity`, 10000);
  - `cNearFarTexSize` +0x40: (0.999996, 4.0e-6, 1/W, 1/H);
  - `cComposeColor` +0x60 = (1, 1, 1, 1), `cGaussianParam` +0x70 the step, `cParam6` +0x80 = (1, 0, 0, 0);
  - the upsample's `cTextureAutoExposure` is the White neutral, as the game binds White2D.
- **Upsample blend:** ONE + dst·CONSTANT_COLOR, blend constant (1, 1, 1, 1), RGB only.
- **Parameters:** from the palette (`palette_scene`: `BloomThreshold`, `BloomIntensity`, `BloomClampedLuminance`). The
  palette self-test checks SageRoom's against blocks2_sage's RegisterUBO (−0.4, 0.15, 10).
- **Switches:**
  - `--no-bloom`: `cBloom` black, as before;
  - `--standin` also turns the bloom off, because the stand-in tonemap has none;
  - `--dump-bloom` (scene mode): `<out>/bloom/{scene,mask,level1..4}.bin` in the texdump layout.
- **Check, C:** `work/handover/tools/bloom_ref.py` runs the chain in numpy as post-chain.md states it.
  - On the zoo's own scene colour, the zoo's level 1 is 0.92 × numpy's in every 30x27 cell but the centre bottom
    (1.3-1.56).
  - On texdump2_sage's scene colour (img2067), the game's level 1 (img2094, the tonemap's `cBloom`) shows the same
    0.92 over the top 60% of the frame, and the same 1.3 at the centre bottom. So the zoo's chain reproduces the
    game's to within a few percent where the input is the same. The 8% is common to both GPUs' runs of the programs
    against the numpy model (I: the B10G11R11 stores round down at each of the 14 passes).
  - The bottom 40% of the frame differs (game/numpy 0.35-0.6). The dumped img2067 shows the near floor as glossy
    marble without the water surface, while the final frame has the water. So the dumped scene is not the bloom's input
    there (I: the copy was taken at the fog pass, and the near water is drawn after it).

**Region table** (mean |zoo − game|, 0..255 at 1280x720; `zoo_regions.py` now also has `gold`, the left TriForce
piece):

| Variant | Overall | Water cube | Rock wall | Stone floor | Marble floor | Gold |
|---|---|---|---|---|---|---|
| slice 10 (`--no-bloom`) | 61.0 | 92.9 | 39.7 | 21.8 | 119.9 | 92.9 |
| **now (bloom)** | **52.3** | 91.3 | 31.6 | **7.0** | 111.7 | 92.9 |
| slice 10 + all four captured | 45.3 | 20.9 | 35.3 | 22.5 | 58.7 | 95.2 |
| now + all four captured | 34.4 | 9.8 | 26.3 | 7.6 | 43.7 | 95.2 |

Goldens: every item and the scene changed (bloom reaches every pixel). The slice-10 set is in
`work/zoo/goldens_slice10`.

### The metal pieces (not fixed)

They **are** matched now, by texture names in the drawlog. They are ordinary indexed draws in the game, not meshlets.
captured_blocks.py left them out because several game draws (submesh ranges) fall on one zoo draw.

| Zoo draw (Land_SageRoom_Base_A_01) | Game draws (texdump2_sage seq) |
|---|---|
| PillarDeco | 628, 638 |
| Mark_A | 644, 647, 655 |
| TriForce | 658 |

- **Same inputs:**
  - the same program (`75a9f6f9…/339fed8c…`, model program 11313);
  - the same material textures (Alb vk146, Nrm vk141, Rgh and Mtl vk139) at the same locations;
  - the same system textures (the cube map included) with `--captured-systex`.
- **Substituted with no effect on the gold region (95.2 every time):**
  - the game's c4 and c5 for Mark and TriForce;
  - the whole c3 `gsys_context` and c6 `gsys_environment` (new `--captured-storage FILE`, which also takes blocks by
    name: `work/handover/tools/captured_storage.py`);
  - the storage buffers `gsys_env_obj_data`, `gsys_view_proj_data` (first 1 MB) and `gsys_user2` (first 1 MB).
- **What the FS does with c4 +0x84 / +0x88 (C, IR):**
  - each word gives a 32-byte record index in `gsys_user2` (FS storage L3): (word & 0xfffff) + c5 `gsys_material_id`
    (+0x2ec), used when the word's bits 31-30 are 10b. Otherwise it reads record 0;
  - from the records it reads bindless texture handles at +16 / +20 / +24 / +28 and samples them when non-zero;
  - the game's map records (0x84020 + 32n in user2) hold four floats (an atlas rectangle, I) and the handle 0x102007bd
    (texture id 1981, which the texdump does not have: it follows c2 handles only);
  - with handle 0 a fragment value stays undefined (a Phi of an undefined register), in the game for the props too;
  - a zoo test that put a White handle in record 0 changed nothing in the picture.
- **Storage probes:** filling `gsys_user1` or `gsys_env_obj_data` with 0x3f bytes changes no pixel in the scene;
  filling `gsys_user2` blackens everything.
- **So the darkness is not in a block, a system texture or a storage buffer the zoo can substitute.** Left:
  - the vertex streams (e.g. a vertex colour or a second UV the metal program reads);
  - texture id 1981's contents;
  - what the undefined path does on NVN.
  The next step is reading the FS's specular / IBL path.
- `ZOO_DUMP_STAGES=DIR` writes every translated stage as `DIR/<code key>.bin` for `work/handover/tools/stagetool.cpp`
  (build it like tools/shaders/build.sh builds meshtool, with `-I tools/shaders`).

### Water and the smear (not done)

- **Water:** systex.tsv binds `gsys_color_buffer` = image #2141 (960x540). post-chain.md's half-res colour pass (5)
  writes #2092 after the fog pass. These are two different images, so which frame's colour the water reads is still
  open (I: a double-buffered copy, the previous frame's). The dumped scene colour (img2067) has the cubes lit but no
  near water surface, which supports "water after the fog copy".
- **The centre-line smear:** with bloom it reads as a lighter seam along a floor joint below the far medallion.
  `--skip-shape` is item-mode only. Setting `GpuModel::skip_shapes` in `run_scene` removed no draw (not investigated,
  reverted), so the shape was not isolated.

### Sheets with bloom

`--sheets` was rerun. Every cell has the soft glow, and the counts are unchanged in kind:

| Sheet | Models | ok | non-deterministic | Other |
|---|---|---|---|---|
| humanoids | 129 | 123 | 5 | 1 program not found |
| creatures | 144 | 136 | 3 | 5 zero coverage |
| items | 162 | 149 | 11 | 1 missing texture, 1 zero coverage |
| objects | 148 (every 40) | 144 | 2 | 1 partial, 1 zero coverage |

- The humanoids' 5 non-deterministic cells are there with `--no-bloom` too, so the bloom did not cause them.
- The Gorons are still saturated yellow. That is not the bloom.

## Slice 12

### Scene `--skip-shape` wired (`zoo/main.cpp`, `zoo/render/model.cpp`)

- `run_scene` now forwards `flat_normals`, `no_xlu`, and `skip_shapes` onto each `GpuModel` before `load()`, and prints
  per-shape `--skip-shape` notes alongside program and texture notes.
- In `Land_SageRoom_Base_A_01` and `Base_A_02`, BFRES shape names already include `__Mt_...` (e.g.
  `water_07_Bev5_2_a9__Mt_Water_SageRoom_Water_A_Top`), so `d.label` (`sh.name + "__" + mat.name`) repeats the material
  suffix. `GpuModel::load` now matches `--skip-shape` against `sh.name`, `sh.name + "__" + mat.name`, or the shape
  prefix before `__` (e.g. `--skip-shape water_07_Bev5_2_a9`).
- Validation: `zoo --validate` (11 items, 0 errors, 0 warnings) and `zoo --validate --scene zoo_static` (hash
  `7ea392720b5dd2f5` `ok`, 0 validation errors); kernel GPU page fault count unchanged at `16` (`0` new).
- **Centre-line floor seam note:** at `(x, y) ≈ (644, 420..470)` in the 1280×720 comparison (`scene_zoo_static_vs_game.png`),
  Link occludes that joint in the game capture (`RGB ≈ [52, 74, 54]`, green tunic), while skipping `water_07_Bev5_2_a9`
  leaves `(642..646, 420..480)` unchanged. The visible lighter/darker floor seam below the far Ice Medallion (`x ≈ 360`
  in 1280×720) can now be isolated directly with `--scene zoo_static --skip-shape <name>` (candidates: `Floor_018`,
  `SagePedestal_A_000_low`, `PillarSurf_low_1`).

### Root cause of the dark metal pieces (`Land_SageRoom_Base_A_01`, C)

Decompiled `75a9f6f9e064142c` (VS, 139 insns) and `339fed8c1bb6097a` (FS, 1,845 insns; `Model` program `11313`) with
`stagetool`, and checked BFRES vertex streams, prepared textures, `gsys_user2`, and `romfs/Bake/Scene`:

- **Vertex streams and material textures match the game (`C`):**
  - Game draw `658` (`TriForce_Gold_A_000_low1__Mt_Rock_SageRoom_TriForce_A`, 23,157 indices across 3 contiguous LOD 0
    submeshes `8349 + 7314 + 7494`) binds `vs_loads = 0x5107` (`a0, a1, a2, a8, a12, a14`), stride 28:
    `a0` `_p0` `RGBA16F` (+0), `a1` `_n0` `RGB10A2_SNORM` (+8), `a2` `_t0` `RGB10A2_SNORM` (+12, `.w` tangent sign to
    `Generic4X`), `a8` `_u0` `RG16F` (+20), `a12` `_c0` `RGBA8_UNORM` (+16, `.r` to `Generic12X` for `ns_ao_select=300`),
    `a14` `_u254` `RG16_UNORM` (+24, bake UV). Every format, offset, and conversion code in `model.cpp` `fetch_of` matches.
  - Prepared store records for `Rock_SageRoom_{TriForce,Mark,PillarDeco}_A_{Alb,Mtl,Nrm,Rgh}` (`rec 18041..18058`) match
    the drawlog's NVN formats and component swizzles (`Alb` BC7 sRGB, `Nrm` BC5 UNORM `map 3334` `sel (2,5,0,1)`,
    `Rgh`/`Mtl` BC4 UNORM). `TriForce_A_Mtl` has BC4 `ep0` mean `242.3/255 ≈ 0.95` (`ns_enable_metalness = 1`).
- **Why the metal pieces are dark brown in Zoo (`RGB ~ 58/34/9`) vs bright gold/silver in the game (`RGB ~ 159/147/74`, HDR max `[43.0, 31.8, 5.8]`):**
  - With `metalness ≈ 0.95–1.0`, diffuse `(1 − metalness) · albedo ≈ 0`: all reflected light is specular.
  - In SageRoom, the directional sun travels straight down `(0, −1, 0)`, the local light cluster grid is empty (`1×1×1`,
    0 lights), and `gsys_cube_map` (`img467.bin`) is dim (`mean RGB ≈ [0.039, 0.073, 0.132]`).
  - **The bright gold/silver specular comes from the baked L1 SH lightmap (`o_enable_bake_texture = 1`) via `c4 +0x84 / +0x88` and `gsys_user2`:**
    1. In `75a9f6f9e064142c` (VS), when `(c4[+0x84] & 0xc0000000) == 0x80000000`, `rec84 = ((c4[+0x84] & 0xfffff) + c5.gsys_material_id) * 32`
       in `gsys_user2` (VS SSBO `L0`); `vec4 st = user2[rec84 + 0..15]` transforms `a14` into `bake_uv = st.xy * a14 + st.zw`.
    2. In `339fed8c1bb6097a` (FS), `rec84` (`c4[+0x84] = 0x80004206`) and `rec88` (`c4[+0x88] = 0x8001a206`) index
       32-byte records in `gsys_user2` (FS SSBO `L3`, `0x81e30000+0x580020`, 5.5 MB):
       - `rec84 + 16`: `uvec2(h_d0_t0, h_d0_t1)` — `Sampler2D` baked AO/shadow;
       - `rec88 + 16`: `uvec2(h_shgi0_uf3, h_shgi1_uf3)` and `rec88 + 24`: `uvec2(h_shgi0_un3, h_shgi1_un3)` — 3-layer
         `Sampler2DArray` L1 SH irradiance (`uf3` BC6H_UFLOAT + `un3` BC7_UNORM).
    3. When `shgi0_{uf3,un3}` handles are non-zero (`v227` true), the FS samples layers `0..2` at `bake_uv`, extracts a
       **virtual directional light** (dominant SH direction and radiance), and in block `B294` evaluates **full GGX
       specular** against the metallic `F0 = Alb`.
    4. Why Slice 11's substitutions left Gold at `95.2`: `scene_inputs.cpp` explicitly zeroes `c4 +0x84 / +0x88` even
       under `--captured-shape` (for pool safety), and `blockdump` truncated `gsys_user2` at `1 MB` while `rec88 =
       (0x1a206 + mat_id) * 32` sits at **`0x3440c0..0x344200` (3.27 MB)**. With `v227` false, the FS falls back to
       `gsys_user1` (`s2` +48..+96), whose L1 directional terms in SageRoom are `~ −0.001`, producing zero SH specular.
- **All baked lightmap assets are shipped in RomFS + the prepared texture store (`C`):**
  - `romfs/Bake/Scene/SageRoom_G_1_1.bkres.zs` (`LevelOfDetail = 0`; `SageRoom_G1_0_0.bkres.zs` is `LevelOfDetail = 1`)
    is a SARC containing big-endian BYML `bkdat.byaml` (`BY\x00\x07`) with two `DataElements`:
    - `DataType = 3`: `RBake_Scene_SageRoom_G_1_1_d0_t0` (`prepared/tex` `rec=16363`, `3072×1960×1`, `BC5_UNORM` `vk=141`);
      this is the mysterious `id 1981` (`0x102007bd`, linear-clamp sampler `258`) from Slice 11!
    - `DataType = 5` (`MonoSH = True`): `RBake_Scene_SageRoom_G_1_1_d1_shgi0_uf3` (`rec=16364`, `1536×980×3`,
      `BC6H_UFLOAT` `vk=143`, `2D_ARRAY`) and `RBake_Scene_SageRoom_G_1_1_d1_shgi0_un3` (`rec=16365`, `1536×980×3`,
      `BC7_UNORM` `vk=145`, `2D_ARRAY`).
  - Per actor `Guid` (`4508210412473462298_0` = `Base_A_01`, `12013939319111085107_0` = `Base_A_02`) and
    `OriginalMaterialIndex` (`0..10` on `Base_A_01`: `6` Floor, `7` Mark_A, `8` PillarDeco_A, `9` PillarSurf_A, `10`
    TriForce_A; `1..4` on `Base_A_02` water), `bkdat.byaml`'s `(TexcoordScale.X, TexcoordScale.Y, TexcoordOffset.X, TexcoordOffset.Y)`
    match the captured `gsys_user2` floats at `0x4206..0x4210` **bit-for-bit**.

### Depth of Field specification verified (`agl_technique_pfx.sharcb`, not yet wired)

Decompiled `dof_mipmap` var 1 (`fd4febf700693c7f` / `f587b7b6cdfc5d46`) and `dof_final` var 208 (`036a3d0d20a05a28` /
`7ec46e127ebf7cbf`) and cross-checked against `texdump2_sage` (`#1166/#1167`), `blocks2_sage` (`#1351/#1353`), and
`blocks2_kokiri` (`#823/#825`):

- **`cTexMipMap` (`#2092` in Sage, `#4335` in Kokiri) is `960×540×1 L1` (`mipLevels = 1`, `B10G11R11_UFLOAT_PACK32`):**
  sampled with `lod 0.00..0.00` (`min 5 mag 1 wrap 7/7/7`). In `7ec46e127ebf7cbf`, `cParam0 = (0.75, 1.681793, 5600, 0)`
  computes `alpha = sat(log2(1 + 0.681793 · t)) ∈ [0, 0.75]` and `lod = log2(...) − 1.0 ∈ [−1.0, −0.25]`, which clamps
  to mip 0 (`960×540`). No mip chain beyond level 0 is used.
- **`dof_mipmap` var 1:** draws full-screen into half-res `max(1, W/2) × max(1, H/2)` `B10G11R11_UFLOAT_PACK32`,
  `wm0 = 7` (RGB only), blend off, depth off. Samples `color_` at FS `loc 0` (linear clamp) at 4 corners `(u ± dx, v ± dy)`
  averaged `× 0.25`, with VS `RegisterUBO` (`c3`) `+0x70 = (-0.9996448, 0, 0, 0)` and `+0x80 = (0.5/W, 0.5/H, 0, 0)`.
- **`dof_final` var 208:** draws into full-res `color_` (`LOAD_OP_LOAD`) with `depth_view_` attached read-only
  (`depthTestEnable = VK_TRUE`, `depthWriteEnable = VK_FALSE`, `VK_COMPARE_OP_LESS_OR_EQUAL`), `wm0 = 7` (RGB only),
  blend `SRC_ALPHA` / `ONE_MINUS_SRC_ALPHA` `ADD`.
  - VS `PositionZ = clamp(c3[+0x68], c3[+0x70], c3[+0x74])`: with `+0x68 = -0.9996448` and `+0x70..+0x74 = (-1, 1)`,
    NVN's `(z + w) * 0.5` yields Vulkan `frag_z = 0.0001776` (`viewZ ≈ 0.100018`), so `LEQUAL` passes for all pixels
    beyond `10.002 cm`.
  - FS binds `depth_` at `loc 0` (`cTexDepth`) and half-res `dof_` at `loc 1` (`cTexMipMap`), so `depth_` must be in
    `VK_IMAGE_LAYOUT_GENERAL` (matching `Pool` descriptors and read-only depth attachment) during `dof_final` before
    transitioning to `TRANSFER_SRC_OPTIMAL` for readback.
  - `RegisterUBO` (`c3` VS+FS): `+0x40 = (0.75, 1.681793, 5600, 0)`, `+0x50 = (0, 0, 0, 0)`,
    `+0x60 = (1/near, 1/near - 1/far, -0.9996448, 0)` (`(10.0, 9.99996, -0.9996448, 0)` in scene mode),
    `+0x70 = (-1.0, 1.0, 0, 0)` (verify exact `blocks2_sage` `+0x70` words), `+0x80 = (1/half_w, 1/half_h, half_w, half_h)`.

### Remaining skipped model classes (`C`)

- **14 `Foliage.*` models (`not a vertex + fragment shading model`):** all 14 shading models in
  `Foliage.Product.110.product.Nin_Ounce_NVN2.bfsha.zs` have `n_attribs = 0` and columns either `['fragment', 'task', 'mesh']`
  (`moss`, `stone`, `forest`, `frost`) or `['fragment', 'mesh']` (`blade`, `leaf`, `leaf_near`, `stalk`, `flower`,
  `turf1`, `turf4`, `*_impostor`). None has a vertex stage.
- **44 `no program for the slot` shapes (`37` `program not found` + `7` `partial`):** all 44 have `sh.encoded == true`
  (`gsys_meshlet_override = taskmesh`) and have 9 programs each in `model_meshlet_taskmesh_override` (`['fragment', 'task', 'mesh']`):
  - **41 shapes** (including all 4 `Cubemap_Model` files, which also set `gsys_cube_map_only = 1`) have **0 programs**
    (`base_rng = 0`) for their static key in base `model` (e.g. `ns_enable_texcoord0_model_scale_link = 1`,
    `o_enable_bake_texture = 1`, `o_material_attribute`, or `o_replace_albedo_select` only compiled into the task+mesh
    override archive).
  - **3 shapes** (`Npc_Equipment_022`, `Obj_AmosStatue_A_01`, `Obj_Goron_Statue_A_01`) have static-key matches in base
    `model`, but only for skinned `gsys_weight >= 1` (`1..4`, `3`, and `1` respectively), whereas the meshlet shape has
    `skin_count = 0`. Left skipped to avoid guessing skinning weights.

## Slice 13

### Baked AO and L1 SH lightmaps (`zoo/render/bake.*`, `byml.*`)

The base map's bake files are loaded in scene mode. This fixes the dark metal pieces, and the water and marble floors as
well: their colour was the bake's irradiance too.

- **Files.**
  - Every `Bake/Scene/<base>_G_*.bkres.zs` whose `bkdat.byaml` has `LevelOfDetail = 0` is read. For SageRoom these are
    `G_0_0`, `G_0_1`, `G_1_0` and `G_1_1`.
  - Only `G_1_1` has model elements. The other three have DataElements but no ModelElements, so their textures are not
    loaded.
  - `G1_0_0` (`LevelOfDetail = 1`, a 0.00244-scale corner of another atlas) is skipped.
- **BYML.**
  - `byml.*` reads both byte orders. In `BY`, a container's count is `u32 & 0xffffff` and a dictionary entry's key is
    `u32 >> 8`. The type byte sits at the same place in both orders.
  - 64-bit nodes (`0xD4`/`0xD5`/`0xD6`) keep their exact bits in `u64`.
  - `scene.cpp` now uses this reader and keeps the banc's `Hash` (`0xD5`) on `Placed::hash`. Its own LE-only reader is
    gone; `palette.cpp`'s stays.
- **Records** (`gsys_user2`, 32 bytes each):
  - record 0 is all zeros;
  - each DataElement × ModelElement gets `OriginalMaterialCount` records from the next free index (`base`);
  - record `base + OriginalMaterialIndex` holds `(TexcoordScale.X, .Y, TexcoordOffset.X, .Y)`;
  - `+16` holds the handle of `TextureNames[TextureIndex]` and `+24` that of `TextureNames[TextureIndex1]`. A value of
    −1 leaves the handle at 0.
  - The `+24` placement is C for DataType 5: the FS samples `rec88+16` as the uf3 array and `rec88+24` as the un3 array
    (`339fed8c1bb6097a` v42 / v49). `+20` and `+28` would be a second SH set (`shgi1`), which SageRoom does not have.
    DataType 3 sets no `TextureIndex1` here.
  - Handles are `image | sampler << 20`, with a linear, clamped sampler.
- **Per draw** (`BlankScene::bake_words` by instance, `bake_records`):
  - c4 `extra__user2_record_d0` (+0x84) = `0x80000000 | base(DataType 3)`;
  - c4 `extra__user2_record_d1` (+0x88) = `0x80000000 | base(DataType 5)`;
  - c5 `gsys_material_id` = the shape's material index (`Draw::material_index`, BFRES order = `OriginalMaterialIndex`);
  - instances are matched by `Placed::hash` against `Guid` = `"<hash>_0"`. Only the kept banc actors have a hash; the
    toml's props have none and stay unbaked (their words are 0 and they read record 0).
  - `gsys_user2` is `max(records, 64 KB)` long, zero-padded.
  - `--captured-shape` still keeps the zoo's +0x84 / +0x88, which are now the bake words.
- **Textures:** `RBake_Scene_SageRoom_G_1_1_d0_t0` (3072x1960 BC5), `_d1_shgi0_uf3` (1536x980x3 BC6H) and `_d1_shgi0_un3`
  (1536x980x3 BC7), all from the prepared store. `model.cpp`'s upload is now the free function `upload_store_texture`,
  which `GpuModel::load_texture` and `Bake` share.
- **Switch:** `--no-bake` gives the slice-12 frame (`7ea392720b5dd2f5`), bit for bit.
- **Validation:** `--validate` passes with 0 errors for the 11 items (all ok) and for the scene. The page-fault count
  is unchanged at 16.

**Region table** (mean |zoo − game|, 0..255 at 1280x720):

| Variant | Overall | Water cube | Rock wall | Stone floor | Marble floor | Gold |
|---|---|---|---|---|---|---|
| slice 12 (= `--no-bake`) | 52.3 | 91.3 | 31.6 | 7.0 | 111.7 | 92.9 |
| **now (bake)** | **14.4** | **8.2** | 30.2 | 6.1 | **8.7** | **9.4** |

Per-region means (zoo vs game, RGB):

| Region | Zoo | Game |
|---|---|---|
| gold | 156/144/61 | 158/146/73 |
| marble | 100/154/193 | 108/157/192 |
| water cube | 32/96/143 | 38/100/144 |
| rock wall | 42/33/27 | 61/62/69 |

The rock wall is now the largest gap. It is darker and browner than the game's grey-blue (I: fog, which the zoo does not
have yet; the wall is the farthest band).

Goldens: only `scene_zoo_static` changed (`c99f1ed57a445930`). The previous set is in `work/zoo/goldens_slice12`.

### Depth of field (`Renderer::present`, `--no-dof`)

The game's two DOF passes now run before the bloom (post-chain.md 8-9), in every mode, with the game's programs:
`dof_mipmap` var 1 (`fd4febf7…`/`f587b7b6…`) and `dof_final` var 208 (`036a3d0d…`/`7ec46e12…`). The stage keys are
checked at load.

- **Captured RegisterUBO** (blocks2_sage, present 1500, `U` rows of prog `0f72307d…` and `fde3faeb…`; C). These bytes
  correct the slice-12 notes above: that list had `cParam0` at +0x40 and a +0x80 member for `dof_final`.
  - `dof_mipmap` (0x90 bytes):
    - +0x00 = (480, 270, 1/480, 1/270), i.e. W/4, H/4 (I: left over, not read);
    - +0x20..+0x5f = the quad matrix rows (2,0,0,0), (0,2,0,0), (0,0,0,−1), (0,0,0,1);
    - `cDepthParam` +0x70 = (−1, 1, 0, 0);
    - `cTexParam` +0x80 = (0.5/W, 0.5/H).
  - `dof_final` (0x80 bytes):
    - `cParam0` +0x00 = (0.75, 1.681793, 5600, 0);
    - +0x20 / +0x30 = the quad rows;
    - `cMulParam` +0x40 = (0.000407164, 0, 0, 0);
    - `cAddParam` +0x50 = (−0.2242446, 0, 0, 0);
    - `cNearFarParam` +0x60 = (10, 9.99996, −0.9996448, 0);
    - **`cDepthParam` +0x70 = (−1, 1, 0, 0) exactly.**
  - Both blocks are written as captured. The frame-size members come from the target, and `cNearFarParam.xy` from the
    camera's near and far (`Tonemap::dof_near` / `dof_far`: the capture's 0.1 / 25000 with `--scene`).
- **Targets:**
  - `dof_mipmap` draws into the zoo's own `dof_` (W/2 x H/2, B10G11R11).
  - `dof_final` samples `dof_` at location 1 and the scene depth at location 0. `depth_` is now SAMPLED and in the
    pools (`depth_id_`).
  - In the texdump2_sage sequence, `dof_final` reads id 2477. That is the 960x540 target `dof_mipmap` wrote (rt47),
    not the pass-5 half-res colour (rt41).
- **`dof_final` state:**
  - colour LOAD, RGB only, blend SRC_ALPHA / ONE_MINUS_SRC_ALPHA;
  - `depth_` attached read-only (load, store NONE), depth test LEQUAL, no write;
  - `depth_` is in GENERAL for the pass (attachment and sampled at once), then goes to TRANSFER_SRC for the readback.
  - The triangle's z (−0.9996448, from −w..w to 0..1) is 0.000178, just beyond the near plane. So the test passes
    everything (post-chain.md's "near the far plane" is wrong).
- **Result:** no pixel changes.
  - The Sage Room frame is bit-identical (`c99f1ed57a445930`), and so are all 11 items.
  - The far ramp starts at 551 view units and the room is nearer than that, so alpha = sat(log2(1 + 0.68 t)) = 0
    everywhere. This matches post-chain.md's expectation.
  - A forced test (`cAddParam` = 1, so t = 1 and alpha = 0.75, since removed) did change the frame (`dcacb2121ebc230d`,
    gold 9.4 → 10.4). So the pass runs and blends.
  - `--validate`: 0 errors. Page faults: 16.
- Goldens unchanged.

### Link and Navi left out of the metrics (`--dump-depth`, `work/handover/tools/game_only_mask.py`)

The capture's frame shows Link and Navi, which the zoo does not draw. The comparison now leaves their pixels out.

- **How the mask is built** (C, from depth, no hand-drawn shapes):
  - The capture's colour-pass depth is texdump2_sage `img2068` (D32 1920x1080, standard z, near 0.1, far 25000).
    It is compared with the zoo's own depth from `--dump-depth`, converted to view distance.
  - A pixel is game-only where the game's surface is more than 5 % + 5 cm nearer than the zoo's.
  - Only connected pieces of at least 1500 pixels are kept. That leaves two:
    - Navi: 2,029 px, x 787-838, y 524-596 at 1920x1080;
    - Link: 32,783 px, x 877-1042, y 549-890.
  - The small slivers along the rock tops and cube edges are dropped.
  - The kept pieces are scaled to 1280x720 and dilated by 6 px. The result is 23,319 pixels (2.5 %), x 518-700,
    y 343-599.
  - It is saved as `work/handover/tools/game_only_mask_texdump2_sage.png`.
- **What it does not cover:** Link's shadow beyond the dilation, Navi's glow beyond it, and the UI hearts. The hearts
  are not in the depth and fall in no region.
- **Scripts:**
  - `zoo_regions.py` drops the masked pixels from every region and prints `overall (all)` beside the masked
    `overall`.
  - `zoo_vs_game.py` prints a masked image line and writes `scene_<name>_diff_masked.png` (the mask in dark purple).

| Frame | Overall (all pixels) | Overall (Link / Navi masked) |
|---|---|---|
| slice 12 (no bake) | 52.3 | 52.3 |
| now (bake, DOF) | 14.4 | **13.6** |

The named regions already avoided Link, so their numbers are unchanged. With the mask, the rock band (29.4 in
`zoo_vs_game.py`'s rock rows) is the largest remaining gap, then the top band (11.6) and the bottom floor (10.0).

## Slice 14

### Fog: no distance fog in the Sage Room capture (pass not wired)

The fog composite (post-chain.md pass 3, AglShader `fog_pre_pass` variation 2, VS `a91f8e8c326846c0` / FS
`2407c9a14d62a1d6`) was read from the translator's IR (`work/handover/tools/irshow.py`) and checked against texdump2_sage.
The zoo does not run it yet: in this capture it cannot change a pixel. It is still needed for fogged scenes (Kokiri).

- **The formula (C, IR).** With `viewZ = NLD * c3[0x9e8] + c3[0x9d0]` (`mRange`, `mNear`) and `d` the view distance:
  - first the distance (sky) fog, only when `c4[0x658] != 0`: `X = scene + (fog - scene) * s` with `fog` from
    `cSkyNormalFogColor` (`0x680`) and the in-scatter LUT (`cSkyInScatter`), and
    `s = 1 - 2^(-0.000216 * k * c4[0x668]) * (1 - m)`, `k` a distance and view-angle term, and
    `m = t * sat((1 - (1 - sat(d * c4[0x650] - c4[0x654]))^c4[0x670]) * (1 - up^c4[0x678] * c4[0x67c]) * c4[0x68c])`
    (`0x650` / `0x654` = 1 / (FogEnd − FogStart) and FogStart / (FogEnd − FogStart): 20 and 101.85 in SageRoom);
  - then the volume term: `X = X * 2^-(f * Mul(uv, w)) + f * Add(uv, w)`, `f = sat(viewZ / c4[0x5f0])`,
    `w = ln(clamp(viewZ, c4[0x5f0], c4[0x5f4]) / c4[0x5f0]) / ln(c4[0x5f4] / c4[0x5f0])` (captured `0x5f0` =
    (1, 200, 1, 1), `0x600` = (1, 1, 1, 0));
  - then `out = FogPrePass.w * (BeforeWater.w * X + BeforeWater.rgb) + (water ? FogPrePass.rgb : 0)`, alpha 1.
- **Why it is a no-op indoors (C, captured bytes).** The Sage Room's env has `0x668 = 0` and `0x68c = 0`, so `s = 0`. The
  second fog set at env `0x7f0..0x83c` has 0.85 and 0.7 in those slots (I: the palette's values, scaled to 0 for an
  interior). The fog pass's c3 is the camera block with the frame buffer at 960x540 (`+0x120..+0x12c`, `+0x920`); c4
  is the scene's environment block exactly.
- **Corrected (RE, slice 16+): the volume term is NOT small.** The earlier reading here ("rock band keeps 97-98 %", from `work/handover/tools/volfog.py`) treated the dumped #606/#608/#610 as the integrated froxel volumes. They are not: compute 889 (`1e2fcee3…`) only accumulates along depth, the dump decreases on 25 % of depth steps, and it was copied when the water draw bound it. Treat the texdump's #606/#608/#610 as unreliable. The fog composite (draw 1063) writes img2067 **in place**, so "already in img2067" does not rule fog out. See post-chain.md section 3.
- **The scene shaders' distance fades** (env `0x3c8..0x3f0`, captured (22.5, 25), (0, inf)): putting every captured env
  word below 0x420 into the zoo changes no pixel.
- So the grey-blue rock band **is** the volume-fog in-scatter (I, strong): game ≈ 1.1·zoo + (0.011, 0.021, 0.033) in HDR on the band, an additive blue floor everywhere in the upper frame; its froxel pattern correlates 0.92 with the residual. It animates because compute 882 reads a 64³ noise texture (#582). The zoo needs the four computes plus the composite (post-chain.md section 3).

### The light-set entry at env 0x540 / 0x550

Bisecting `--captured-env` found the rock band's lever: env `0x540` and `0x550` together (neither alone).

- `scene_env_procedural_lights` (`f_80493480`) fills the procedural struct from the light set: entry `[+0x18]` gives
  S +0x330 = colour x intensity (env 0x540) and S +0x340 = the light's per-view direction, w 0 (env 0x550) **C**. The
  object is skipped (zeros, direction (0, 1, 0)) when absent or disabled.
- Captured: 0x540 = (1, 1, 1, 1) and 0x550 = (0, −0.98481, −0.17365, 0), bit-equal to the main light's view-space
  direction at env 0x40. Which light object sits in that slot, and who writes the set, is not found (the set has no
  direct stores by field offset; **I**: an object left at colour 1, intensity 1 that follows the main light).
- The zoo now writes 0x540 = (1, 1, 1, 1) and 0x550 = (view3x3 · the sun's world travel, 0), the same vector as 0x40
  (`BlankScene::environment`).

| Variant | Overall (masked) | Overall (all) | Water cube | Rock wall | Stone floor | Marble floor | Gold |
|---|---|---|---|---|---|---|---|
| slice 13 | 13.6 | 14.4 | 8.2 | 30.2 | 6.1 | 8.7 | 9.4 |
| **light entry** | **12.5** | 13.3 | 8.0 | **24.1** | 6.1 | 8.7 | 9.4 |

The rock wall is 53/41/31 now (game 61/62/69): lighter, still browner than the game. This equals the whole effect of
`--captured-env` on these regions. Goldens: `scene_zoo_static` re-recorded (`32da9a517bd080ed`); the 11 items are
unchanged. The previous set is in `work/zoo/goldens_slice13`. `--validate`: 0 errors. Page faults: 16.

## Slice 15: SMAA

`present` now runs the game's SMAA (post-chain.md 16) after the tonemap; `--no-smaa` leaves it out (the present copy
reads the tonemap's target, exactly the slice 14 frame, `32da9a517bd080ed`).

- **Programs:** `agl_ndsr_vr.pck` from agl_resource's SARC (`Assets::sarc_member`), its type-6/7 items found by code key
  (26fe0c70 edges, 685adb41 blend weights, e7a39928 neighbourhood) and translated by `translate_compute`
  (translate.cpp): a copy of renderer/vk_compute.cpp's Env and translate_variant (handles in c0, integer by use, the
  grid words as NumWorkgroups, storage buffers by c0's table). Handles the code uses both ways are answered by what is
  bound: integer for the edges (i0, t4) and the weights image (i1), float for the rest.
- **c0** (`bind_compute`, after vk_compute.cpp bank_fill): grid, the 0x74-byte push block at +0x10, then the uniform
  table, storage table, texture and image handles at the offsets the control section's counts give. They land on
  post-chain.md's offsets (t3 c0+0x148, t4 +0x1f0, t6 +0x200, i1 +0x210, t3 +0xa8, t5 +0xb8, i2 +0xd0). A slot outside
  the layout fails the frame before anything is recorded.
- **u10 is read through c0, not a bank:** the weight program reads no c13; it loads `edge_count` through the guest
  address in c0's uniform table entry 10 (global memory via the window table). With a device address there it read
  the null window (zeros) and wrote no weights.
- **Targets:** edges W/4 x H/4 RG16_UINT; weights R32_UINT (mutable, sampled as RGBA8); output B10G11R11 as #649; s8
  W*H/8 u32 and s9 4 KB (16 B used), both rounded to whole 64 KB window granules (map_storage maps a whole granule).
  s9 starts {0, 0, 1, 1}; after the neighbourhood pass its first 8 bytes are cleared (the game's ClearBuffer).
- **The weight pass's grid is checked on the CPU:** present is two submissions; after the edge pass s9 is read and the
  weight pass is dispatched directly with its groups only if count <= capacity, groups <= ceil(capacity / 96), y = z
  = 1. Otherwise s9 is reset and the frame fails. Sage Room: 190,255 entries, 1,982 groups (= ceil(count / 96)).
- **Area texture:** 192x128 RG8, block-linear with runtime/nvn_layout.c's GOB bit order and block height 16 (C: the
  only combination that gives SMAA's area texture, the 4x4 orthogonal 32x32 tiles and the 16x16 diagonal ones; the
  textbook Tegra order gives row stripes).
- **Translator fix:** `DefineImages` listed a pool image variable in the entry point's interface a second time
  (spirv-val: non-unique OpEntryPoint interface) when a program has two storage images of one view type.
- `--dump-bloom` also writes `smaa_edges.bin`, `smaa_weights.bin`, `smaa_out.bin`.

| | overall (masked) | all | water cube | rock wall | stone floor | marble | gold |
|---|---|---|---|---|---|---|---|
| no SMAA | 12.5 | 13.3 | 8.0 | 24.1 | 6.1 | 8.7 | 9.4 |
| SMAA | **12.3** | 13.1 | 7.9 | 23.9 | 5.8 | 8.7 | 8.7 |

On the 25,222 unmasked pixels SMAA changes by more than 8 (game resolution), the mean error to the game falls from
64.1 to 48.6. `work/zoo/out/smaa_compare.png`: no SMAA / SMAA / game, the floor inlay. Goldens: all 12 re-recorded
(`scene_zoo_static` `ebf64694401c3003`); the previous set is `work/zoo/goldens_slice14`. `--validate`: 0 errors.
Page faults: 16.


## Slice 16: the cube-map IBL test, and sun shadows

**Cube-map IBL (a test, nothing kept).** The rock band is Obj_BrokenRock_A_01 (Model 6489, FS `d6c27ce7433e3f36`).
With the captured cube (`gsys_cube_map`, img467) and env 0x610 = 7, the rock wall stays at 23.9; the band moves by
less than 0.1 of 255. The FS's diffuse cube term is weighted by `(1 - env 0x440) x c7 0x20` and multiplied by the
albedo, and the capture has 0x440 = 1, so the game also lights these rocks with the probe SH, not the cube. The
specular cube term is small. The blue haze is not the IBL (open for RE).

**Sun shadows (shadows.md, all from the camera and the sun; no captured data).**
- **Setup:** `render/shadows.{h,cpp}`, `sun_shadow_setup`. Splits from near, far and focus; the ranges; the light
  basis; cascade 0 orthographic, cascades 1 and 2 LiSPSM; then m7 / m25 / m8 / m9 in c3, and env 0x410, 0x420, 0x428,
  0x700 and 0x4cc.
  - zoo_static's focus is 3.5, recovered from the capture's camera and env 0x230.
  - The Sage Room capture's matrices are only a cross-check (`shadow_check_capture`). Measured: view 1.5e-8, splits
    1e-6, projections 2.1e-5 / 6.1e-5 / 6.8e-3, within the fit script's tolerances.
- **Draws:**
  - `GpuModel::depth_slots` gives each opaque shape a zprepass draw and a depthshadow draw (`Draw::depth`).
  - `Renderer::render` draws the depth prepass, then the linear depth (the stand-in `shaders/nld.comp`; it matches
    img2114 to 8e-6 relative), the three cascades (1600x1600x3 D16, depth clamp on) and the mask (AglShader
    `shadow_pre_pass_merge` var 48, blend MIN into R|G, SSAO white).
  - The colour pass then binds the mask as `gsys_shadow_prepass` and the cascades as `gsys_depth_shadow_cascade`.
  - The colour pass clears its depth again (GUESS: the game's tests against the prepass).
  - `--no-shadows` turns all of it off.
- **Mask vs the game's img2079 (G, where the local light did not draw):** mean |error| 0.009; 1.4 % of pixels are off
  by more than 0.1. RE's emulator got 0.032. R differs because there is no SSAO pass (game mean 234 / 255).
- **The frame does not change** (`ebf64694401c3003`, rock 23.9, masked overall 12.3). The Model FS's shadow
  occlusion is `(1 - G) x (1 - sat((d - env 0x3e0) / (env 0x3e4 - env 0x3e0)))`, weighted by env 0x4cc.
  - The capture has 0x3e0 = 0 and 0x3e4 = 1e-7, so the factor is 0 at every distance: the sun shadow is faded out in
    the Sage Room.
  - Checked: with the captured env and G forced to 0, 29 pixels change.
  - The zoo's own fog_c words (1e30, 0) fade it out the same way.
- **Validation:** 0 errors (one warning: the zonly FS writes colour with no attachment). Arena 25.4 MB of 64. The 11
  item goldens pass; the scene golden is unchanged, so nothing was re-recorded. Page faults: 16.

## Slice 17: samples (`--scene <sample>`), dekutree

**Loading a sample.** `--scene NAME` reads `games/oot/zoo/NAME.toml`, else `games/oot/zoo/samples/NAME.toml`
(`zoo::scene_path`). A sample's `[capture]`, `[camera]` and `[environment]` tables (tools/dump/sample_from_run.py) are
parsed into `SceneDesc::s`. Everything but the camera comes from the game's files:

- **Bancs:** `Banc/GameBancParam/<base>.game__banc__GameBancParam.bgyml` `Banc.Main` ("Work/Banc/Scene/<folder>/<file>
  .bcett.json") gives `Banc/<folder>/<file>_Static` and `_Dynamic` (both read, Static first). The capture's
  `banc_files` is only a cross-check (a note when it differs). Rotation order Rz Ry Rx: **C**, 105 of 105 rotated
  Deku Tree actors match the game's c4 world matrices to 4e-7 (the other five orders fail).
- **Models:** the actor pack's ModelInfo: `Pack/Actor/<Gyaml>.pack.zs` -> `Actor/<Gyaml>.engine__actor__ActorParam
  .bgyml` `Components.ModelInfoRef` (following `$parent` inside the pack) -> `Component/ModelInfo/*.bgyml`
  -> `Model/<ModelProjectName>.<FmdbName>.bfres.zs`. The file-name rule is the fallback. Deku Tree: 204 actor kinds
  by ModelInfo, 0 by file name; 435 kept actors (76 kinds: areas, anchors, air walls, effect locators, StartPos, the
  terrain actors `InsideTheDekuTree_0N`) have no model. Examples the old rule missed: Obj_Rupee_Green ->
  Obj_Rupee.Obj_Rupee, Obj_WaterPlane_A_01 -> Land_WaterPlane_A.Land_WaterPlane_A_01.
- **Palette and world:** world = WorldParam `<base>` (with parents); palette (`hr::world_palette`): the
  `BasePalette_Bluesky` time table's entry in force at the sample's `hour` (Pack/EnvPalette.pack
  `ResEnvPaletteTimeTable`; the last entry whose Hour:Min is not after the clock), else `DefaultEnvPalette`.
  InsideTheDekuTree -> palette InsideTheDekuTree (EV 2.88 = the capture's; sun travel (0, -1, 0) = the capture's,
  BgDifIntensity 0). zoo_static resolves to SageRoom / SageRoom as before. Cloudy / weather not read.
- **Camera:** `BlankScene::sample_camera` + `sample_m0` (the sample's view, view-projection, projection, inverse view
  as m0 / m4; m22's view, inverse view, projection); `camera` holds eye, eye + forward, up, fovy, near, far for m1 and
  the rest. The shadow focus uses the sample's `look_at` (env 0x230, added to sample_from_run.py's `[camera]`).
- `--scene-only PREFIX` (repeatable): only the placed actors whose name starts with a prefix (an A/B test).

**The arena.** All banks are read-only, so `bind_banks` now shares c0, c2, c1 and the address tables by content
(`alloc_shared`) like the uniform blocks: zoo_static 25.4 MB -> 0.9 MB, Deku Tree (1655 instances, 11493 draws with the
depth passes) 11.3 MB. And `Renderer::render` records with `Device::run_or_drop`: a frame whose arena overflowed is
dropped unsubmitted, so the overflow path no longer reaches the GPU (it was not forced).

**Run time** (CPU profile, `perf record -e cpu-clock:u --call-graph dwarf --user-callchains`: kernel and plain `-g`
callchains are not allowed at perf_event_paranoid 2). Three hot spots, outputs bit-identical (zoo_static, dekutree,
the 11 items):
- `Arena::alloc_shared` compared each candidate against the arena's own bytes: host-visible, write-combined device
  memory, so every hit read it back (92 % of a Deku Tree run). It now keeps a host copy of each shared allocation, hashes
  in four 8-byte lanes, and a frame's storage buffers (`SceneInputs::storage` by name: the same for every draw) are
  built and placed once per frame instead of copied and hashed per draw (gsys_user2 is 64 KB).
- Textures: every model uploaded its own copy (Kokiri: 3309 loads of 1361 textures, 9.3 GB decompressed and uploaded).
  `hr::TextureCache` (model.h; `GpuModel::textures`, set by `run_scene`) shares them by stored name with a count
  (Kokiri 1.3 GB). Image ids change, pixels do not.
- `TexStore::read` decompresses a texture's zstd frames on up to 8 threads.
- Deku Tree: 90 s -> 3.0 s wall (load 5.0 -> 2.3 s, render + present x2 84.8 s -> 0.25 s). Kokiri: 34 s after the first
  fix -> 3.5 s (load 31 s -> 2.5 s, render x2 2.4 -> 0.6 s). What is left is mostly zstd (textures, bfres).
- Validation: 0 errors on all of dekutree and kokiri_day.

**Comparison:** `work/handover/tools/sample_vs_game.py <sample> [out]` (side by side, diff, masked diff, a 3x3 grid);
`game_only_mask.py --sample <sample> <zoo depth>` picks the texdump's first non-constant D32 1920x1080 image (img3014
for sample_dekutree). The mask is "game nearer than zoo": with missing geometry (terrain) it also hides that.

**dekutree** (golden `work/zoo/goldens/scene_dekutree.png`, `8029e969aa320ee7`; 1655 instances, 204 models, load
2.3 s, render + present x2 0.25 s; validation 0 errors):
- Geometry and camera line up with the game frame (walls, cliffs, the Deku emblem, the spider-web disc rim).
- **Almost black** (masked mean |diff| 31.5; zoo 1-3 / 255): the room is lit by the ambient probe, which the zoo does not
  produce. The game has env 0x220/0x224 = 1, 0x440/0x444 = 1 (the probe SH ambient on, the diffuse cube off), cube LOD
  0x610 = 7 and gsys_user1 +0x30..+0xbf. An A/B with the capture's gsys_user1 and gsys_environment
  (`--captured-storage`, captured_storage.py `gsys_user1=0x120681f00 gsys_environment=0x124c90000`) lights it up:
  masked 21.8, within 8: 6 % -> 42 % (`work/zoo/out/scene_dekutree_captured_ambient_vs_game.png`). Producing these from
  the game's passes is the RE ambient agent's spec (ambient-probe.md).
- **Missing: the floor is terrain.** The game's floor draws (program c03eaa16b910a708, indexed, no c4; texture arrays
  MaterialAlb / MaterialCmb 1365x1365x90) are the terrain of the Static actors `InsideTheDekuTree_01..05`
  (romfs `TerrainArc/InsideTheDekuTree_0N`, `_B01.tscb`). Not implemented. The zoo shows the clear colour there.
- Also missing: the foliage scene (Foliage_Moss / Turf / ShootLeaf / Flower / impostors at one pseudo-position), the
  light shaft and volume fog, local lights, particles (water drops), Link, Navi.

## Slice 18: kokiri_day

`--scene kokiri_day` (golden `work/zoo/goldens/scene_kokiri_day.png`, `773a523a689f9c9d`; 3666 instances (187
Static, 3479 Dynamic), 397 models, 28878 draws with the depth passes (138 translucent, 49 water); load 4 s, render +
present x2 0.65 s; validation 0 errors). Palette KokiriForest_Noon from the time table at 12:00, EV 10 and the sun's
travel equal to the capture's.

**Water after the colour copy.** The two frames differed: `Land_Kokiri_WaterPlane_A_01/_02` are opaque (the game draws
them with blending off and depth write on, k2 1920x1080) and sample `gsys_color_buffer`, which the zoo copied only before
the first translucent draw, so frame 0 read an empty copy and frame 1 frame 0's. `Renderer::render` now puts every opaque
draw that samples `gsys_color_buffer` after the other opaque draws and the copy (`FrameStats::water`). In the game the
buffer (`#4204` in sample_kokiri_day, 960x540 B10G11R11) is the previous frame's finished scene, fog and Link included
(C, the texdump): a feedback the zoo replaces by this frame's opaque colour. No golden changed (Deku Tree has 7 such
draws, zoo_static none).

**The static depth shadow's gate** (shadows.md STOPGAP(static-shadow-gate)): `SceneDesc::static_depth_shadow` = GameBancParam
`SceneShadowSetting.IsEnableStaticDepthShadow` (`$parent` followed); when set, env 0x3e0..0x3ec = (BakeShadowStartDist,
StaticDepthShadowEndDist) twice from `System/GameGraphics/ModelSceneEnvParam/Default` (Bootup pack): 10, 20. Otherwise
(0, 1e-7) twice (`BlankScene::shadow_fade`). The zoo wrote (1e30, 0, 1e30, 0) there before under the layout's name
`fog_c_start` / `fog_d_start` (block_layouts.json's names for these words are wrong); the old and new values give the
same pixels in Sage, Deku Tree and the items. In Kokiri the gate makes the cascades' shadow show near the camera (the
tunnel's walls).

**Bake:** already per map: 9 of the 12 `KokiriForest_Child_G_x_y.bkres.zs` files hold records for placed actors (2413
baked actors); 5 of 27 bake textures are not in the prepared store (G_2_4 d0_t0, G_3_2 all three; GUESS: the store
predates them or they are unused).

**Against the game** (`sample_vs_game.py kokiri_day`, `work/zoo/out/scene_kokiri_day_vs_game.png`): mean |diff| 55.4,
masked 44.2 (the game-only mask is 23.5 % of the frame: Link, Navi and everywhere the terrain and grass are nearer).
Geometry and camera line up (the tunnel's opening, the sign, the tree). What renders: the Land_ props, rocks, cliffs,
trees, the sun with cascades, the bake. What is missing:
- **Terrain** (the path and the forest floor): through its hole the zoo shows sunlit rocks and the stream bed the
  terrain covers in the game (bottom centre zoo 81 vs game 22).
- **Ambient** (probe SH): the tunnel walls are black (game 29/21/17 on the right).
- **Fog** (volume and distance): the game's opening is a bright haze (centre 208/200/182, zoo 25/22/11). Done in slice 19.
- **Sky**: a dark band at the top where the game is white haze.
- Foliage (grass, ferns), particles (leaves), Link, Navi; 3 models with no program for the slot (the cube-map model, two
  trophy statues).

## Slice 19: volume fog

The froxel chain and the composite of [post-chain.md](post-chain.md) 3 / 3a, from the game's programs and the game's
files (palette, WorldParam, camera, sun); `--no-volume-fog` turns it off (scene mode only: the item sheets are never
fogged). The frame without it is the slice-18 frame (`zoo_static` `--no-volume-fog` = `ebf64694401c3003`).

- **Programs** (`Renderer::load_fog`, AglShader `volume_fog`, code keys and local sizes checked): the variations without
  clustered lights *and* without occlusion culling, 0 (`c4c84220`, STEP 0), 8 (`735456b1`, STEP 1), 16 (`f5a6dff6`,
  STEP 2) and 24 (`1e2fcee3`, STEP 3). Variation 16 instead of the spec's 20 (`0a55781f`, CL 1): the zoo has no local
  lights, and CL 0 reads neither `ViewProjData` (9.5 MB) nor `EnvObjData`. The composite: `fog_pre_pass` variation 2
  (`a91f8e8c` / `2407c9a1`).
- **Slots** (reflection locations = c0 slots): variation 0 binds s0 `SceneShadingAnalyzeInfo` (gsys_user1's bytes) and
  s1 `ProbeReference` (0x40 zero bytes: null probe pointers, their global loads read the null window); the spec's s2 is
  the OC 1 layout. Textures as post-chain.md 3a, with these stand-ins: the static shadow, both projection shadows
  (incl. the ShadowClouds asset: not loaded) White2D; the inner mask and the height map Black2D; the noise `#582` a
  mid-grey 64^3 R8; the history (set A) cleared, cIntParams.z = 0 (a first frame).
- **Volumes** (`renderer.h`): set A / set B (128x72x96 B10G11R11 x2 + R16F), the light probe pair (64x36x96), HalfInfoRaw /
  HalfInfo (64x36x48 RG8), the noise; each a pool id that is both the 3D texture (binding 2) and the 3D storage image
  (binding 7 + 2): `Pool::add_volume`. All cleared before the chain. Grids ceil(dims / local); the programs bound their
  writes by `ceil(cResolutionScale x dims)` (C, their IR: 881's grid covers 40 rows of 36, its early exit drops the
  rest), and cResolutionScale is clamped to <= 1.
- **Order** (`Renderer::render`, after the colour pass): depth_ to GENERAL, the linear depth of the final depth (nld_,
  the stand-in), the volumes cleared, 879 -> 881 -> 882 -> 889 with a compute barrier after each, then the composite: the
  colour copied to `fog_src_` (cDstBuffer), drawn over in place (no blend; FogPrePass / BeforeWater (0, 0, 0, 1) as
  captured, so the output is the volume term). The DOF and bloom follow in `present` as before.
- **SceneContext** (`BlankScene::volume_fog`, block_layouts.json `volume_fog_scene_context`): matrices from the camera
  block, cParams (start, end, clock 0, zpow), cLightColor (env +0x50's rgb, VolumeFogMainLightScale), cLightDirection
  (the sun's travel, 1/zpow), cLightParams, cIntParams (0 lights, the frame, history off), wind (0, 0, 0, 1) (I: random
  in the game), cResolutionScale, cGlobalFogParams 1, the two identity matrices at +0x220, the noise and both fog layers
  (`hr::volume_fog_scene`, palette.cpp). The palette reader now flattens nested dictionaries ("VolumeFogParams1.MieDensity",
  "VolumeFogNoiseParams.Noise1Velocity.Y"), so a $parent's nested fields merge one by one (C: Kokiri's WindScale 0.75
  and Noise2Velocity come from SpecialField, as captured). Checked against the captures' SceneContext: all fog-layer
  words of Sage and Kokiri day reproduce. Not followed: UseHeightMap (Kokiri fog 1: flag bit 5 left clear, no height
  map), the water fogs and the area fogs (zeros).
- **Environment** (scene mode with the fog): +0x5e0 cSkySunDir, +0x5f0 (start, end, zpow, 1), +0x600 cResolutionScale,
  +0x640..+0x68c the sky fog from the palette (1/SfParam_far, 1/(FogEnd - FogStart), FogStart/(FogEnd - FogStart),
  SfParam_attenuation, _horizontal, AfParam_*, FogColor; constants 3, 1, 1, 0.7 as captured). **+0x668 (the sky scatter
  fog's density) is left 0**: it is SfParam_density when the palette's VolumeFogDisableScatterFog is false (I: Sage true
  -> 0, Kokiri false -> 0.85 = the default), and the term it weights reads `cSkyInScatter` (the sky's in-scatter LUT),
  which the zoo does not make.
- **Camera block m22**: the scalars after near / far (`+0x9d8..+0xa0c`, `+0xbd0..+0xbe4`; the AglDepthBufferExView
  layout, reproduced from the Sage capture's words) are now written for the zoo's own and the samples' cameras: the
  composite reads mRange +0x9e8, n/f +0x9ec, mTanFovyHalf +0xa04 and the depth reconstruction +0xbd0 / +0xbd4. No model
  frame changes (checked: kokiri_day without the fog has the same hash with and without these words).

| | before (`--no-volume-fog`) | volume fog |
|---|---|---|
| zoo_static rock wall | 23.9 (zoo 54/42/32, game 61/62/69) | **5.0** (zoo 62/61/67) |
| zoo_static overall masked (all) | 12.3 (13.1) | **6.8** (7.8) |
| zoo_static water / stone / marble / gold | 7.9 / 5.8 / 8.7 / 8.7 | 4.2 / 3.3 / 7.9 / 5.8 |
| kokiri_day masked (all) | 44.1 (55.4) | **20.2** (25.6) |
| kokiri_day top centre (the opening) | zoo 25/23/14, game 208/200/182 | zoo **207/196/174** |
| kokiri_day middle centre | zoo 68/59/28, game 153/145/130 | zoo 126/111/73 |
| dekutree masked | 31.5 | 31.8 (no light in the room: the fog only attenuates) |

Per-froxel in-scatter (set B, Sage) against the texdump's `#606` slice means: slices 0-8 at 75-95 % of the game's
(0.00078 / 0.0015 / 0.0025 vs 0.0010 / 0.0021 / 0.0036 at the front), 24-48 within 10-30 %; from slice 56 (22 m) the
zoo is ~0 where the game keeps 1.3e-4 in green / blue (I: the light probe, ProbeBakeLightScale 1, which the zoo feeds
null pointers). Images: `work/zoo/out/fog_sage_rockband.png` (rows: no fog, fog, game) and
`work/zoo/out/fog_kokiri_opening.png` (no fog | fog | game). `--dump-bloom` also writes the volumes
(`bloom/fog_*.bin`, HSTEX 2D of height x depth rows). Validation 0 errors (zoo_static, kokiri_day, dekutree); page
faults 16. Goldens: the three scene goldens re-recorded (zoo_static `467487ca05374782`, kokiri_day `9e3965d9d43f52d9`,
dekutree `1cac17151386a411`); the previous set is `work/zoo/goldens_slice18`.

## Slice 20: the ambient probe's env words and sky SH from game files

From [ambient-probe.md](ambient-probe.md). Before this slice the zoo zeroed the ambient words for every scene but
the Sage Room, and the Sage Room copied them from its capture. Without 0x440 the Model FS drops the SH ambient branch
(bake lightmap x sky SH + the bake's own light SH), so the Deku Tree, which has no sun, came out black.

- **Env words** (`BlankScene::environment`, all scenes and item sheets):
  - 0x220 = DirectionalLightBounceScale, 0x224 = SkyLightBounceScale (palette, default 1 when the palette chain lacks
    them, as in InsideTheDekuTree: the capture has 1);
  - 0x440 = 0x444 = 1 (every capture; the Volume flags' source is not read);
  - 0x460..0x46c = CubeMapAmbientColor (I: palette value 0x79; (1, 1, 1, 1) in every palette read);
  - 0x610 = 7 (the game's 8-mip probe cube; the zoo binds a 1x1 black cube, which clamps any LOD).
- **Sky SH**, gsys_user1 +0x30..+0x6c (`zoo/render/ambient.{h,cpp}`): `sky_analyze` (499dbfd0) on the CPU, the 1024-point
  Fibonacci sum of ambient-probe.md 1a. `sky_light_block` builds its c3 from the palette and the sun:
  - -travel, 1, SkyLightAdhocScale;
  - k = 2^-EV' x FogColor.a, and with k > 0: AfParam_attenuationForGrd, max(AfParam_attenuationForSky, 0.5) and 0.3
    (else 0, 1, 1);
  - FogColor.rgb, 1.

  It reproduces the captured blocks of texdump2_sage, sample_dekutree and sample_kokiri_day word for word. The SH
  equals `ambient_record.py`'s (5e-5 of the captured record).
- **(Removed in slice 35) the captured sky LUT:** `load_capture_sky_lut` and the CPU `sky_analyze` are gone. The LUT
  is baked and `sky_analyze` runs on the GPU (slice 35 below).
- **Cube mean** +0x80..+0x8c: still the Sage Room capture's record words for the SageRoom palette (stopgap, kept).
  Elsewhere it is zero, the mean of the black cube the zoo binds. It only divides the specular-cube factor
  (`min(lum / +0x8c, 1)`, NMin, so 0 gives 1), and that factor multiplies the black cube.
- The run prints one `zoo: ambient:` line: the words, the light block, the SH and where the LUT came from.

| | before (HEAD 484947e0) | slice 20 |
|---|---|---|
| zoo_static overall masked (all) | 6.8 (7.8) | 6.8 (7.8) (pixels change by a few levels) |
| dekutree masked (all); within 8 | 31.8 (30.1); 6.0 % | **23.8** (23.3); 39.6 % |
| kokiri_day masked (all); within 8 | 18.9 (24.5); 52.7 % | **18.7** (24.8); 57.5 % |

- **Deku Tree:** the walls go from 1/1/0 to about 19/18/5 (game 22/23/7 at the top left). The A/B with the capture's
  gsys_user1 and gsys_environment (`--captured-storage`, together or each alone) gives the same 23.8: the zoo's ambient
  inputs now match the capture's. The slice-17 figure of 21.8 for that A/B predates the volume fog. What remains is the
  missing terrain floor and foliage and the fog stand-ins; the centre cells are the floor and the light shaft.
- **Kokiri:** the gain is small. The SH branch multiplies the bake's per-texel SH, and only baked instances have records
  (others read user2 record 0 = zeros). The inside of the hollow trunk and the cliff faces get lighter. The bottom-centre
  and middle-left cells were already brighter than the game (missing terrain and grass), and they get brighter still.
- Images (zoo before | after | game): `work/zoo/out/ambient_dekutree.png`, `work/zoo/out/ambient_kokiri_day.png`.
- **Goldens** (previous set `work/zoo/goldens_slice19`):
  - all 14 re-recorded: zoo_static `fe1a348da5ef7ca5`, dekutree `0648ca395a6bd5c5`, kokiri_day `1000eef932e26721`;
  - the 10 items that changed differ by 1-13 pixels, max 1-2 levels, the CrumblingGanonCastle rubble 12: 0x460 / 0x610
    and the computed SH replace zeros / the copied words;
  - kokiri_day also carries 484947e0 (gsys_*_only), whose golden had not been re-recorded: that commit alone gives
    `9ffac47ac0dfb8e6`, masked 20.2 -> 18.9.
- Validation 0 errors; page faults 16.


## Slice 21: the terrain

From [terrain.md](terrain.md). `zoo/render/terrain.{h,cpp}` draws the maps' TerrainArc scenes with the game's
TerrainGround programs. All the terrain's draws are one more `GpuModel` instance at the identity. Its meshes, tile
textures and blocks are made from the game files, with the two stopgaps listed below. `--no-terrain` turns it off, and
with it the frames are byte-identical to the slice-20 goldens.

- **Scenes** (`zoo/scene.cpp`):
  - `TerrainSceneName` and `TerrainSceneCategoryForBake` come from the GameBancParam chain (Kokiri: `KokiriForest_01` at
    the origin).
  - Banc actors that have a romfs `TerrainArc/<name>/` folder are also terrain scenes. Their scene file is the member
    `TerrainArc/<name>.tscb` of `Pack/Actor/<name>.pack.zs`, placed at the actor's Translate (Deku: `InsideTheDekuTree_01..05`,
    W = 125 m each).
  - The run prints one `terrain` line a scene.
- **Meshes:** terrain.md 5, the 32 and 16 grids. They are u16 triangle strips with primitive restart, and the base
  instance is log2 N (the VS reads `BaseInstance`). A new `Draw` field each covers the strip, the base instance and a
  draw's own blocks.
- **Tile textures** are the TARB GPU parts, deswizzled on the CPU (GOB order, terrain.md 3):
  - height R32F;
  - material RGBA8 x2;
  - bake_ao BC5 and bake_gi BC6H x6;
  - custom RGBA8.

  Each one is loaded once per (area, kind). `MaterialAlb` / `MaterialCmb` come from the texture store. The buffers are
  sized from the data; every copy is checked against them.
- **Normal map:** made **on the CPU** with terrain.md 4's fit (k = 1/1040, edges clamped, 9 mips, each one bilinear
  sample of the one before), not with the game's `gen_normalmap` program.
- **Bake variant:** by `TerrainSceneCategoryForBake` (GUESS).
  - 3748694268 (seen on HyruleField_Adult): adult, then plain, then child.
  - Other values (the child maps): child, then plain, then adult.
  - No value (Deku): plain first, because `InsideTheDekuTree_03`'s `.child.` bake files are all zero.
- **Selection:** terrain.md 6's CDLOD for the scene's eye:
  - 3D distance to the node's box, whose height range comes from the deepest height area;
  - **no frustum test** and no occlusion, so tiles behind the camera and the ones the game culls are drawn too (depth
    hides them);
  - LOD 0 (program 48, prepass `terrain_zonly` 2) for whole max-level tiles whose centre is within the leaf level's
    morph start horizontally;
  - program 24 (prepass 54) for everything else.
  - Deku: 170 tiles (39 LOD 0, 44 on the 16 grid). Kokiri: 127 tiles (10 LOD 0, 46 on the 16 grid).
- **Blocks:**
  - `gsys_user0` per scene: W, max height, 100; the offset; the eye; 260 and 1/260; the material rows; the LOD rows
    (start_0 = end_1); the snap table 2^k.
  - `gsys_user1` per tile (terrain.md 5).
  - user0 0x50..0x9f stays zero, and user0 +0x10 .x / .z are not read by these programs (from their IR).
- **Depth and shadows:** every tile has its prepass draw in `depth[0]` and `depth[1]`, so it goes through the depth
  prepass and the sun's cascades: it casts, and it receives through the shadow mask. The volume fog applies as to any
  opaque draw.
- **Deviations:**
  - FS48 alpha is a soft edge against `gsys_depth_buffer` (terrain.md 8). The zoo binds the neutral Depth1 there, so
    alpha = 1 and the LOD-0 tiles are opaque.
  - The colour pass re-clears depth, so terrain draws there write depth with LEQUAL. The game uses dw 0 after its
    prepass.
- **Hiatus seams are not drawn.** No crack was visible in the dekutree and kokiri_day frames, but they were not
  searched for systematically. Cracks would show along the edges between 32- and 16-grid tiles or between levels where
  the CDLOD morph does not close the gap.
- **STOPGAPS (from captures):**
  1. The material block c5 (`kMaterialLod0` / `kMaterialLod1`, terrain.cpp) is the archive's `gsys_material`
     defaults with the captured words over them. The c5 block is identical in sample_dekutree, sample_kokiri_day,
     sample_hyrulefield_child and sample_kakariko_child.
  2. The user1 +0x48/+0x4c fade: (1/55, -5/55) for `InsideTheDekuTree*` as in sample_dekutree, (1/27, -5/27) for
     every other scene as in sample_kokiri_day. Its source is not found.

| | before (slice 20) | slice 21 |
|---|---|---|
| zoo_static masked (all) | 6.8 (7.8) | 6.8 (7.8): no terrain, frame unchanged |
| dekutree masked (all); within 8 | 23.8 (23.3); 39.6 % | **23.6** (19.1); 39.4 % |
| kokiri_day masked (all); within 8 | 18.7 (24.8); 57.5 % | 19.0 (27.9); 56.3 % |

- **The game-only masks were made from the slice-17/18 zoo depth, which had no floor.** Most of the terrain's pixels
  were therefore counted as "game in front" and fall in the masked-out part. On the pixels the terrain changed (more
  than 4 levels):
  - dekutree: 34.1 % of the frame, |diff| 34.8 -> **22.2**;
  - kokiri_day: 13.8 %, 57.2 -> **79.5**.

  Regenerating the masks (`game_only_mask.py`, `--dump-depth`) would make the masked number cover the terrain.
- **Deku Tree:** the floor around the web, the paths and the slopes are now drawn. The centre cells stay dark: the web,
  the light shaft and the fog stand-ins.
- **Kokiri:** the ground in front of the hollow trunk is drawn, a leaf-litter path with moss. In the game the same
  ground is covered with grass (foliage, not drawn) and shadowed. The zoo's ground is lit by the sun and brighter, so
  those pixels get worse. The far ground hides the under-map rocks the zoo showed before.
- Images (zoo before | after | game): `work/zoo/out/slice21_terrain_dekutree.png`, `work/zoo/out/slice21_terrain_kokiri_day.png`,
  `work/zoo/out/slice21_terrain_kokiri_day_ground.png` (the ground crop).
- **hyrulefield_child** does not run, independent of the terrain: `zoo: no file
  WorldMgr/WorldParam/MainField.game__wm__WorldParam.bgyml` (its WorldParam chain names a parent the romfs dump does not
  hold as a loose file).
- **Goldens** (previous set `work/zoo/goldens_slice20`):
  - dekutree `81a0542917e9dcb3` and kokiri_day `e4fe7b3da5e63df1` were re-recorded: the terrain is drawn;
  - zoo_static and the 11 items are unchanged.
- Validation 0 errors; page faults 16 before and after every run.
- Tools: `tools/dump/terrain_mesh.py` (checked again: `terrain_mesh_kokiri` vertices and indices match) and
  `tools/dump/terrain_select.py`, moved from work/handover/tools.

## Slice 22: the static depth shadow

From `zoo/render/shadows.h` StaticShadow. If GameBancParam `SceneShadowSetting.IsEnableStaticDepthShadow` is set and the sun's
shadow is on, the zoo draws the game's static depth shadow and runs the mask's variation 51. `--no-static-shadow` turns
it off; kokiri_day is then byte-identical to the slice-21 golden (e4fe7b3da5e63df1).

**The premise was wrong.** The static map does not light or shadow the far field. It feeds only the mask's A, which the
Model FS uses near the camera (faded out 22.5..25 m) as an AO-like factor. Past 20 m only the bake shadows. Measured on
kokiri_day by the zoo's view distance, masked, as mean |diff| (zoo mean / game mean):

| Distance | Pixels | Before | After |
|---|---|---|---|
| 0-10 m | 62% | 16.5 (25.3 / 10.6) | 16.7 (19.3 / 10.6) |
| 10-20 m | 2% | 88.8 (159.4 / 73.2) | unchanged |
| more than 25 m (the far forest) | 13% | 20.6 (174.5 / 187.4) | unchanged |

The far forest is darker in the zoo than in the game, and A cannot reach it.

- **Scene** (`zoo/scene.cpp`): it reads `ManualStaticDepthShadowAABBMin/Max` and `IsEnableAutoCalcSDShadowAABB`, each
  through the `$parent` chain. If the auto fit is set (its code is not read) or the box is missing, the static shadow
  is off and the run says why.
- **Setup** (`static_shadow_setup`, `zoo/render/shadows.cpp`): the box's ortho fit along env 0x170. It matches the
  Kokiri capture's c3 0x3170 to 1e-8. The `StaticShadow` holds:
  - the light view, the projection and c3 0x3170;
  - env 0x3c8/0x3cc = 25 - SsaoDistDampWidth / 25;
  - env 0x3f0..0x3fc = 1/8192, 1/8192, 0, 0.5;
  - env 0x400/0x404 = StaticDepthShadowEndDist / +5.

  Stopgaps (the capture's values, sources not traced): the 25, the +5 and 0x3f0..0x3fc.
- **Maps** (`Renderer::make_static_maps`): 12288² D16 fine and 4096² D32F coarse. They are made on first use, after a
  check against the device's image, framebuffer and viewport limits, and cleared to 1.
  - They are drawn once per `StaticShadow`, in a submission of their own before the frame (the game draws them at load).
    The arena and the placed storage buffers are reset after it.
  - The casters are the opaque draws' `depthshadow` programs (`Draw::depth[1]`), with depth clamp, gated by
    `Draw::static_caster`:
    - render info `gsys_dynamic_depth_shadow = 1`, or the `gsys_static_depth_shadow_only` shapes (`Draw::static_only`),
      which are new draws that only this pass draws;
    - not the terrain.
  - With this rule the coarse map covers the game's #3655 texel for texel (0% missing, 1.4% extra). The depths are
    within a median of 4e-4.
  - The coarse map is drawn with a polygon offset: constant 1000 r, slope 5, clamp 0.005. This is a STOPGAP fitted to
    #3655's bias, which the game makes some other way.
- **Mask:** AglShader `shadow_pre_pass_merge` variation 51 (FS `ce62c81dd5a4d9b0`):
  - write mask R|G|A, blend MIN;
  - c2+0x38 the fine map and c2+0x40 the coarse one, both with the cascades' sampler (white border; its compare twin
    for the fine map's gathers);
  - c2+0x48 SSAO, white;
  - c5 0x100 bytes as captured.

  The colour pass also binds `gsys_static_depth_shadow` to the coarse map; no Kokiri colour draw reads it. A against
  the game's mask (img3666): mean |diff| 11.2, was 160.9.
- `--dump-bloom` also writes `bloom/static_coarse.bin` (the D32F map).
- **Numbers, kokiri_day** (sample_vs_game, before → after):

  | Measure | Before | After |
  |---|---|---|
  | all | 27.9 | 28.0 |
  | masked | 19.0 | 19.2 |
  | within 8 | 56.3% | 52.4% |
  | bottom centre (zoo vs game's 22/24/16) | 97/89/41 | 88/80/37 |

  Image: `work/zoo/out/static_shadow_kokiri.png` (zoo before | after | game).
- **Goldens:** scene_kokiri_day re-recorded (4e93e713efc477a4). dekutree and zoo_static have no static shadow and are
  unchanged; the 11 items are unchanged. The slice-21 set is in work/zoo/goldens_slice21.
- **Leads for kokiri's remaining brightness** (not this slice):
  - The game's cascades (mask G) shadow the near ground below the camera; the zoo's do not.
  - The zoo's G is 0 beyond about 25 m where the game's is 1. f0 hides it in Kokiri.
  - The zoo does not honour `gsys_dynamic_depth_shadow = 0` in the cascades (the billboard trees cast there).
  - gsys_projection1 (KokiriForest_shadow_leaves) is unbound.
  - The game frame has foliage that the zoo lacks.

## Slice 23: the sun's casters and the leaf projection shadow (Kokiri)

From `zoo/render/model.cpp` (the caster flags). kokiri_day was lit too much by the sun. There were two causes, and the second
matters more:
- **The cascades had the wrong casters (I).** The terrain and the Bakeable actors cast into the zoo's cascades, so the
  tunnel shadowed itself and the mask's G was mostly 0. The game leaves both out when the map has the static depth
  shadow, and it also leaves out every material with `gsys_dynamic_depth_shadow = "0"`.
  - Fixing the casters alone made the zoo too bright: the tunnel became sunlit, bottom centre 190/179/82.
- **The leaf projection shadow was unbound (C).** In the game, the tunnel and the ground are darkened by
  `gsys_projection1` (KokiriForest_shadow_leaves) through c3 m5 rows 3-5 with m6.y = 1, not by the cascades.

Code:
- `Draw::cascade_caster` in `model.cpp`;
- `Placed::bakeable` from the banc in `scene.cpp`, and `Instance::static_cascade_skip`, which `main.cpp` also sets for
  the terrain; `renderer.cpp`'s depth pass skips those in the cascade layers when the static shadow is on;
- `SceneDesc::proj_shadow_b` and `read_proj_shadow` in `scene.cpp`;
- `projector_tex_rows` in `shadows.cpp`;
- `BlankScene::proj_b_*`, written into m5 and m6 by `context()`;
- `main.cpp` uploads the texture and binds `gsys_projection1` with a clamp sampler through `systex_handles`;
- the `--bakeable-cascades` and `--no-projection-shadow` flags undo the two changes;
- `read_shadow(3..5)` and `--dump-bloom` write `bloom/cascade0..2.bin`.

Numbers, kokiri_day:

| Measure | Before (4e93e713) | After (af5a53fb) | Game |
|---|---|---|---|
| all | 28.0 | 21.7 | |
| masked | 19.2 | 19.8 | |
| within 8 | 52.4% | 36.1% | |
| bottom centre | 88/80/37 | 16/13/5 | 22/24/16 |
| bottom left | 15/13/4 | 65/57/15 | 7/9/3 |
| mask G mean | 89.5 | 246.7 | 230.7 |
| mask G, bottom centre | 57 | 239 | 194 |

Image: `work/zoo/out/sunmask_kokiri.png`. Its top row is zoo before | after | game. Its bottom row is the masks, with G
in red and green and A in blue.

Goldens:
- scene_kokiri_day was re-recorded as af5a53fb7a25cde6.
- dekutree, zoo_static and the 11 items are unchanged. Neither scene has a ProjShadowB: their EnvSet is Dungeon.
- The slice-22 set is in work/zoo/goldens_slice22.

The SMAA edge list (76290 entries) fits again. The lit tunnel of the casters-only stage had overflowed it.

Left:
- The zoo has no foliage, and foliage is most of the game-only cascade texels and much of the frame.
- The zoo has no SSAO: the mask's R is 255 against the game's 198, and 133 in the game's bottom left.
- The left tunnel wall (bottom left) is still brighter than the game's.
- The projection's swing animation and projection A (clouds) are not drawn.
- Where the game reads Bakeable is not traced.

## Slice 24: terrain holes, masks with terrain, hyrulefield_child

**The Deku Tree's "curtains" were terrain holes (C).** See [terrain.md](terrain.md) 5 "Holes".
- A material texel with layer-0 R >= 128 is a hole, and its height is 0. The zonly FSs and FS 24 discard there; FS 48
  (LOD 0) does not.
- The game hides LOD-0 holes with the prepass (dw 0 after it). The zoo's colour pass re-clears depth, so the LOD-0
  tiles drew their holes' cliffs. The see-through yellow sheets were InsideTheDekuTree_04's L3 tiles at z = -16.875,
  blended by FS 48's soft edge.
- Fix (`terrain.cpp`): each LOD-0 tile gets a hole-discarding depth draw as `Draw::mask_depth`, and its colour draw
  tests EQUAL with no depth write (as the alpha-tested models do).
- **STOPGAP:** the mask draw is program 54, not the game's terrain_zonly 2. zonly 2's VS lowers the height by 0.05,
  biases clip z by -0.005 view z, and pushes vertices nearer than 4.5 m past the far plane, so its depth never equals
  48's. EQUAL against it lost most of the floor (LEQUAL too, near the camera). Program 54's position is 48's. The
  prepass and cascades still use zonly 2 for LOD 0, as the game does. The game's colour depth func is not captured.

**Game-only masks with terrain.** The masks were rebuilt from `--dump-depth` frames that include the terrain
(`game_only_mask.py --sample <s> <depth>`; sage: `game_only_mask.py texdump2_sage <depth>`).
- dekutree's mask is down from 48.2% to 30.8%: the floor is no longer masked.
- What stays masked is nearer in the game than the zoo's terrain by 0.3-1 m, which is grass, leaves and Link (not
  drawn by the zoo).
- kokiri_day's mask: 23.5% to 21.2%. sage: 2.5%, unchanged.
- Images: `work/zoo/out/slice24_mask_dekutree_old_new.png`, `slice24_mask_kokiri_old_new.png` (old | new, purple =
  masked).

| Sample | all | masked (old mask) | masked (new mask) | within 8 |
|---|---|---|---|---|
| dekutree | 19.1 | 23.8 (48.2%) | 22.1 (30.8%) | 33.6% |
| kokiri_day | 21.7 | 19.8 (23.5%) | 20.6 (21.2%) | 35.1% |
| zoo_static (zoo_regions) | 7.8 | 6.8 | 6.8 | |

The dekutree row is after the hole fix. Its "all" is unchanged at 19.1: the curtain area was mostly masked before.

**hyrulefield_child loads.** `Palette::load_world_param` now falls back to `Pack/Bootup.Nin_Ounce_NVN2.pack.zs`
when a WorldParam is not loose. HyruleField_Child's `$parent` MainField is only there. The sun's travel matches the
capture (3.3e-6), and so does EV 14.

**Actor Presence (I for the flag values).** A banc actor's `Presence {FlagName, IsNegation}` now decides whether it
is placed (`scene.cpp`).
- The flags come from the description's new `flags = [...]` list, and `Sequence_IsChildhood` from a `_Child` map
  name. All others are unset: a new save's (GUESS).
- Without this, HyruleField's raised drawbridge (Land_HrlField_DrawBridge_A_02, IsHyruleFieldBridgeClose) was drawn
  over the lowered one, and walled off the view.
- Actors left out: dekutree 6, kokiri_day 26, hyrulefield_child 13. dekutree's and kokiri_day's frames are
  unchanged.

hyrulefield_child: all 40.8, masked 39.3 (mask 5.1%), within 8: 12.4%. Before the drawbridge fix: 111.5.
- The top third is off by 60-80: no clouds, and the sky is darker and bluer (zoo 80/133/164 vs game 164/220/235 at the
  top centre).
- Bright green blobs sit at the moat's edges, left and right of the bridge (probably the water planes; not looked at).
- Coverage is 73.3%.
- Images: `work/zoo/out/slice24_hyrulefield_child_vs_game.png`, `_diff_masked.png`.

Goldens (the old set is in work/zoo/goldens_slice23):
- scene_dekutree was re-recorded as b8bf39e25bc55edf: no curtains.
- kokiri_day (af5a53fb7a25cde6), zoo_static (fe1a348da5ef7ca5) and the items are unchanged.
- hyrulefield_child has no golden.

Image: `work/zoo/out/slice24_dekutree_holes.png` (before | after | game).

`--scene-only` now also filters the terrain scenes by name (`main.cpp`).

Left:
- The terrain material block c5 and the bake fade constants are still stopgaps from captures (not looked at in this
  slice).
- The LOD-0 colour depth func.
- hyrulefield_child's sky, clouds and green moat blobs.

## Slice 25: foliage (Moss)

**Moss is drawn by the game's programs on the game's file** ([foliage.md](foliage.md) 4, 5). `zoo/render/foliage.{h,cpp}`,
`renderer.cpp` (`foliage_compute`, `draw_foliage`), `--no-foliage` to leave it out.
- Load: `<banc>.<scene>.Moss.flnt.zs` uploaded as is (64 KB granules, mapped in the window table); its 64-byte header
  and the UboBindless table hold its guest address. The carrier `Model/Foliage.FoliageMoss.bfres.zs` gives the
  programs (index = gsys_assign_type: 0 material, 2 prepass), samplers and the material block. The model sweep skips
  `Foliage.Foliage*` (material carriers, a dummy cube).
- Per frame, after the static pass: the heads reset (`{0, 1, 1, 0}` records, task headers, pool words), then
  `foliage_draw_list_unified` variation 0 (VFC_TYPE 0, no occlusion), 4 subgroups a workgroup over cSubgroupsPerType
  (UboCtx +0x660). Then per kind the back end's task step: `task_prep.comp` (a copy of the renderer's) reads the
  draw's record, the Moss list head at list +0x00, `{cells, 1, 1, cells}`, takes the map and payloads from the
  kind's pool, and the task stage runs as a compute dispatch indirect on header +40. The draws are
  `vkCmdDrawMeshTasksIndirectEXT` on the task header.
- Draws: the depth prepass draws program 2; the colour pass draws program 2 then program 0 (EQUAL, no write) in its
  own rendering before the pipeline-statistics query (mesh draws may not run inside it). Volume fog applies as to
  every opaque draw. Moss has no program 1: no cascade draws.
- The back end needed nothing new; the zoo ports the renderer's path. Device: `VK_EXT_mesh_shader` (task off),
  the null MESH stage bound for vertex draws, `bind_stages` for any stage list (task c0 ssbo table 0x670, mesh 0x770).

**Transparency.** The moss's cutout is the zprepass program's alpha test: it compares the albedo texel's alpha with
`gsys_material` +0x1b0, `gsys_alpha_test_ref_value`. The zoo left it at the block default 0, so every texel passed
and the moss drew as solid triangles. `model.cpp` now writes render info `gsys_alpha_test_value` (moss 0.5) there,
for the foliage carriers only. OPEN: no model gets it filled today (`material_block` fills shader params, and this is
a render info); the game presumably fills it for every alpha-tested material (I). Doing that for all models changes
their goldens, so it is left for a slice of its own.

**The bug that hid it.** The task header's words 13 (payload stride) and 14 (threads), which the renderer's CPU
writes, were zero after the per-frame reset: every mesh workgroup read task 0's payload, and only one cell's moss
showed. `task_prep.comp` now writes them.

**STOPGAP blocks** (captured, by address, `zoo/captured.cpp load_captured_foliage`, a note per block): UboCtx
(0x700; the zoo writes view_proj, the eye and the subgroups over it), draw list u2 (ShootLeaf, 0x4880), u3
(UboShootBranchParam, 0x1800), the moss params (gsys_user2, 0x4800). Zeros: gsys_user3 (stats the mesh adds to) and
gsys_user5 (a pointer table). Without a capture: UboCtx from the camera (planes, cell 4 m), the rest zeros.

**Counts** (zoo readback, last frame; Moss only):

| Sample | list cells | tasks with meshlets | mesh workgroups | instances kept |
|---|---|---|---|---|
| kokiri_day | 215 | 129 | 824 | 12221 |
| dekutree | 337 | 194 | 1444 | 21707 |
| hyrulefield_child | 124 | 41 | 95 | 1198 |

**Against the game** (`sample_vs_game.py`; before = `--no-foliage`, equal to the slice 24 goldens):

| Sample | all before / after | masked before / after | within 8 before / after |
|---|---|---|---|
| kokiri_day | 21.7 / 21.8 | 20.6 / 20.9 | 35.1% / 34.0% |
| dekutree | 19.1 / 20.3 | 22.1 / 23.1 | 33.6% / 31.3% |
| hyrulefield_child | 40.8 / 40.8 | 39.3 / 39.3 | 12.4% / 12.4% |

A little worse: the moss is lit wrong. In the sun it is yellow-green and bright; in shade it is near black (dekutree's
floor patches, Kokiri's rock at the bottom left), where the game's is dark green and lit. Not looked into; the user
notes dekutree's lighting is wrong apart from foliage too. One lead (I): the
moss fragment samples `gsys_cube_map` (slot 19, explicit LOD), which the zoo binds Black. In hyrulefield_child the moss
draws (`--scene-only`) but nothing of it shows in the full frame: under the terrain's depth (not checked why).
Images: `work/zoo/out/foliage_<sample>.png` (zoo before | zoo after | game).

**Goldens** (the old set is in work/zoo/goldens_slice24): scene_kokiri_day re-recorded (f165888ce46e388c) and
scene_dekutree (126530444ba3f240; other runs give other hashes, see below), for the moss. zoo_static and the items are unchanged.
With foliage drawn the frames may differ in a few pixels run to run (dekutree: 1-2 pixels by 1-2 levels). The draw
lists and the mesh workgroups are ordered by atomics, and the EQUAL colour test lets the last of two equal-depth
triangles show. `main.cpp` counts up to 64 pixels off by up to 4 levels as equal, and only when foliage drew. (Replaced
in slice 46 by the foliage tie mark.)

Debugging aids: `ZOO_FOLIAGE_DUMP=<file>` writes the fixed buffer (lists, heads, task headers, pools) after the
frame. `ZOO_DUMP_STAGES=<dir>` now also writes task and mesh stages (for meshtool).

Left:
- Moss lighting (above).
- Turf (needs the scene height map, an R16 array named after the map, and the turf mesh compute chain),
  Undergrowth4 and flowers, Stone: not started.
- LowTree / Ornament: the banc units (`gUnitBancPlacements`) are CPU-built from placed actors (layout not read), and the
  ShootLeaf / ShootBranch blocks are captured only. Both are needed before those kinds can be drawn.
- The STOPGAP blocks above, derived from files.
- The colour pass draws the prepass again (its depth is re-cleared); the depth pass's moss depth is used for the
  shadow mask and fog only.

## Slice 26: lighting near the camera and in shade, the alpha-test reference

C = confirmed, I = inferred, G = guess.

**The question.** The user's report: Kokiri's front (the shaded tunnel the camera stands in) is wrong for every surface,
and the Deku Tree has no lit areas. The causes were ranked by A/B runs. Each run swaps one input for the capture's or
a neutral one. Two tools made the swaps:
- `--captured-systex` with a one-line systex.tsv, for the game's shadow mask img3666;
- the `ZOO_PATCH` hook, for byte ranges of c3 / c6 / c7.

**The Model FS's direct light (C: the IR of a83142e5912ee3ab, the zoo's program for the tunnel; the game's task+mesh
FS 96f6b8e9adb4ffe1 decompiles to the same IR line for line).** See shadows.md "Open questions" (the Kokiri tunnel). In short:
- the mask's R (SSAO) caps the sun term: `lit = min(1 - occ, mask.R)`;
- mask A only scales the indirect terms;
- the cloud and leaf projections multiply the sun term;
- c7 +0x8 is added to it, and c7 +0x4 scales it.

**Ranking (kokiri_day bottom third and the frame; all / masked / within 8):**

| Swap | all | masked | within 8 | bottom-left zoo (game 7/9/3) |
|---|---|---|---|---|
| none (slice 25) | 21.8 | 20.9 | 34.0% | 66/57/15 |
| captured c6 entire (0-0x4240) | 21.4 | 20.4 | | 65/57/15 |
| captured c3 entire (0-0x3500) | 22.1 | 21.4 | | 65/57/15 |
| captured c7 (0-0xf0) | 21.8 | 20.9 | 34.0% | 66/58/15 |
| the game's mask (img3666) | 17.5 | 16.1 | 36.9% | 38/33/7 |
| the game's mask, R white | 20.9 | 20.3 | 35.4% | 66/58/15 |
| the game's mask, A white | 18.0 | 16.5 | 39.5% | 42/37/9 |
| `--bakeable-cascades` | 14.1 | 11.3 | 51.8% | 1/1/0 |
| **`--no-static-shadow`** | **12.7** | **9.5** | **64.9%** | 5/5/1 |
| c7 +0x4 = 0 (no sun), game mask | 15.3 | 12.7 | 52.6% | 1/1/0 |

Findings:
1. **The tunnel's walls take the full sun in the zoo (C).** With c7 +0x4 = 0 they go to 0-1 (the game's are 5-9). The
   walls are Bakeable, so slice 23's rule keeps them out of the cascades. The game's mask agrees: G 255, A 0 on the
   walls, 2.5-4 m from the camera. Yet the game's colour there is ~6. The FS's sun term at d < 10 m depends only on
   G, R and the two projections. The game's R (0.47-0.77) explains part of the gap; nothing decoded explains the rest.
   The game must darken the direct light by a term the zoo does not have (open, shadows.md "Open questions" (the Kokiri tunnel)).
   Slice 26 made the static depth shadow off by default as a workaround (every caster back in the cascades). That
   was reverted: the zoo follows the game's code, and the tunnel's missing term and the cascade caster selection are
   to be traced in the game's code (`zoo/render/model.cpp` (the caster flags)/6d), not worked around. `--no-static-shadow` is a debug switch.
2. **SSAO (mask R) is the second term (C for the term, I for the size):** with the game's R the frame goes 21.8 -> 17.5
   (static shadow on). The zoo's R is 255; the game's is 133-198 per third.
3. **Ambient in shade is missing (I).** With the sun off, the tunnel walls are 0-1 in the zoo and 5-9 in the game. The
   Model FS evaluates the sky SH (0.162868 / 0.2820948, as the moss mesh does) from `gsys_user1`. Both the zoo's
   and the game's user1 sky SH are zero in the Deku Tree (C: sample_dekutree blockdump, user1 +0x30..+0x7f = 0;
   +0x10..+0x2f = 0.1358, +0x80 = (0.0171, 0.0129, 0.0027, 0.0130)). So the Deku Tree's ambient and lit areas come
   from what the zoo binds as zeros:
   - the probe SH behind `gsys_user5` (moss mesh) and `ProbeReference` (bkprb / bkprcb, not in the blockdump);
   - the local lights (vpd / env_obj_data loop).
4. c3, c6 and c7 are not the cause: swapping in the captured blocks changes nothing.
5. The moss in shade (slice 25's question): its diffuse ambient is the mesh stage's Generic9. That is a probe SH read
   through `gsys_user5` (61 LoadGlobal128 from the ProbeReference table), bound as zeros. The env cube is
   specular only (env 0x440 = 1) (I, strong; foliage.md 10).

**Alpha-test reference (C).** `gsys_alpha_test_ref_value` is gsys_material +0x1b0 (Model reflection, 16 bytes). In
Kokiri's blockdump all 162 distinct game material blocks hold 0.5 there. The 813 zoo draws matched to a game block (at
most 4 other words differing) agree. The render info `gsys_alpha_test_value` is 0.5 in every material read. Most zoo
materials already had 0.5 from their shader params. Only the Kokiri NPCs' `Mt_EyeShadow` (mask) and `Mt_Eye_Outer`
(translucent) had 0. model.cpp now writes the render info for every material, not just the foliage carriers. The
cutouts the task named (Kokiri spruce, Talon / Darunia hair, Navi wings, Land_LonLon_FieldProp) already had 0.5. Their
images do not change: all 11 item goldens pass unchanged. Their differences from the game lie elsewhere.

**Numbers (before -> after; all / masked / within 8):**

| Scene | Before | After |
|---|---|---|
| dekutree | 20.3 / 23.1 / 31.3% | 20.3 / 23.1 / 31.3% |
| kokiri_day | 21.8 / 20.9 / 34.0% | 12.7 / 9.5 / 64.9% |
| zoo_static | 7.8 / 6.8 / 57.2% | 7.8 / 6.8 / 57.2% |
| hyrulefield_child | 40.8 / 39.3 / 12.4% | 40.8 / 39.3 / 12.4% |

Images: `work/zoo/out/slice26_<scene>.png` (zoo before | zoo after | game).

**Goldens** (old set: work/zoo/goldens_slice25): scene_kokiri_day re-recorded (df5660810a20b595), for the static
shadow default. Nothing else changed: the scenes and the 11 items match their goldens.

**Debugging aid kept:** `ZOO_PATCH="<block>:<lo>-<hi>,..."` copies byte ranges of the `--captured-storage` entry
`cap_<block>` over the zoo's gsys_context, gsys_environment or gsys_scene_material (scene_inputs.cpp).

**Next slices (plans):**
- *The tunnel's direct light (needs reading, no capture).* Trace the FS's light loop:
  - the `v1563` branch: it runs whenever min(count, env 0x710) + 1 > 0;
  - the storage loads LoadStorage32(0) from vpd at c0+0x510;
  - S = lerp(mask.A, 1, fade) feeds the loop's accumulators v1593 / v1595.
  If the sun's diffuse is one of those accumulators, A scales the sun too. That would mean the static shadow is
  right, and the zoo is missing the path that applies it. Check by writing the FS's outputs for one tunnel pixel with
  the game mask (a single-pixel debug of the translated SPIR-V).
- *SSAO (from files).* Port the three-pass SSAO of `zoo/render/renderer.cpp` (SSAO) (960x540 R8, the game's programs) into the mask's
  c2+0x38. Expected: kokiri -3 to -4 all (the R-swap A/B).
- *Probe SH (data decode).*
  - Decode probe_bake_load's bkprb / bkprcb (~150 MB) into the ProbeReference table that gsys_user5 points to
    (the 5 pointers: 0x16ccb0000, +0x40, +0x140, +0x200, 0x16d61e200).
  - Then bind it to the moss mesh's user5 and find the Model programs' equivalent (s1.3 / the bake records).
  - Needed for Deku's lit areas and the moss in shade. A capture that dumps those five buffers at present 1500 would
    let the decoder be checked byte for byte.
- *Local lights.*
  - Fill gsys_view_proj_data's light list and gsys_env_obj_data's 96-byte records (type at +16) from the
    bake_light_resource list. Substituting the captured vpd + eod gave a black frame, because the capture's indices
    (765...) point into a list the zoo does not have.
  - The record layout must be decoded from the writer first (ambient-probe.md Open).

## Slice 27: the baked light probes (gsys_user5, ProbeReference)

The format, the game's streaming rule and the GPU layout are in light-probes.md. All three are confirmed by code
reading and byte for byte against the capture `probe_dekutree`: one headless run, with `debug.blockdump` dumping the
buffers the pointer table points at (renderer/vk_draw.cpp `blockdump_write`, 'P' records).

**What the zoo does (`zoo/render/probes.{h,cpp}`, `--no-probes` turns it off).**
- It reads meta.bkprmb and resident.bkprcb from `Bake/Probe/Scene/<base>/`. The folder name is the map name (I, untraced).
- Per cell, the level is max(wanted, finest):
  - the wanted level comes from `probe_stream_wanted_levels` for the scene's eye (Chebyshev distance d: d ≤ 1 → LOD 0, 2 → 1, 3 → 2, else resident);
  - the finest level comes from the meta's per-cell records.
  - The streaming branch for object +0x39 is untraced and not implemented.
- It builds A, B and C, then D and E, in one host-visible buffer mapped with `pool.map_storage`. Each part starts at a granule boundary, and the zeros after each part read as zeros.
- Every corner index is checked against its cell's probe count (clamped, and counted in the notes; none are clamped in the four scenes).
  - n ≤ 32;
  - counts ≤ 65536 (u16);
  - every block is bounded by its file.
- The 0x40-byte table (five guest addresses) is bound in three places:
  - as scene storage `gsys_user5` for every model / terrain draw that declares it;
  - in the foliage fixed buffer's user5 (vkCmdUpdateBuffer each frame);
  - as 879's s1 ProbeReference.

  Only the table is copied: the programs follow its pointers with global loads.
- The resident block of every cell stays loaded, as in the game. A cell at a finer level uses only its finer block, as C in the capture does.

| Scene | LOD 0 | LOD 1 | LOD 2 | Resident | Eye cell | Probes | Size |
|---|---|---|---|---|---|---|---|
| dekutree | 8 | 2 | 0 | 2 | (1, 0, 0) | 52351 | 15 MB |
| kokiri_day | 12 | 18 | 16 | 2 | — | 200316 | 40 MB |
| hyrulefield_child | 11 | 19 | 25 | 269 | — | 112394 | 29 MB |
| zoo_static (SageRoom) | 18 | 7 | 2 | 85 | — | 81848 | 30 MB |

The dekutree split is exactly the capture's (cells 2 and 11 at LOD 1, 5 and 9 resident).

**Not done.**
- `light_probe_interpolator` is not run. Its points are written by the CPU per actor, and the index each draw reads is untraced (light-probes.md 4).
- The actor models that read its result through FS `gsys_user6` (grass, Deku room props, candles, enemies, chests, switches) still read zeros.

**Numbers (zoo before → after vs the game; all / masked / within 8; the before run uses `--no-probes` on the same build, static shadow on):**

| Scene | Before | After |
|---|---|---|
| dekutree | 20.3 / 23.1 / 31.3% | 9.0 / 8.4 / 49.3% |
| kokiri_day | 21.8 / 20.9 / 34.0% | 21.7 / 20.7 / 31.0% |
| hyrulefield_child | 40.8 / 39.3 / 12.4% | 36.1 / 34.4 / 11.2% |
| zoo_static | 7.8 / 6.8 / 57.2% | 6.6 / 5.5 / 72.4% |

- dekutree: the ivy curtain, the webs and the room are lit, the moss in shade is green, and the volume fog's shaft shows.
- kokiri_day: the far fog is brighter.
- zoo_static: the top band's mean |diff| goes from 8.9 to 2.4.

Images: `work/zoo/out/probes_<scene>.png` (zoo before | zoo after | game).

**Goldens** (old set: work/zoo/goldens_slice26). Re-recorded, because the probes light them:
- scene_dekutree 6b2c21bd54d5c12b;
- scene_kokiri_day 660132e109b5daec;
- scene_zoo_static b8bcc00fb1158289.

Nothing else changed.

**Known flake.** dekutree fails the two-frame check in about 1 run in 3. The same pixel (391, 1529) differs by 9 levels, and sometimes a second pixel by 18. It is the foliage tie (stable with `--no-foliage`, 3 of 3 runs). Now that the moss is lit, two tied moss triangles differ by more than the 4-level tolerance. The check was left as is.

## Slice 28: depth state per pass from the game's code, terrain's prepass, foliage order

**What the game's code says** (C: the listings; verified by one capture, `work/oot/runs/s28_dekutree`, the
sample_dekutree overlay with `debug.drawlog=1500`; the drawlog line now also prints `dop`, the Vulkan compare op, in
`renderer/vk_draw.cpp`, only under `debug.drawlog`):
- **render_job_record** (`0x80084de0`) builds a draw context per pass job. It starts with test 1, write 1, LEQUAL
  (GEQUAL with reverse Z, view `+0x46a` bit 2) at `0x8008575c`. Per drawable (its flags word `+0xe`, low 4 bits in w20):
  - if the drawable's pass mask (`+8`) meets the context's equal mask (`ctx +0x68` = pass key `+0x4c`, stored at
    `0x80085b84` unless key flags bit 1) and `+0xe` bit 10 is clear, w20 |= `0xffffff80` (`0x8008703c`);
  - the depth block `0x80086054`-`0x800860f8`: test = !(flags & 0x20); func LEQUAL, or **EQUAL when w20 < 0**
    (`0x800860a0` → `0x80087168`); write = (w20 & `0xffffff86`) == 0 or flags bit 2, never with flags bit 3; pass 4
    gives NOTEQUAL without write; pass 5 gives LESS or LEQUAL with write; **a job with no colour (ctx `+0x70` word 0)
    gives LESS** (`0x800860c8` → `0x800871a4`; GREATER reversed); flags bit 5 gives ALWAYS.
- **draw_occlusion_gated** (`0x8008d640`, the "drawn gated" colour draws): the same rule at `0x8008d6f8`-`0x8008d70c`
  (equal mask, bit 10) and `0x8008ea28`-`0x8008eaf0` (test, write, func).
- **draw_material_bind** (`0x8008fc00`) changes the depth state only when the drawable is a translucent kind (ctx
  `+0x5c` bits 0 and 1): mode translucent sets test 1, write 0, LEQUAL (GEQUAL reversed); mode custom takes the
  material's test, write and func (remapped when reversed). **Modes opaque and mask keep the job's state.**
- Capture `s28_dekutree` (1920x1080 targets): prepass 241 draws LESS dw 1; colour pass 220 draws EQUAL dw 0 (every
  gated draw, terrain 48, the moss task+mesh draws), 15 LEQUAL dw 0, 7 LEQUAL dw 1, a few with the test off.

**Changes** (each line cites the code above):
- `renderer.cpp`: the main view's prepass runs in every frame (not only with the sun's shadow) and draws every opaque
  draw that has a prepass draw. The cascades' caster filters now apply to the shadow passes only: before, a
  non-caster (e.g. the Sage room's symbols, `gsys_dynamic_depth_shadow 0`) was missing from the prepass, though the
  game's prepass draws it (texdump2_sage: 4 draws of its zprepass program `a55366679ae84391`). **The colour pass keeps
  the prepass's depth** (load, no clear). The per-draw mask redraw (`Draw::mask_depth`) and the foliage's prepass
  redraw in the colour pass are gone.
- `model.cpp`: an opaque or mask colour draw (not custom) with a prepass draw tests **EQUAL, no write**; one without
  tests LEQUAL and writes. The prepass draws use **LESS**. This replaces slice 19's inferred EQUAL for alpha-tested
  materials and slice 25's for the moss (whose bfres says lequal / write true).
- `main.cpp`: every model gets the zprepass and depthshadow draws (`depth_slots`), and the terrain its prepass draws,
  with or without the sun's shadow.
- `terrain.cpp`: the LOD-0 tile's prepass draws terrain_zonly 2 **and** program 54, as the game's (capture: 17 + 17,
  LESS, dw 1); its colour draw 48 tests EQUAL without writing (capture: 17, EQUAL, dw 0). The slice-24 STOPGAP (54 as
  a colour-pass mask draw) is gone. `Draw::prepass2` holds the second prepass draw.
- `Draw::mask_depth` is removed.

**Foliage order (C, the IR).** The game's draw list stage (`383a566958350efe`, VFC; the zoo's variant 0
`53caac5f38279735` the same) reserves list slots per subgroup with `GlobalAtomicIAdd32` of a ballot's bit count,
clamped to 4096. The task stage only ballots; the mesh stage's atomics are statistics. So the moss's primitive
order is the order subgroups reach that atomic, on the game's GPU too. Two moss triangles from different cells at the
same depth both pass EQUAL, and the last drawn shows. **The game's own frame is not deterministic at those pixels.**
The zoo now does exactly what the game does. Pixel evidence from the game is not possible with the captures we have:
consecutive game shots differ over the whole frame (animation, effects), so a moss tie cannot be isolated.

**Numbers** (zoo before → after vs the game; all / masked / within 8):

| Scene | Before | After |
|---|---|---|
| dekutree | 9.0 / 8.4 / 49.3% | 9.0 / 8.4 / 49.3% (identical image) |
| kokiri_day | 21.7 / 20.7 / 31.0% | 21.7 / 20.7 / 31.0% |
| hyrulefield_child | 36.1 / 34.4 / 11.2% | 35.6 / 33.8 / 12.3% |
| zoo_static | 6.6 / 5.5 (zoo_regions) | 6.6 / 5.5 (identical image) |

- kokiri_day: 139k pixels change by up to 118 levels around the pine tree, the bushes and the near ground (7992 by
  more than 8). Those non-casters are now in the prepass, so the shadow mask and the linear depth see them.
- hyrulefield_child: the green blob at the right of the moat shrinks.

**Stability** (3 runs each, `--validate`, 0 validation errors, page faults 16 before and after every run):
- zoo_static, kokiri_day and hyrulefield_child: the same hash 3 of 3.
- dekutree: the two-frame check fails 3 of 3 here (it failed about 1 in 3 before; the rate is chance). Pixels
  (1529, 391) and (1339, 754) differ by 9 and 18 levels. With `--no-foliage` the hash is the same 3 of 3. Run 1's final
  frame equals the golden exactly.

**Goldens** (old set: work/zoo/goldens_slice27): scene_kokiri_day re-recorded, 768b1c11745cbd29 (the non-casters in
the prepass). dekutree and zoo_static are unchanged. hyrulefield_child has no golden.

**The two-frame check: left as is.** The slice-25 tolerance (64 pixels, 4 levels) does not cover the tie (9-18
levels), and the game itself is not deterministic there. Proposal (not done): instead of a tolerance, mark the tie
pixels exactly. In the colour pass, give the moss draws a stencil INCR on depth pass (EQUAL). A pixel with a count of
2 or more is where tied moss fragments met. Read the stencil back, and leave those pixels (and only those) out of the
two-frame and golden comparisons. Then drop the tolerance.

**Not traced.**
- Which pass bits the colour key's equal mask (`+0x4c`) holds, and which drawables set `+0xe` bit 10 (the capture's
  seven LEQUAL dw 1 colour draws, e.g. `f49298a060817dcc` ×3, `e0b30c32c424bec8`). The zoo's "has a prepass draw"
  stands for "flagged by the equal mask"; the capture agrees for every colour draw the zoo also draws.
- The translucent draws keep the render infos' depth state (draw_material_bind's translucent rule depends on ctx
  `+0x5c`, whose drawable bits are not traced). The custom-mode materials keep theirs too.
- The cascades' depth func (no cascades in the dekutree capture); their draws keep the render infos'.
- The CPU code that records the terrain LOD-0 tile's two prepass draws.
- The zoo draws LOD-1 terrain tiles (program 24) in dekutree that the game does not (it draws 18 LOD-0 tiles only).

## Slice 29: the cascade casters from the game's code

C = confirmed, I = inferred, G = guess.

**What the game's code says** (C: the listings). The whole chain is in `zoo/render/model.cpp` (the caster flags), "The cascade lists in the game's
code". In short:
- **Material.** A material casts into the sun's cascades only when its render info `gsys_dynamic_depth_shadow` or
  `gsys_dynamic_depth_shadow_only` starts with `'1'`. With no render info it does not cast:
  model_render_state_from_render_info 0x80451d60 → f_80518380 / f_80518e00 → f_8051f560 byte +5 bit 0x20 → cull
  0x800a0460.
- **Actor.** f_805134c0 at 0x80514944-0x80514b04 clears the dynamic bits of these, when the static depth shadow's
  settings bits (+0xe30) are set:
  - the static_only materials;
  - every material of an actor whose RSDB ActorInfo row has IsFarActor or IsForceEnableStaticDepthShadow (f_805ca930,
    f_80511b90).
- **Instance.** f_805100d0 builds a per-cascade mask from the instance's AABB extent against four thresholds in the
  cascade settings. A material's flags can refine it (all, last only, not last). An IsFarActor instance casts nothing
  while settings byte +0x8a bit 0 is clear.
- **Cull and draw.** Per shape, cull_cpu_shapes needs byte +5 bit 0x20 and then a hit in the cascade's planes. The
  drawable's pass mask is the cascades hit. The cascade job (key `1 << i`) draws them in list order through
  render_job_record.
- The `X+0x24` bit-5 path at 0x8009fa08, which slice 28's notes took for the cascades, builds the **cube-map** lists:
  entry bits 2|3 are gsys_cube_map / _only.
- **Bakeable: not traced.** Its two parsers write a placement flag (f_83b12ea0: +0x70 bit 0, on presence alone) and a
  local that nothing reads (f_805d7660). No reader was found on the path above. Slice 23's rule (Bakeable actors and
  the terrain out of the cascades with the static shadow) stays as **I**, matched by the Kokiri capture.

**Changes.**
- `model.cpp`: `Draw::cascade_caster` follows the code: the value must start with `'1'`, either render info counts,
  and an absent info does not cast. Before, anything other than `"0"` cast.
- `scene.{h,cpp}`: `Placed::static_shadow_actor`, read from RSDB `ActorInfo.Product.*.rstbl.byml.zs`. `main.cpp` puts
  such instances in `static_cascade_skip`, which the depth pass applies only with the static shadow on. It also prints
  their count: Kokiri 93 (65 OuterTree, which are also Bakeable, and 28 FarView with `gsys_dynamic_depth_shadow` 0);
  hyrulefield_child 376.
- The Bakeable rule and `--bakeable-cascades` are unchanged, relabelled I in main.cpp.

**Numbers** (all / masked / within 8): every sample's image is the same as slice 28's. On these samples the traced
rules select the same casters as before.

| Scene | Slice 28 | Slice 29 |
|---|---|---|
| dekutree | 9.0 / 8.4 / 49.3% | 9.0 / 8.4 / 49.3% |
| kokiri_day | 21.7 / 20.7 / 31.0% | 21.7 / 20.7 / 31.0% |
| hyrulefield_child | 35.6 / 33.8 / 12.3% | 35.6 / 33.8 / 12.3% |
| zoo_static | golden b8bcc00fb1158289 | the same |

`work/zoo/out/casters_kokiri_day.png` shows the zoo before | after | the game; before and after are equal.

**Stability** (3 runs each, `--validate`, 0 validation errors, page faults 16 before and after every run):
- zoo_static, kokiri_day and hyrulefield_child: the same hash 3 of 3 (7eb85c8ee54dacc9 for hyrulefield_child).
- dekutree: 2 of 3 match the golden; run 3 fails the two-frame check (the known moss tie).

No golden changed. The copy is in work/zoo/goldens_slice28.

**The Kokiri tunnel (task 2, open).** The tunnel's walls are Bakeable, so they stay out of the cascades, as the
game's cascades show (C, img3599). In the game's mask they read G 255 and A 0 (in the static map's shadow). With the
sun off the zoo's walls are 0-1 and the game's 5-9, so in the game the walls take almost no sun.

A reading of the game's design (I): Bakeable actors get their near shadow from the static map, so the sun term
should see mask A. Slice 26 read the Model FS IR and found A only in the indirect factor S. The next step is to read
the FS (`work/shadercensus/m0/spv_oot/a83142e5912ee3ab.spv`, 9038 lines of SPIR-V) from the mask sample's `.w` to
`frag_color0`. Not done in this slice.

**Not traced.**
- Bakeable's reader.
- Which state sets the settings word +0xe30 (bits 0/1) and +0xe20 bit 1.
- The cascade settings' four size thresholds (+0x28 / +0x3c / +0x50 / +0x64) and byte +0x8a.
- The per-material params at `[unit+0x18]`.
- The name match at f_805134c0 B272-B290 (IsBakeCaster).
- f_8051f560's extra conditions for material kinds 2-4.
- The terrain's cascade casting (another system).
- Whether the static map also draws the 0x20 (dynamic) drawables: its key is 0x10, and the static depth shadow's measured caster rule (`zoo/scene.cpp`)
  says it holds them.

## Slice 30: the linear depth chain and SSAO from the game's programs

C = confirmed, I = inferred, U = untraced. The frame order and the capture that settles it: frame-passes.md 2.1.

**Capture** (`work/oot/runs/s30_kokiri_keys`, `s30_dekutree_keys`; the drawlog now logs the pass key and the guest call
chain per draw, docs/direct/shader-contract.md). It names the recorders of M3, M7b, M7d, M7e, M14, M19-M21, M27g, M30,
M34, L2, L5, P4, P5 (C) and corrects M6, M7b and M7e's earlier matches and the dekutree cube (it runs).

**Changes.**
- `renderer.cpp`: the stand-in `shaders/nld.comp` is gone. After the prepass (whatever the shadow), the game's M19
  chain (`pass_linear_depth_grid` → `f_8067c9a0` → `pass_nld_levels` 0x8067a5f0): agl_common
  `depth_buffer_ex_to_linear_full` (16) into a 1920 R32F, `_half_quat` 209 into 960 R32F + D32F, 216 into 480 R32F +
  D32F from the half depth; compare ALWAYS with depth write (s30 dop 7). FS c3 is the `AglDepthBufferExView` block
  (m22, view, projection, level sizes, +0x300 mOcclusionDivideNum (32, 18), captured, writer U). The quarter's
  storage is a zeroed, bounded 0x5b40-byte buffer each frame. The grid gather (`pass_occlusion_grid_gather`, when
  `[[x0+8]+0x10e8] == 1`) feeds only the CPU occlusion cull (`f_80365f00`), so it is not run.
- `renderer.cpp`: SSAO (M20) as `pass_ssao_chain` 0x802a0590 records it: `ssao_compute_detect` 1, then
  `ssao_compute_gaussian` V, H, V, H over three 960x540 R8 images. The mask binds the result at c2+0x38 (variation 48)
  or c2+0x48 (51), and the half NLD at c2+0x28. The fog composite takes cHalfNLD (slot 7) and reads the prepass's NLD,
  not one remade from the final depth (s30: #3672 / #3578, both made in M19).
- `scene.cpp` / `scene_inputs.h`: the SSAO parameters come from `gsys/ModelSceneShadowParam` `SSAO` (the EnvSetParam's
  Shadow; the struct's `$parent` "file?SSAO" chain field by field, and the file's `$parent` where the struct is null).
  The Detect block's words take these fields by name. The match of names to values is I. The packing function is U, and
  so is cSpiralTurns 9·2π. ScalablePowerExponent defaults to 1 (I).
- `scene_inputs.cpp`: m22 +0x1c / +0x28 now hold n/(f-n) and 1/(f-n) (blocks-camera.md, C), and +0x1e0..+0x1fc are
  filled (mRawDepthDirection 1; +0x1f0 = 1/a, I).

**Numbers** (all / masked / within 8):

| Scene | Slice 29 | Slice 30 |
|---|---|---|
| dekutree | 9.0 / 8.4 / 49.3% | 9.0 / 8.4 / 49.3% (no sun mask; 49 px vs the old golden, max 9) |
| kokiri_day | 21.7 / 20.7 / 31.0% | 19.4 / 17.9 / 32.7% |
| hyrulefield_child | 35.6 / 33.8 / 12.3% | 35.1 / 33.3 / 14.3% |
| zoo_static | golden | SSAO in the rock crevices (golden re-recorded) |

Images: `work/zoo/out/ssao_<scene>.png` (before | after | game; zoo_static before | after; hyrulefield has no
before frame).

**Stability** (`--validate`, 0 errors, page faults 16 throughout):
- zoo_static `f88e0d7065eed737`, kokiri_day `e42c1e8fb89e7f8f` and hyrulefield_child `d74dedbd483df1e5` gave the same
  hash in 3 of 3 runs.
- dekutree: 5 of 6 runs fail the two-frame check on the one moss pixel (1339, 754; max 18). This is the known tie, but
  it now happens in most runs, not 1 in 3.

Goldens re-recorded: zoo_static and kokiri_day (SSAO), dekutree (the fog's NLD from the prepass, m22 words). The copy
is in work/zoo/goldens_slice30.

**Untraced:** the Detect block's packing function and cSpiralTurns; the writer of the view block's +0x300; the
closest-surface pass (M21, kokiri only: cube draws from a CPU-built storage buffer, not implemented); the volume mask
and AO bilateral (M23, M25), which are off in both captures.

## Slice 31: exposure, sun occlusion, stars and fog TYPE 3 traced (no zoo change)

C = confirmed, I = inferred, U = untraced. The plan was to run exposure (M18, M27b), stars (M37b), the sun occlusion
(M37c) and fog TYPE 3 (P5) as the game records them. Tracing them showed that none can run exactly yet: each needs an
input that the zoo does not make or a value whose source is untraced. Running them with stand-ins would break the
standing rule, so the zoo is unchanged. The traces are in frame-passes.md (M10, M18, M27b, M37b, M37c, P5, 1.1, 3, 4),
palette-chain.md STOPGAP(ev-adapted), post-chain.md 10 and sky.md "Open questions".

**Corrections to the plan.**
- Stage 8 (`f_80660190`, now `pass_sun_occlusion_clear`) is not the exposure dispatch. It writes (1000, 0, 0, 0) into
  the sun occlusion object's Occlusion word (program `82a3a0b9`, IR; s30 bt `80660234`). M10's capture match of
  `82a3a0b9` was wrong.
- M37c (`pass_scene_dispatch`, same object `[scene+0xb50]`) is `effect_sun_occlusion_cs` (`600f56f6`): the minimum of
  1000 × cReducedBuffer.a over 8x8 texels at the sun's screen point. cReducedBuffer is the 960x540 RGBA16F #3615 from
  the missing M27i passes. No GPU program in the frame reads the word: it goes to the CPU (reader U).
- Exposure is measured at stage 0xc by three 16x16 sample passes. A is the sun shadow term, B the baked probe light
  (rgb and luminance), C a depth flag. The CPU (`exposure_light_readback`) keeps their moving averages, and
  `scene_env_value_adjusted` makes EV' = EV + value(1)·avgA + value(2)·avgB (+ `f_803e57d0` 0x23), under flags. The
  record's tint +0x3a8 is the palette colour 0x52 (`scene_env_wm_apply` 0x803dab48), not a capture value and not the
  averages.
- Stars record only when `[[scene+0xc38]+0x700] == 1`. They are off in both s30 captures, and all four samples are
  noon or indoor.
- Fog TYPE 3 reads the full NLD, the half NLD and the 960x540 #3612 from M27i, so it depends on M27i, not M27a.

**What blocks the exposure passes** (handover: work/handover/re-exposure.md):
- the param struct `[[exposure+0x390]+0x150]`: the sample window, the depth range and the average lengths (file and
  field names U);
- the writer of exposure +0x310;
- the palette names of colour 0x52 and of `f_803e57d0` index 0x23 (the index switch is at 0x803e2bb8, table
  `g_83f37810`);
- A's cascade inputs;
- several frames per sample (B carries env 0x388, so EV' settles over frames).

**Stand-ins kept** (unchanged from slice 30): EV' = EV; the exposure record's +0x10..+0x2c = 2^-EV (the game's
`+0x3a8 × scene+0xdb0` with +0x3a8 = 1); AglDepthBufferExView +0x300 = (32, 18) captured (writer U: not in
`pass_linear_depth_grid`, `f_8067c9a0`, `f_8067cfc0` or `f_8067a850`).

**Numbers and goldens.** No zoo code changed, so the four samples' hashes and numbers are slice 30's. No golden was
re-recorded, and no exposure_<scene>.png was written (before = after).

**Labels:** `pass_sun_occlusion_clear 80660190`, `sun_occlusion_init 80ecdd80`, `sun_occlusion_program_bindings
80b693b0`, `sun_occlusion_ctor 80ddaa40`. The notes of `pass_scene_dispatch`, `exposure_pass_sum_a/b/c` and
`scene_env_value_adjusted` are extended.

## Slice 32: the fog object's stage 0xc passes traced; their targets, clears and the sun occlusion clear

**Traced (C; the s32 capture `work/oot/runs/s32_kokiri_fog` verifies).** Stage 0xc after the deferred lighting
(`pass_scene_pipeline` 0x80662be4 on), in order: `pass_fog_prepass_depth 0x8028a7f0` (0x80662cec), `pass_skin_shading`
(0x80662d50), `pass_fog_half_depth 0x80289590` (0x80662da0), the shading-rate palette, `pass_reduce_prepass 0x8027a310`
(0x80662ec8), `pass_fog_water 0x8028b110` (0x80662ee0). The fog object `[scene+0xb80]` (`fog_object_ctor 0x80dd9800`,
`fog_object_init 0x80dd9ae0`, both from `texdata_model_procedural`, which also sets the sun occlusion object's +0x20 to
it) gates them (+0x18 == 1, +0x38 bit 0 clear: true from init on) and holds the pre-pass clear colour at +0x28,
(0, 0, 0, 1).
- The fog composite's cWaterDepth is the prepass depth pass's " Depth For FogPrePass " (1920 D32F, cleared 1.0, the
  water key draws FogPrePass::OpaWaterDepth / XluWaterDepth into it). cFogPrePass and cFogPrePassBeforeWater are
  `pass_fog_water`'s AfterWater (c1) and BeforeWater (c0), 960x540 RGBA16F, cleared (0, 0, 0, 1), then vfx, the fluid fog
  `pass_fluid_fog 0x80295650` (`128f711b`) and vfx. M37c's cReducedBuffer is BeforeWater (fog view +0x28).
- s30's #3612 (P5's input) is not M27i's: it is `pass_reduce_prepass`'s "ReducePrePass" target, which records only with
  vfx in group 0x400000 (`vfx_group_has_emitters 0x8027be40`). Fog TYPE 3 (P5) is the reduce-buffer composite and runs
  only after it. The zoo has no vfx, so neither is recorded.
- frame-passes.md M27i's old capture column (rt37 `0e5d6287`, rt39 `128f711b`) was M27j's fluid depth and fluid fog.

**Zoo.**
- In `record_fog`, after 889 and before the composite (the zoo records stage 0xc's fog work with the composite):
  - the water depth target is cleared to 1.0;
  - the BeforeWater / AfterWater pair is cleared to (0, 0, 0, 1);
  - the composite binds them at slots 3, 9 and 8 in place of the Neutral Depth1 / BlackOpaque stand-ins.
- M18 (`pass_sun_occlusion_clear`): before the linear depth chain, effect_sun_occlusion_cs TYPE 1 (`82a3a0b9`, code key
  and one storage slot checked) is dispatched 1x1x1 on a 16-byte Occlusion storage (a 256-byte arena block).
- Not made: the water key draws (the water materials' program for the FogPrePass key is untraced; the capture's is Model
  program 1541, `82d6442d`), skin shading, the half depth's draws, the fluid depth / fluid fog (no fluid object), and
  ReducePrePass / TYPE 3 (no vfx). M37c is not run: the writer of its cParameters (the item's +0x90 ubo object; s30 value
  (1.26, 2.62, 1.0, 1.0)) is untraced, and its output only reaches the CPU (reader untraced).

**Numbers** (all / masked / within 8): unchanged, as the targets hold their clears and the stand-ins held the same values.
- dekutree 9.0 / 8.4 / 49.3%
- kokiri_day 19.4 / 17.9 / 32.7%
- hyrulefield_child 35.1 / 33.3 / 14.3%

Images: `work/zoo/out/fog_<scene>.png` (before | after | game; zoo_static before | after).

**Stability** (`--validate`, 0 errors, page faults 16 throughout, 3 runs each):
- zoo_static `f88e0d7065eed737`, kokiri_day `e42c1e8fb89e7f8f` and hyrulefield_child `d74dedbd483df1e5` match their
  goldens in 3 of 3 runs.
- dekutree:
  - run 1 differs from the golden by the one moss pixel (1339, 754);
  - runs 2 and 3 fail the two-frame check on (1339, 754) and (1529, 391), max 18.
  - This is the known tie.

No golden was re-recorded. The copy is in work/zoo/goldens_slice32.

**Drawlog.** renderer/vk_draw.cpp and vk_pass.cpp now log, behind debug.drawlog only:
- each pass's attachments by image number (`tg c<i> #id`, `tg d #id`);
- its load clears;
- direct clears (`drawlog clear`), with their targets and bt.

**Labels:** `fog_object_ctor 80dd9800`, `fog_object_init 80dd9ae0`, `vfx_group_has_emitters 8027be40`,
`vfx_draw_by_method 8027bfe0`, `pass_fluid_fog 80295650`. The notes of `pass_scene_dispatch` (cParameters is the item's
+0x90 ubo object, not view +0x4958), `pass_fog_type3`, `pass_fog_water`, `pass_reduce_prepass` and
`pass_fog_prepass_depth` are extended.

**Untraced:**
- the writer of the sun occlusion item's cParameters;
- the CPU reader of the Occlusion word;
- the water materials' program for the FogPrePass keys;
- `pass_skin_shading`'s inputs;
- the exposure param object's file (task 4 of slice 32: not reached).


## Slice 33: the sky chain traced (no zoo change)

The task was to replace the captured sky LUT (`load_capture_sky_lut`, slice 20) with the game's own sky passes. The
chain is now traced end to end ([sky.md](sky.md) "The chain, traced"); two inputs of the LUT pass are not, so the zoo
is unchanged and the stopgap stays.

**Traced (C, code and the s30 / s32 call chains):**
- The sky is the agl sky object ("aglsky", `sky_lut_set_construct 80cfc060`), two of them: `[scene+0xc98]` for the
  main view, `[scene+0xca0]` for the cube capture. Each has per-view sets (`+0x528`, stride 0xb78).
- **W5**, the in-scatter LUT bake: `pass_vegetation_compute` (hook +0x50) → `sky_bake_on_demand_gate 80291850` →
  `pass_sky_lut 802a1ab0` for each sky; program `sky_bake_inscatter` (`37178ba0`). Then `exposure_record_pass`
  (`sky_analyze`) in the same function. Gates and bindings in sky.md and frame-passes.md W5.
- **The atmosphere block** (set+0x480, 0xf0 bytes): `sky_atmosphere_update 80499fc0` → `sky_atmosphere_block_write
  8049a0c0`, from `scene_env_procedural_update`. Every word reproduces the Kokiri capture from the formula (eye height
  116.33, near 0.1, far 25000), including the geometry words 0x40..0x4c sky.md had as unknown. The dims block (sky+0xb18)
  is `sky_dims_block_write 808462f0`.
- **The sky draw** (`sky_postfx_sky`, `92d275bc`): `sky_draw 802a5e20` from `pass_scene_pipeline+0x25b8`, at stage
  0xc after `pass_depth_buffer`, into the HDR colour (s32 #3571, depth test and write off), under the opaque colour pass.
  This is the old unmapped "rt22" (s30 "rt27"). New row M27e2. The same function draws the sky into the cube face
  (`f_80279e10`).
- **Readers of the LUT** (s30 kokiri, image #458): `sky_analyze`, the sky draw, the Model FS job draws (slots c2+0x90 /
  +0xa8 / +0xc8 by shader), the vfx (c2+0x80, `sysbind_system`'s "SkyInscatter", set by `pass_vegetation_compute` into
  view+0xe0), the fog composite `1c3387c4` (cSkyInScatter, c2+0x48), the cube capture's `9664d94c`.
- `sky_analyze` runs on the GPU in the game (one 32x32 dispatch, atomic adds into gsys_user1). The zoo's CPU port
  (`ambient.cpp`) is the same sum (slice 20, 5e-5); it should become the dispatch once the zoo makes the LUT.

**Corrections to frame-passes.md:**
- M7e `f_802adf20` is the **fluid simulation** (`pass_fluid_sim`, was `pass_compute_seven`): its object
  `[scene+0xb68]` is the one `pass_fog_water` passes to `pass_fluid_depth`. It is not sky.
- M6 `pass_sky_a` / `pass_sky_b` contain no sky object, program or texture; their purpose is open (labels marked `?`).
- W5's recorder is traced (was U); rt22 `92d275bc` is mapped (M27e2); M27e no longer names `f_802a5e20`.

**Why the zoo is unchanged.** The LUT pass needs the whole atmosphere block. Three of its parameters,
`static_rayleigh_scattering_coeff` (0x00), `static_mie_scattering_coeff` (0x0c) and `ground_color` (0x60), come from
neither the palette nor the code: the constructor's defaults (mie 0.004, ground (0.2, 0.2, 0.2, 0)) differ from the
capture (0.0018, 0), and no per-frame store writes them. An agl parameter file sets them, and which one is not traced.
Copying the captured values would be a fitted constant. The skybin reader (a SARC member, block-linear) is also not in
the zoo yet. The sky draw additionally needs `sky_draw`'s view-block formulas, not read.

**Numbers:** none measured; no zoo code changed (slice 32's figures stand). No GPU run, no golden touched.

**Labels:** `sky_draw 802a5e20`, `sky_atmosphere_update 80499fc0`, `sky_atmosphere_block_write 8049a0c0`,
`sky_dims_block_write 808462f0`, `sky_bake_on_demand_gate 80291850`, `sky_bake_on_demand 83519420` (`?`),
`pass_fluid_sim 802adf20` (renamed); notes of `pass_sky_lut`, `pass_sky_a` / `_b` and `sky_lut_set_construct` (the
parameter list's offsets) extended.

**Untraced:**
- the parameter file of the "aglsky" list (static scattering coefficients, ground colour);
- the palette names of values 0x3b-0x3e and 0x6b-0x71 (matched by value only);
- `sky_draw`'s view block (0xec bytes) word by word;
- `pass_sky_a` / `pass_sky_b`.

## Slice 34: the sky's files read (loaders only, no image change)

- **`zoo/render/sky.{h,cpp}`** (new):
  - `load_sky_param` follows the scene's EnvSetParam `Sky` path through `$parent` and reads the agl SkyParam bgyml (all
    48 fields).
  - `load_skybin` finds the EnvSetParam `Name`'s entry in `Env/GameScene.Nin_Ounce_NVN2.genvb.zs`'s `gamescene.bgenv`
    (an AAMP genv file). It then deswizzles the named skybin's three RGBA16F parts, using the NVN automatic
    block-linear layout (2D: block height 8 GOBs; 3D: block depth 16). Sources are in `zoo/render/sky.cpp`.
- `main.cpp` loads both for a scene and prints them. For kokiri_day: MainField SkyParam (static Rayleigh (0.00411,
  0.011275, 0.028364), Mie 0.0018, ground (0.5, 0.4, 0.3, 1), radii 6360/6420), and `res/master_field.skybin`.
- The bake, the GPU `sky_analyze` and the sky draw are not in the zoo yet. `load_capture_sky_lut` and the CPU
  `sky_analyze` remain the stopgap.
- Validation: `--validate --scene kokiri_day`, 0 errors. Kernel page faults were 16 before and after. No goldens were
  re-recorded (none changed: no render path changed).

## Slice 35: the sky baked and drawn (W5, M27e2)

What the zoo now runs, in the game's order (`zoo/render/sky.cpp`; the code is zoo/render/sky.{h,cpp} and renderer.cpp):

1. **W5, the in-scatter bake** (`pass_sky_lut 0x802a1ab0`), at the frame's start, for the main sky's view set 0.
   - Program: agl_technique_pfx `sky_bake_inscatter` variation 3 (VS c3db4c36cc185af4, FS 5638f0cfa2897d74).
   - Geometry: agl's fullscreen triangle (`agl_primitive_shape_fullscreen_triangle 0x8090d600`, drawn as indices 0, 2, 1),
     attribute 0 RGBA16F at stride 16.
   - Inputs:
     - c3 is the dims block (`sky_dims_block_write 0x808462f0`);
     - c4 is the atmosphere block (`sky_atmosphere_block_write 0x8049a0c0`, float32 with its fused multiply-adds);
     - the fragment stage's location 0 is the skybin's 256x32x16 part, trilinear and clamped.
   - Output: a 256x256 RGBA16F LUT. Blend and depth are off, and back faces are culled (the capture's cull 2).
   - Gates: `[sky+0xbc0]` as the code leaves it is 0x1130060 from `sky_lut_set_construct` (0x80cfcadc). Bits 0-2 are on
     (their writer is not found; all four captures bake). Bit 16 is cleared after the on-demand bake. The set's bytes
     +0 and +1 are 1.
2. **`sky_analyze`** (AglShader 499dbfd0721d2858, one 32x32 group, `exposure_record_pass`).
   - gsys_user1 is placed unshared in the arena with +0x30..+0x6f zeroed, and the dispatch adds into it.
   - Every later draw, and the fog's 879, reads that record.
3. **M27e2, the sky draw** (`sky_draw 0x802a5e20`): agl_technique_pfx `sky_postfx_sky` variation 16 (VS 47f298834098c29d,
   FS fd5ed85c82643039).
   - It draws into the HDR colour before the foliage and opaque draws. The depth is bound with test and write off; blend
     is off and back faces are culled.
   - The 0xec-byte view block (`hr::sky_view_block`) is transcribed word by word, including `math_mtx44_inverse
     0x802a5b60` instruction by instruction. It sits at VS c4 and FS c3, the atmosphere block at FS c4, and the LUT at FS
     location 0.
4. **Where the LUT is read:**
   - the Model FS's `gsys_user0` (sysbind "SkyInscatter");
   - the fog composite's cSkyInScatter.
   - Env +0x668 is now SfParam_density when the palette's VolumeFogDisableScatterFog is clear (I) and the sky bakes.

**Inputs from the game's path** (`hr::sky_frame`, the `scene_env_wm_apply` stores; `zoo/render/sky.cpp`):
- from the SkyParam file: static rayleigh / mie, radii, altitude and post-fx offsets, render_sun_*, ground_color,
  DynamicModifySunColor;
- from the palette: values 0x3b..0x3e, 0x43..0x47, 0x4d..0x50 (FogStart / FogEnd = `env_palette_value_get` cases
  77 / 78) and FogColor;
- the main light's travel, and 2^-EV' for +0x718.

**Verification** (captures only check):
- **LUT:** bit-exact (every texel) against sample_kokiri_day img459 and texdump2_sage img458.
  - hyrulefield_child is within 0.9% everywhere. Its atmosphere block differs only in +0x20..+0x3c: the light's
    intensity × 2^-EV' (the game adapts EV: 6.769 vs the zoo's 6.711) and the sun's direction (1e-6). Both are known
    approximations (EV' = EV, the WorldParam sun).
  - The Deku Tree's SH is zero, as captured.
- **SH:** sky_analyze on the GPU gives Kokiri's record (0.811056, 1.047762, 1.613407 ...) and Sage's (0.055818,
  0.182661, 0.488387), matching the capture to the 6th digit.
- **Blocks:** Kokiri's dims block and its view block are word-for-word the capture's.
  - The atmosphere block differs only at +0x60..+0x6f (ground_color, below) and +0x90 / +0xa0. SkyArbitraryColorHour6 /
    Hour12 are not in Kokiri's palette chain; the game reads the root struct's default, (1, 1, 1, 0) in the capture, but
    the constructor that sets it is not found, so the zoo uses 0.
  - The bake does not read those words (the LUT is exact). Whether the sky FS does is not checked.

**Numbers** (all / masked / within 8; 3 runs each, the same every run):

| Scene | Before | After |
|---|---|---|
| kokiri_day | 19.4 / 17.9 / 32.7% | 19.5 / 18.0 / 32.3% (the top-left and top-centre cells 0.8 / 0.5 worse: the distant haze brighter) |
| dekutree | 9.0 / 8.4 / 49.3% | unchanged (zero LUT) |
| hyrulefield_child | 35.1 / 33.3 / 14.3% | 21.1 / 18.7 / 14.7% (the sky drawn) |
| zoo_static | overall 6.4 / masked 5.4 | unchanged (305 pixels by at most 3) |

**Goldens:** kokiri_day, hyrulefield_child and zoo_static were re-recorded; the old set is in goldens_slice35.

**Open:**
- `sky_analyze` adds atomically, so the record's last bits depend on the GPU's order, as in the game. One or two
  pixels then differ by 1 level from run to run. In kokiri / hyrulefield the foliage tie rule absorbs that. In
  zoo_static (no foliage, exact compare) the "two frames differ" check failed in 3 of 5 runs, by one pixel by 1 level.
  The check was not loosened.
- The Sage Room's capture records the bake but no sky draw, while the call-site gate (`[c98]+0xbc0` bits 2 and 5) and
  `sky_draw`'s own gates pass with the traced state. Whatever stops it is not found, so the zoo draws the sky there; it
  is hidden by the room.
- ground_color: the file has (0.5, 0.4, 0.3, 1) and the capture's block (0, 0, 0, 1). No writer was found, so the zoo
  uses the file's value. Only the sky FS reads it (cGroundColor).
- wm +0xb5c (atmosphere +0x70) is 0 from the init store (0x803ce96c). Its clock blend (0x803cfc28) is not run.
- `[scene+0x9f0]` +0x118 / +0x138's blend paths (0x803daf..0x803db10c) and wm +0xcf8 bit 0 (the density's zeroing)
  are not read.
- The cube sky `[ca0]` (its bake and draw) is not made.



## Slice 36: the env cube chain traced (no zoo change)

The env cube's chain is traced from the game's code, end to end, in ambient-probe.md "2.0 The chain, traced". This
slice did not change the zoo: the cube is still black. The cube-mean stopgap (the Sage capture's gsys_user1 +0x80..+0x8c
words) is still in place.

**What the code says** (C, the listings; frame-passes W6, W7, M7c):
1. **Capture** (W6). The call chain is `layer_decals_static_shadow+0xe4` → `pass_env_cube_capture_gate 80288be0` →
   `pass_env_cube_capture 80288d10` → `pass_env_cube_capture_face 80288e50`.
   - It renders one face a frame, face `[entry+0x18c]`, into the raw 128² R11G11B10F cube's layer of the same index.
   - The face camera (`pass_env_cube_camera 8025e740`) is one of six sead LookAtCameras made at init
     (`pass_env_cube_face_table 80ec4220`), with fovy π/2 and aspect 1. Faces 0..5 look along +X, −X, +Y, −Y, −Z, +Z,
     with up +Y, +Y, +Z, −Z, +Y, +Y.
   - The order within a face:
     - depth cleared to 1 (the colour is not cleared);
     - the cube-key job: the `gsys_cube_map` / `_only` materials with their cubemap programs, and the terrain's cube
       programs;
     - listener phase 1: the cube sky `[ca0]` (depth test on, after the scene) and vfx;
     - a second key when flag bit 1 is set;
     - listener phase 2: the bake lights.
2. **Raw mips** (W7, part 1). After the sixth face, `pass_env_cube_face_end 802b7f70` → `pass_cubemap_filter_caller`
   → `pass_cubemap_filter 807d3000` runs agl_common `cubemap_mipmap`, variation USE_CUBEARRAY 0. The program was
   found by the game's program-table index 183 against the name table at 0x84c23e38.
   - It draws per mip m = 1..7 into all six layers as MRT.
   - Its uniforms: a 0x130-byte block of six face bases (read from the constants, listed in ambient-probe.md) and
     (m − 1).
   - This is the "prefilter". The frame-passes row that gave `1edafd48` for it was the copy, below.
3. **Copy** (W7, part 2). `pass_env_cubemap 8025fee0` runs `texture_cube_map` (`1edafd48`) into `gsys_cube_map`:
   - every frame, 2 faces x 8 mips, blended with constant alpha 0.2;
   - while the weight `[+0x18]` is ≥ 1, all six faces unblended.
4. **Analyze** (M7c). `pass_env_cube_compute` → `env_cube_exposure_pass` → `ab7699ee` into gsys_user1 +0x80..+0x8c.
   - Nothing else is dispatched there.
   - The 8x1x1 `4b03b304` dispatch that frame-passes had put under M7c is recorded by `cull_gpu_dispatch` (s30 call
     chain).
   - Env 0x460 is not the analyze's output: it is the palette's CubeMapAmbientColor (ambient-probe.md 3).

**The zoo plan** (in order; handover work/handover/re-cube.md):
1. Bake the cube sky `[ca0]`'s LUT set (sky.md rows 2-4: the `[ca0]` params copy, its atmosphere block and its
   view's near / far).
2. Render the six faces: the game's face cameras at the look-at point; per face a camera block built like the main
   one; draw the cube-map draws (SLOT_CUBEMAP, materials with `gsys_cube_map` / `_only`), then the sky with the cube
   view block.
3. Run `cubemap_mipmap` for mips 1..7.
4. Copy with `texture_cube_map`, six faces unblended.
5. Dispatch `ab7699ee`, then bind the probe cube as `gsys_cube_map` (the Model FS slot; the moss slot 19), and remove
   the stopgap.
6. Verify against the probe cubes dumped by sample_* (`img469.bin`, 8 mips) and texdump2_sage (`img467.bin`).

**Open:**
- the writer of the face range (entry +0x1b8 / +0x1b9) and of the eye (+0x178);
- the copy's initial weight;
- that the entry's filter object (+0x1b0) is the `cubemap_mipmap` object (I);
- the face-0 branch of `pass_env_cube_camera`;
- the bake-light list.

**Runs:** none. No GPU run was made, so no goldens changed and no goldens_slice36 copy was needed. The four samples'
numbers are slice 35's.

## Slice 37: the env cube implemented (measured in slice 38)

The zoo now runs ambient-probe.md 2.0 steps 1-5 every scene frame (`--no-env-cube` turns it off):
1. **W5 +0x63c**: the cube sky `[ca0]`'s LUT, from `hr::sky_frame_cube` (`scene_env_procedural_update 0x80494700`
   B6-B10: the travel normalised, colour x +0x718 with +0x718 = 1, the clamps, fog alpha x scene+0xdb0 x scene+0xdbc)
   and the main view's eye y / near / far (B10's `sky_atmosphere_update` call).
2. **W6**, six face frames before the measured one, faces 0..5: the face camera (`hr::cube_face_camera`, the table of
   `pass_env_cube_face_table`) into gsys_context (`SceneInputs::face_camera`, 128²), depth cleared to 1, colour kept;
   the cube draws (`GpuModel::cube_draws`: materials with `gsys_cube_map` / `_only` starting with '1', SLOT_CUBEMAP; the
   terrain's programs 51 / 27); the cube sky (`sky_draw` view block per face, s2 = scene+0xe74 = SkyCubeMapCoef x env
   0x388, `scene_env_wm_apply 0x803dbf3c`), depth test on.
3. **W7**: `cubemap_mipmap` (USE_CUBEARRAY 0) mips 1..7 as 6-target MRT; `texture_cube_map` into the probe cube, all
   six faces x 8 mips unblended.
4. **M7c**: `cube_map_probe_analyze` 4x4x6 into gsys_user1 +0x80..+0x8c (the record now zeroed +0x30..+0x8f).
5. The probe cube is bound as `gsys_cube_map` (sampler 258). **Stopgap removed:** the Sage Room capture's +0x80 words.

**Verify (kokiri_day, one run):** the eye equals the capture's cube view (-32.27, 122.54, -65.78) and s2 its 0.5; the
probe's geometry-only layers (1, 3, 4) are within 2-10 % of img469's means, the sky / sunlit layers (0, 2, 5) 2-4x too
dark. Cause found in code but not implemented: the cube lists are distance- and plane-culled per cube camera
(`cull_cpu_shapes` 0x8009fb3c..0x8009fc74, far 45 m in Kokiri), the zoo draws all 5579 listed shapes a face (game 135).
**Not done:** the four samples' numbers, goldens (every scene changes; not re-recorded), frame-passes status. Handover:
work/handover/re-cube.md "Slice 37".

## Slice 38: the cube cull, measured

Code (ambient-probe.md 2.0 "The cube cull"; labels env_cube_frame_setup 8035d6a0, env_cube_cull_far_set 80ea2d60,
view_camera_set 8035a410, env_cube_unit_position 8034d860, cubemap_unit_pool_init 80911e10,
gamebancparam_rendering_mode_parse 80f5d470):
- **The per-face cull** (renderer.cpp, the face loop), cull_cpu_shapes 0x8009fb3c..0x8009fc74. An instance's cube draws
  are drawn into face i unless its sphere fails one of three tests against the face's cull camera:
  - `near - r > depth`;
  - `far < depth - r`;
  - the largest side-plane distance `(max(|x|, |y|) - t·depth) / sqrt(1 + t²)` is ≥ r, with t = tan(π/4).
  The sphere is **I**: the model's drawn box through the instance's world matrix, its centre and half diagonal. The
  game's `[item+0x60]` writer is not traced. The terrain is not culled; it has its own job, not read.
- **Near / far:** `SceneInputs::EnvCube::cull_near` = 0.1 (mgr+0x10). `cull_far` = 45 when the graphics mode is 0, else
  100 (mgr+0x14, f_80ea2d60). The mode comes from GameBancParam `RenderingMode` (`SceneDesc::rendering_mode`, the
  index in g_83f38bb0). That link is **I**; it gives Kokiri / Sage / Hyrule Field 0 and Deku 1, as captured.
- **The cube sky's view block** now uses the cull camera's projection and near / far (0.1 / 45 or 100), as `f_80279e10`
  hands sky_draw.
- **The cube sky's compare is EQUAL**, from the captures' dt 1 dw 0 dop 2. It was LEQUAL (I).
- **The cube draws use the last LOD:** `min(16, meshes - 1)` (0x8009fc84..0x8009fcbc, mgr+0xa = 16). That the count is
  the mesh count is **I**. A meshlet shape keeps LOD 0.
- **The face draws' system textures:** unchanged (white `gsys_ssao` and shadow mask, neutral cascades). The game sets
  only `gsys_ssao` = White2D, and its Kokiri face draws bind no mask or cascade image (s32_kokiri_fog).

Per-face draws (instances kept / culled), with the terrain's 127 (Kokiri) tiles still in every face:

| Scene | Draws per face, faces 0..5 |
|---|---|
| kokiri_day | 364 702 344 185 241 1302 |
| dekutree | 232 1470 517 908 712 319 |
| hyrulefield_child | 399 346 299 295 337 344 |
| zoo_static | 48 48 12 16 12 270 |

Kokiri face 0 keeps 178 of 3628 instances. The game's face has 135 draws in all (55 of them terrain).

**The probe cube against the captures** (mip 0 per layer; the dumps hold mip 0 only, so mips 1..7 are checked only for
keeping the mean, which they do within 6%: mip 7 is 4-6% below mip 0). Mean zoo / game:

| Scene (dump) | L0 | L1 | L2 | L3 | L4 | L5 |
|---|---|---|---|---|---|---|
| kokiri_day (img469) | 0.53 | 1.03 | 0.32 | 1.09 | 1.03 | 0.67 |
| dekutree (img469) | 1.07 | 1.20 | 1.06 | 1.15 | 1.01 | 1.27 |
| hyrulefield_child (img469) | 1.15 | 0.71 | 0.40 | 8.58 | 3.70 | 0.34 |
| zoo_static (img467) | 0.91 | 0.97 | 1.00 | 1.71 | 0.93 | 0.95 |

- The geometry now matches face for face (Kokiri, Hyrule Field: the same walls, gates and floor in each layer).
- Kokiri's sky and sunlit layers are still dark. The game's sky is brighter and has clouds, and its sunlit ground is
  brighter.
- In Hyrule Field the game's floor (layer 3) is in shadow (0.011) where the zoo's is lit. Its sky has clouds where the
  zoo's has none.
- Sage layer 3 (the water floor) is 1.7x.

**Numbers** (all / masked / within 8; 3 runs each, the same every run):

| Scene | Slice 36 | Now |
|---|---|---|
| kokiri_day | 19.5 / 18.0 / 32.3% | 19.5 / 18.0 / 32.7% |
| dekutree | 9.0 / 8.4 / 49.3% | 9.0 / 8.5 / 48.9% |
| hyrulefield_child | 21.1 / 18.7 / 14.7% | 21.3 / 18.8 / 14.0% |
| zoo_static | 6.4 / 5.4 (70.2%) | 6.5 / 5.4 (70.4%) |

Pictures: work/zoo/out/cube_<scene>.png (the slice 36 frame, i.e. goldens_slice37 | now | game). `--no-env-cube`
reproduces the slice 36 frame up to the sky_analyze flake (zoo_static: 2 pixels by 1).

**Goldens:** all four scene goldens were re-recorded, because every scene now binds the probe cube (`gsys_cube_map`)
and the cube-analyze record (`gsys_user1` +0x80) where slice 36 had black and the Sage stopgap. The item goldens pass
unchanged.

**Stability:**
- zoo_static failed the two-frame check in 3 of 3 runs with the cube (1-3 pixels by 1) and in 2 of 5 without it
  (`--no-env-cube`). So the cube analyze's atomics add flake on top of sky_analyze's. The check was not loosened.
- dekutree fails every run by 1 pixel (18 levels), the known moss tie.
- kokiri_day and hyrulefield_child pass, by the foliage tie rule.
- 0 validation errors; page faults 16 → 16.

## Slice 39: local lights (traced only; stopped early for the change of priorities)

- No zoo code changed, no GPU run, goldens untouched. The findings are in [lights.md](lights.md):
  - the Bake/Light `.bklight` format (points, spots, area lights);
  - the env cube's phase-2 bake-light draw (`bake_light_cube_draw` 0x8098bff0) over its point list;
  - the cluster light lists, which the GPU builds (agl_common `view_frustum_cluster`, output = gsys_view_proj_data).
- The main view's c3 cluster header (0x940..0x97c) is the default 1x1x1 in all samples. So the material FS reads
  cluster 0's count and start, and indices from the cluster-header words. That gives:
  - Kokiri: eod record 0, a spot of radius 7.5;
  - Deku: an empty record;
  - Hyrule Field: none.
  - The start comes from GPU atomics (nondeterministic in the game).
- Next: the header's writer and its condition; then the bklight loader and the phase-2 draw in the zoo.

## Slice 40: foliage, Turf (the shared chain's CPU blocks not yet derived)

**Turf is drawn by the game's chain** ([foliage.md](foliage.md) 5, 7). `zoo/render/foliage.{h,cpp}`, `renderer.cpp`
(`foliage_compute`, `draw_one`).
- Load: `<banc>.<scene>.Turf.flnt.zs` is uploaded as is. Its header and UboBindless entry (type 7) are set as for Moss. Two
  kinds share the file: `Turf4` (carrier `Foliage.FoliageTurf`) and `Turf1` (`Foliage.FoliageTurf1`). They are mesh-only:
  no task stage.
- From files:
  - cTurfParam (0x1400) from ResTurfList/Default + ResTurf + ResTexArray/Turf. It matches the Kokiri capture byte for
    byte in all 14 records.
  - The height map: the store texture GameBancParam HeightMapParam.FtxbName names.
  - Env 0x390 / 0x3a0 as `scene_env_height_map_params` (0x8048ea60) writes them. They match Kokiri and Hyrule Field to
    the bit.
- Per frame, after the draw list:
  - the heads of SsboMeshTemp (0x118040) and the two instance buffers (0x654040 each, the game's sizes; the programs
    clamp to them) are reset to `{0, 1, 1, 0}`;
  - `foliage_mesh_turf` STEP 0 (variation 0, ENABLE_VFOC 0) runs indirect on the Turf list's head;
  - STEP 1 (variation 8) runs indirect on SsboMeshTemp's head, with t0 cFluidSimulationVelocity Black (the capture's
    texture is never written in that frame: I) and t1 the height map;
  - the turf4 / turf1 draws are `vkCmdDrawMeshTasksIndirectEXT` on their buffer's head, MESH_FIRST 0. The prepass draws
    program 2, the colour pass program 0 (EQUAL), and there are no cascade draws (DisableTurfShdw: the capture has none).
  - The draws' `gsys_environment` is the frame's, with the height map words.
- Foliage storage is now per kind (Moss: user4 / user6 header and list; Turf: user6 = its instance buffer).
- Not drawn: maps with `MultiLayeredMapHeight` (the Deku Tree). Their layer pick reads runtime state that is not traced
  (foliage.md 5).

**Counts** (readback, every run the same): Kokiri: list 60 cells, temp 735, turf1 6, turf4 708. Hyrule Field: 25 cells,
temp 16323, turf1 10385, turf4 4260.

**Numbers** (3 runs each; before = goldens_slice40):

| Sample | all | masked | within 8 | pixels changed (> 8 levels) |
|---|---|---|---|---|
| kokiri_day | 19.5 -> 19.5 | 18.0 -> 18.0 | 32.7% -> 32.7% | 541 |
| hyrulefield_child | 21.3 -> 21.3 | 18.8 -> 18.8 | 14.0% -> 14.0% | 4691 |
| dekutree | 9.0 -> 9.0 | 8.5 -> 8.5 | 48.9% -> 48.9% | (turf left out) 1 px tie |
| zoo_static | | | | 0-1 px (sky / cube atomics) |

The turf adds small tufts on paths and clearings. At this precision it neither helps nor hurts. The runs are stable: the
turf pixels are the same in all 3 runs (only the moss ties vary, as before).

**Goldens** (old set work/zoo/goldens_slice40): scene_kokiri_day and scene_hyrulefield_child re-recorded for the turf;
the others are unchanged.

**Not done in this slice** (the task's list, by the user's priority):
- the shared chain's CPU blocks: UboCtx, ShootLeaf, ShootBranch and the moss params are still the capture's (STOPGAP).
  The writer is found: `vegetation_ctx_update` (0x80587c80, 4790 instructions). It builds a 0x430-byte struct at sp+0x168,
  memcpy's it into UboCtx (0x80589d20), then writes the frustums. It is not read field by field yet.
- Undergrowth4, Stone, LowTree / Ornament: not started.
- The structure: Turf is a second hand-written path beside Moss. The coordinator asks for one generic chain driven by the
  game's per-kind tables (cull_scene_blocks_init's kinds, vegetation_mesh_placement's dispatch groups, the draws). That
  is the next refactor, before more kinds are added (work/handover/re-foliage.md).

## Slice 41: foliage, one table-driven chain; Undergrowth4's chain and flowers

**The chain is generic** ([foliage.md](foliage.md) 4, 7, 8). `zoo/render/foliage.{h,cpp}` holds the game's tables;
`renderer.cpp` (`foliage_compute`, `draw_one`) runs them without per-kind code.
- Kinds: the grid placement types 4..8 (cull_scene_blocks_init's foliage_placement_file_load calls). A kind's file is
  uploaded as is; per-kind code only for its parameter blocks (Turf: cTurfParam from ResTurfList; Moss / Undergrowth4:
  STOPGAP captured).
- Dispatches (`dispatch_specs`): vegetation_mesh_placement's groups in the game's order: turf STEP 0, leaf STEP 0 type 0,
  turf STEP 1, leaf STEP 1 type 0. Each is a program chosen by its option values (code key checked), named ubo / ssbo /
  texture bindings (slots: the variation's reflection) and the head it runs indirect on.
- Buffers (`kBufs`): culling object a's lists, sized as the game's. Their heads are reset each frame as
  cull_gpu_lists_reset does, with the leaf / stalk lists' set member (0x37000 / 0xa000 from their constructors
  0x80c57cd0 / 0x80c571b0).
- Draws (`draw_specs`): a carrier per draw, blocks and storage by the carrier's names, the indirect record.
- Refactor proof: with Undergrowth4 off, kokiri_day and hyrulefield_child differ from slice 40's binary by 1-4 pixels of
  1 level, the same as slice 40's own run-to-run spread (1-3 pixels, 1 level: turf instances are ordered by atomics, as
  in the game; slice 40's "stable" was luck). dekutree is unchanged (4db7c06f8812e0a2, its known moss tie).

**Undergrowth4.** Leaf STEP 0 (variation 0, `6b176c683d045857`) and STEP 1 (variation 32, `102f5b0abb0f1e63` = the game's)
run on the Undergrowth4 file with the captured UboShootLeafParam and node pool. Readback, Kokiri: list 382 cells, temp
22172, leaf records 50944 / 6241 / 23023 / 4357 / 0, stalk 2884 / 972 / 942, flower 88. Drawn: **flowers** (their list
has one record: f_80c587e0), prepass, colour (EQUAL) and the cascades. Held: leaf, leaf_near and stalk; which of the
lists' 5 / 3 records each draw reads is not traced (foliage.md 10.7). Not on the Deku Tree map (its height map needs the
untraced MultiLayeredMapHeight state, as Turf).

**STOPGAPs** (zoo/captured.cpp, from the sample's blockdump): UboCtx, UboShootLeafParam, UboShootBranchParam, moss
params (as before); new: SsboNodeTree (0x8bfc0), the leaf / stalk 0xa280 and 0x4000 blocks, the flower 0x6000 block.

**Numbers** (3 runs each; before = goldens_slice41):

| Sample | all | masked | within 8 | pixels changed (> 8 levels) | run-to-run |
|---|---|---|---|---|---|
| kokiri_day | 19.5 -> 19.5 | 18.0 -> 18.0 | 32.7% -> 32.7% | 85 (flowers) | 1-3 px |
| hyrulefield_child | 21.3 -> 21.3 | 18.8 -> 18.8 | 14.0% -> 14.0% | 466 (flowers) | 2-3 px |
| dekutree | 9.0 -> 9.0 | 8.5 -> 8.5 | 48.9% -> 48.9% | 2 (moss tie) | 0-2 px |
| zoo_static | | | | 0 | 0-2 px (sky / cube atomics) |

The flowers add no tie pixels (the spread is the turf / moss one). Images: `work/zoo/out/foliage2_<scene>.png` (before |
after | game). Goldens re-recorded: kokiri_day 3b2d9e4d396d2a15, hyrulefield_child 933193c5691ac568 (flowers); dekutree
and zoo_static unchanged.

## Slice 42: the leaf, leaf_near and stalk draws (the ferns)

**The indirect records, from the drawers' code** ([foliage.md](foliage.md) 8). Each foliage draw kind is a drawer class;
its vtable holds its name methods and a draw method. The draw method picks the record of the instance list by the pass
(`[ctx+0x39]` 1 / 8 = the cascade passes, `[ctx+0x64]` = the cascade) and draws `DrawMeshTasksIndirect` on the list
block's address + 16 x record:
- leaf (`801a46a0`): record 0 in the prepass and colour pass, cascade c -> record c + 1;
- leaf_near (`801a4090`): record 4; no cascade draws;
- stalk (`801a4a30`): record 0; cascades 0 / 1 -> records 1 / 2; none in cascade 2;
- flower (`801a43e0`): its one record; none in cascade 2 (slice 41 drew it in all three).

In a cascade each binds the UboCtx copy cascade + 1. vegetation_ctx_update fills the copies the same and stores the copy
index at +0x5c (0x80589d48; the Kokiri blockdump's cascade copies differ from the main one only there).

`foliage.cpp` `draw_specs`: `held` is gone; each DrawSpec has `indirect_off` (the main record) and `cascade_off[3]` (-1:
no draw in that cascade). `renderer.cpp`: `draw_foliage` skips a cascade with no record, `draw_one` takes the cascade's
record and writes the copy index into the kind's Ctx block (`Foliage::kCtxCopyWord`). No per-kind code.

**Readback before enabling** (draws held, Kokiri): leaf records {1592 groups, 50944} / {196, 6241} / {720, 23023} /
{137, 4357} / {0, 0} (leaf_near draws nothing at this camera), set word 225280; stalk {91, 2884} / {31, 972} / {30, 942},
set word 40960. All counts are within the lists' clamps. Kokiri now has 21 foliage mesh draws: the game's set without
stone and impostors. Page faults stayed at 16; validation errors 0.

**Numbers** (3 runs each; before = goldens_slice42):

| Sample | all | masked | within 8 | run-to-run |
|---|---|---|---|---|
| kokiri_day | 19.5 -> 16.8 | 18.0 -> 15.2 | 32.7% -> 33.7% | 1-93 px, mostly 1-4 levels, 1-2 px up to 44 |
| hyrulefield_child | 21.3 -> 21.2 | 18.8 -> 18.8 | 14.0% -> 14.0% | 0 or 24-26 px (one small plant flips, up to 89 levels) |
| dekutree | 9.0 -> 9.0 | 8.5 -> 8.5 | 48.9% -> 48.9% | 1-2 px (moss tie; no Undergrowth4 on this map) |
| zoo_static | 6.5 / 5.4 (regions) | | | 0-1 px (sky / cube atomics) |

The new spread is the foliage tie: the leaf instances' order comes from the STEP 1 compute's atomics, and the colour
pass tests EQUAL against the prepass, so where two leaves meet at one depth the last one drawn shows. In Kokiri 87 of 92
differing pixels lie on the newly drawn leaves and their shadows. The leaves are high-contrast, so some tie pixels go over
the two-frame check's 4 levels: kokiri_day failed it in 8 of 10 runs, hyrulefield_child in 6 of 9. A run whose
plant state differs from the golden's fails the golden compare.
The checks were left as they are. Zeroing FoliageSsboGather each frame does not change this (tried); the STEP 1 program
only appends to it.

Goldens: kokiri_day (5d8281ba469320c2, a run's final frame, since the two-frame check rarely passes) and
hyrulefield_child (85a015428b1162c3) re-recorded for the ferns; dekutree and zoo_static unchanged. The old set is
goldens_slice42. Images: `work/zoo/out/ferns_<scene>.png` (before | after | game).

**Still captured** (STOPGAP, zoo/captured.cpp): UboCtx, UboShootLeafParam, UboShootBranchParam, moss params, SsboNodeTree,
the 0xa280 / 0x4000 / 0x6000 draw blocks. What slice 42 found for them is in foliage.md 8 / 10.7: the drawers bind the
blocks from the manager `[[g_84c9f2c8]+0x120]` (+0x250 the 0x4000 block, +0x1b8 the 0xa280 block, +0x2d8 the flower's 0x6000,
+0xa8 ShootBranch), so their writers are the writers of those ubo objects. A pool slot's index is the node-tree id in
the UboShootLeafParam records (word 0, low byte). Where those ids are assigned is still open.

## Slice 43: foliage Stone; the LowTree / Ornament unit block traced, its param ids not

**Stone (in).** The Stone grid file (type 8) runs through the same table as Moss: a task + mesh kind on the Stone draw
list (`foliage.cpp` `draw_specs`, entry "Stone", placed before Moss as in the Kokiri drawlog: prepass seq 361 / 373,
colour 1247 / 1252). The stone drawer `82c02bc0` binds UboCtx copy cascade + 1 in cascades 0..2 (csinc 0x82c02c20), so
it draws in all three. Its task stage reads that copy (the +0x5c word) to skip the main view's frustum test, so a
cascade needs its own task step. `Foliage::Kind::task_header / task_pool` are now one per pass ([0] prepass and colour,
[1 + c] cascade c). The renderer runs the prep and task steps per pass, with the cascade's copy index written into the
task stage's UboCtx, and each draw reads its pass's header. Moss keeps one (no cascade program).

**cStoneParam from files** (`stone_params_build`, foliage.md 5): 0x40 bytes per ResStoneList/Default entry (tex index in
ResTexArray/Stone, VtxTransRange, Height / Width rates, ColorScale, ColorDiffPlus / Minus, RghScale, ColorAdjust RGB,
Metalness). It matches the captured 0x1000 block byte for byte (all 39 records and the zero tail; the Deku and HF
captures hold the same block). The packing code is not traced, as for Turf. No stopgap was added for it.

**Readback before enabling** (task headers {mesh groups, 1, 1, ...}): Kokiri list 60 cells, prepass 27 groups,
cascades 15 / 23 / 1. Deku 78 cells, 171 / 81 / 81 / 81. HF 33 cells, 131 / 0 / 176 / 6. The pool used at most 64896
of 1,703,936 words (2048 tasks x (32 threads + 800 payload words)). Validation errors 0. Page faults stayed at 16.

**LowTree / Ornament (not in).** Traced (foliage.md 3): `foliage_unit_placement_file_load` 0x80c63b80. The GPU block is
not the file. `cull_task_block_fill` 0x80cb2a40 repacks it through `cull_task_block_create` into ten members (the file
size checks the layout). Member 5 holds each kind's param id from `vegetation_shootbranch_id_lookup` /
`vegetation_shootleaf_id_lookup`, hash maps filled in registration order (`vegetation_shoot_param_register`'s atomic
counter, under `vegetation_shoot_param_pack` 0x80cb14e0). The order of the arrays it walks (mgr+0xae8 / +0xb18) is not
traced, and no capture holds a unit block to check against. So the block cannot be built exactly yet, and the impostor
and leaf type 2 / 3 dispatches, the impostor draws and the banc units are not enabled (foliage.md 10.8). The subgroup
rule for all ten types is confirmed (ceil(n / 32); banc types 0 / 1 are 0 in every capture).

**Numbers** (3 runs each; before = goldens_slice43):

| Sample | all | masked | within 8 | run-to-run |
|---|---|---|---|---|
| kokiri_day | 16.8 -> 16.8 | 15.2 -> 15.2 | 33.7% -> 33.7% | 2-93 px (leaf tie, up to 44 levels) |
| hyrulefield_child | 21.2 -> 21.2 | 18.8 -> 18.8 | 14.0% -> 14.0% | 2-26 px (the plant flip, up to 89) |
| dekutree | 9.0 -> 9.0 | 8.5 -> 8.4 | 48.9% -> 49.2% | 0-1 px (two-frame check failed in 2 of 3: 3 px, stone / moss tie) |
| zoo_static | 6.5 / 5.4 (regions) | | | 1-2 px (sky / cube atomics), no foliage |

The pebbles are small at the Kokiri and HF cameras (Kokiri: 57 px with Stone alone over bare ground). Deku changes most
(50k px vs the old golden).

Goldens: kokiri_day (db5f028e6fba3db6, run 1), dekutree (b6e7f3aa572f4b16, run 3) and hyrulefield_child
(8c6006777bce0685, run 2) re-recorded for the stones. Each is a measured run's final frame whose two-frame check passed.
zoo_static is unchanged. The old set is goldens_slice43. Images: `work/zoo/out/canopy_<scene>.png` (before | after |
game; only the stones change).

## Slice 44: foliage Res sets and param ids traced; LowTree / Ornament unit blocks built and listed

**Ids (C, foliage.md 3a).** Each foliage Res set's members are the Pack/Foliage.pack (SARC) entries that match the set's
directory and bgyml suffix, in archive order: `vegetation_res_lists_load` 0x82c24db0 (filter 0x82c268c4..0x82c26984,
stores 0x82c26aec / 0x82c2759c / 0x82c2804c / 0x82c28afc). A member's index is its id, so the
`vegetation_shoot*_id_lookup` maps, the param blocks' record indices and the node-pool slots all use it. The ShootLeaf
ids are 0..202 (the set; `vegetation_undergrowth_leaf_params` 0x80cb56e0), then 203..263 Default4Leaf (0x80cb4c40) and
264..276 Default8Leaf (0x80cb4350); these are the head words [mgr+0x240/0x244/0x248] that
`vegetation_shoot_param_pack` 0x80cb14e0 writes. Checked at load (`res_set_check`): the node-tree id of every captured
UboShootLeafParam / UboShootBranchParam record equals the member's ResNodeTree index (195 + 75 agree, 0 differ).

**LowTree / Ornament (in, list stage only).** `unit_block_build` builds the cull_task_block_fill (0x80cb2a40) block from
`Foliage/Placement/Scene/<folder>/<banc>.<LowTree|Ornament>.flnt.zs`, with m5 = the kinds' set indices (ShootBranch set
for LowTree, ShootLeaf set for Ornament; max(0, -1) for a missing name, none missing in the samples). Types 2 / 3 get
their header, UboBindless gUnitGridPlacements entry and ceil(n / 32) subgroups. The draw list now fills their lists. Its
unit branch stores 4-byte entries at list+0x40 and skips an index >= 0x1000 (IR 383a566958350efe lines 7246-7440), so a
list uses at most 0x4040 of its 0xa040 bytes. Readback heads (instances / entries): Kokiri LowTree 1548, Ornament 2310;
Deku 0 / 146; Hyrule Field 2780 / 427. Subgroups match all three captures (Kokiri 141 / 145, Deku 2 / 104, HF 134 /
158). No mesh dispatch or draw reads these lists yet, so the image does not change. Option `FoliageOptions::units`.

**Not done.** The record packing inside `vegetation_shoot_param_register` (0x40 / 0x90), f_80cabe50 (ShootBranch 0x30),
f_80cae3f0 (0x4000), f_80caf250 (0x6000) and the pool's ImpostorInfo slots (384..488). So the captured ShootLeaf /
ShootBranch / 0xa280 / 0x4000 / 0x6000 / pool stopgaps stay. Also open: the impostor dispatches (not in
vegetation_mesh_placement), their VFC 0 keys and the impostor draws (foliage.md 10.8).

**Numbers** (3 runs each, --validate, 0 validation errors, kernel page faults 16 before and after; before = goldens_slice44):

| Sample | all | masked | within 8 (masked) | vs old golden |
|---|---|---|---|---|
| kokiri_day | 16.8 -> 16.8 | 15.2 -> 15.2 | 33.7% -> 33.7% | 1-3 px (leaf tie) |
| hyrulefield_child | 21.2 -> 21.2 | 18.8 -> 18.8 | 14.0% -> 14.0% | 1-26 px (plant flip, up to 89) |
| dekutree | 9.0 -> 9.0 | 8.4 -> 8.4 | 49.2% -> 49.2% | 1 px |
| zoo_static | 6.5 / 5.4 (regions) | | | 1-2 px |

The two-frame check failed in most runs (the known foliage / atomics ties); it was left alone. Goldens are not
re-recorded: the output is the old goldens' within the known tie pixels. Images: `work/zoo/out/canopy2_<scene>.png`
(before | after | game; identical but for ties).

## Slice 45: foliage impostors and the LowTree / Ornament leaves (the Kokiri canopy and background trees)

All from game code (foliage.md 7, 8, 10.8):

- **Dispatches** (foliage.cpp `dispatch_specs`, in the drawlog's order): impostor LowTree / Ornament colour
  (`cull_dispatch_lists` 0x80583e70, argument 3 bit 0 = IS_DEPTH_SHADOW; variations VFC 0: LowTree 16 `3e6fe279`,
  Ornament 0 `4247f1b4`), after the draw list; leaf STEP 0 type 3 (var 24, LowTree list record 1, its own temp) after
  leaf STEP 0 type 0; leaf STEP 1 type 2 (var 48, Ornament list record 1) and type 3 (var 56, on that temp) after leaf
  STEP 1 type 0; the impostor shadow dispatches (var 20 / 4, the game's own) last, on record 2 (+0x20). Bindings from
  the code at 0x805841a8..0x805845f8 and vegetation_mesh_placement's block B101; slots from the reflection.
- **Buffers** (kBufs): the culling object's six impostor lists (cull_gpu_results_create: four {0, 1, 1, 0} records, no
  set member), the transition states (filled once with {0, -1, -1, 1.0} as cull_scene_blocks_init does, 0x80c6301c),
  the lie states (zeroed, 0x80c62af0), STEP 0 type 3's temp, the Blade list (f_80c56f50, set word 12 = 0x5000). New
  binding sources: a unit type's VegeBehaviour (the draw list's s0 / s1) and the draw list's gather.
- **Draws** (`draw_specs`): LowTreeImpostor (0x801a60f0), OrnamentImpostor (0x801a6410), LowTreeShootLeafImpostor
  (0x801a6720): record 0 in the prepass and colour pass; in cascades 0..2 records 1..3 of the cascade list (a + 0x210),
  which is also their instance storage (`DrawSpec::cascade`, renderer `fol_storage_cascade`).
- The unit types' chain needs the same STOPGAP captured blocks as Undergrowth4 (UboShootLeafParam, the node pool with
  its ImpostorInfo slots, the leaf blocks); without them only the unit blocks run, as in slice 44.

Read back (Kokiri, last frame) and within the game's clamps: impostor outputs LowTree leaves 6280 (0x10000), branches
1203 (0x1000), Ornament 2165 (0x1400); cascades 0 / 642 / 9006, 0 / 15 / 1209, 0 / 453 / 1544; LowTree leaf temp 302
(0x4000); Leaf 56547 (0x37000); Stalk 14132 (0xa000). 41 foliage mesh draws in Kokiri and Hyrule Field, 7 in Deku.

**Numbers** (3 runs each, identical across runs; --validate, 0 validation errors; kernel page faults 16 before and
after every run; before = goldens_slice45):

| Sample | all | masked | within 8 (masked) | vs old golden |
|---|---|---|---|---|
| kokiri_day | 16.8 -> 18.2 | 15.2 -> 15.9 | 33.7% -> 34.0% | 1018351 px (the canopy) |
| hyrulefield_child | 21.2 -> 21.1 | 18.8 -> 18.8 | 14.0% -> 14.0% | ~253800 px (hill trees) |
| dekutree | 9.0 -> 9.0 | 8.4 -> 8.4 | 49.2% -> 49.2% | 1-3 px (ties) |
| zoo_static | unchanged | | | 1-3 px (atomics) |

Kokiri's background trees now have their canopies; they are darker than the game's through the fog (middle centre zoo
116 vs game 144), so the mean rises while within 8 improves. Images: `work/zoo/out/canopy3_<scene>.png` (before |
after | game).

Stability: the two-frame check failed in all 8 Kokiri and 8 Hyrule Field runs (several hundred 1-level tie pixels,
which also differ between runs: the impostor outputs are appended with atomics). It was left alone. The Kokiri and
Hyrule Field goldens are **not** re-recorded, because no run passed the check; candidates from run 1's final frame are
`work/zoo/out/golden_candidate_scene_<scene>.png`. Dekutree and zoo_static goldens are unchanged.

The depth passes now give a validation warning (not an error): the impostor prepass and cascade fragment programs
write `frag_color0` with no colour attachment.

## Slice 46: the foliage tie mark (the scene checks)

(Superseded by slice 55: the foliage lists are sorted and the checks are exact. The mark remains only as the opt-in
`--tie-mark` diagnostic; the footprint frames and the mask are gone.)

The scene checks (two frames equal, then the golden) left a blanket allowance for foliage: up to 64 pixels off by up to
4 levels. With the kinds of slices 40-45 the two-frame check failed in nearly every Kokiri and Hyrule Field run. That
allowance is gone. The checks now leave out exactly the pixels the foliage's draw order can change, which a check-only
mark finds, plus one level elsewhere where an analyze compute ran.

**What varies run to run, and where** (measured on kokiri_day with intermediate dumps, `--dump-bloom`, two runs):
- The cascades, shadow mask, linear depth, SMAA edges and weights are identical across runs. The foliage colour programs'
  output at pixels with one passing foliage fragment is identical (to 3e-5 in HDR: the analyze noise).
- The scene colour differs at 20 of the 223 tie pixels (below) by up to 80%, and elsewhere by < 0.1% (the env cube's raw
  faces and the fog's light probe differ in single bytes: sky_analyze / the cube analyze add with float atomics).
- In the presented frame every difference of more than one level sits on a tie pixel or within the bloom's reach of
  one. `--no-bloom` (3 runs): only tie pixels differ, plus 0-2 pixels by one level. The bloom spreads a tie pixel's
  change over hundreds of pixels, mostly by one level, and by up to ~13 levels next to bright ones.

**The definition.** A *tie pixel* is a pixel where two or more foliage colour fragments pass the colour pass's depth test
(EQUAL against the prepass depth, no discard) and their colours differ. Only there does the draw order (atomics) decide
the colour pass's result. The pixels where a foliage draw wrote are far more (Kokiri 617404, 29.8% of the frame). The
pixels with >= 2 passing fragments are as few as the tie pixels in these scenes (Kokiri 223, all of which differ in
colour). The *footprint* is the set of other pixels the tie pixels reach through the passes after the colour pass (the
fog composite, depth of field, bloom, SMAA). The mark is the tie pixels plus their footprint.

**The mechanism** (renderer.cpp, renderer.h `set_tie_mark`, `tie_mark`, `tie_colour`, `set_tie_patch`; check build
only, off unless the zoo's scene mode turns it on; `--no-tie-mark` turns it off):
- The depth-stencil is D32_SFLOAT without stencil, so nothing of the game's is reused. While the foliage's colour draws
  record, each draw's bound state is taped: shader objects, cull, depth test, push data (the banks' addresses in the
  frame's arena) and the indirect header's offset.
- After that rendering, the prepass depth is copied (through a buffer) into the mark's own D32_SFLOAT_S8_UINT image. The
  tape is then replayed twice onto it, depth EQUAL without writes:
  - replay 1: stencil INCREMENT_AND_CLAMP on pass (cleared 0 by the load op), and colour blend MIN into an RGBA16F image;
  - replay 2: colour blend MAX into another.
- The stencil and both colour images are read back. A tie pixel is count >= 2 with MIN != MAX in any channel.
- Nothing of the frame is written. depth_ goes through TRANSFER_SRC and back; colour_, the arena, the foliage buffers,
  the query and the stats are untouched. The replay comes after the foliage's own colour rendering and before the
  opaque colour pass.
- (Slice 54b replaced this with one check frame per fragment index k, each patching the k-th passing fragment's real
  colour; see "Slice 54b". The MIN / MAX version below missed pixels near ties on HF.)
- The footprint: after the scene's two frames, two more check frames (`set_tie_patch(0 / 1)`). Each clears every tie
  pixel to its least, then its greatest colour (a 1x1 `vkCmdClearAttachments` at the end of the foliage's colour
  rendering). The pixels where these two presented frames differ form the footprint. The check frames run after the
  scene's frames, so they never feed them. They are skipped with `--dump-bloom`, whose targets must show the scene's
  last frame; then only the tie pixels are left out. The summary lines printed after the frames (sky / cube records,
  fog) now come from the last check frame (the same up to the analyze noise).
- The mark is deterministic: the counts and the MIN / MAX are independent of the draw order. Both frames' marks agree in
  every run, the tie count is the same in every run, and the footprint changes by 1-2 pixels (the analyze noise between
  the check frames).

**The checks** (main.cpp `run_scene`):
- Pixels in the mark are left out of both comparisons.
- When sky_analyze or the env cube's analyze ran (all four scenes: the record words feed the ambient everywhere), a
  pixel off by exactly one level passes.
- Every other pixel must match in all four bytes.
- Each comparison prints the marked pixels that differ, the one-level pixels and the pixels over. The first pixel over
  is named.
- `<out>/scene_NAME_ties.png`: the tie pixels white, the footprint red, other pixels with >= 2 passing fragments grey,
  with one passing fragment dark grey.

**Excluded pixels per scene** (1920x1080 = 2073600):

| Scene | tie pixels | footprint (> 1 level) | in all | >= 2 passing | >= 1 passing (foliage drawn) |
|---|---|---|---|---|---|
| kokiri_day | 223 | 4135-4137 (210-211) | 4358-4360 (0.210%) | 223 | 617404 (29.8%) |
| hyrulefield_child | 287 | 1366-1369 (136) | 1653-1656 (0.080%) | 287 | 52482 (2.5%) |
| dekutree | 36 | 26 (3) | 62 (0.003%) | 36 | 306382 (14.8%) |
| zoo_static | no foliage | | 0 | | |

**Proof that the mark changes no pixel.** Each foliage scene was run once with `--no-tie-mark`. Its frames were then
compared with a mark-on run's final frame, outside that run's mark:
- kokiri_day: frame 1 / frame 0: 1 / 0 pixels differ, by 1 level;
- hyrulefield_child: 2 / 2 pixels, by 1;
- dekutree: 0 / 0, and frame 1 is the very same image (hash b6e7f3aa572f4b16, as on runs 1, 2 and 5 with the mark).

That is the analyze noise, the same as between two mark-on runs. Without the mark the checks fail: Kokiri 24 pixels
over, worst 15; Hyrule Field 163, worst 99; Deku 1, worst 18.

**Runs** (5 per scene, `--validate`, 0 validation errors, kernel page faults 16 before and after each):

| Scene | two frames | golden | marked pixels differing per run | others by one level |
|---|---|---|---|---|
| kokiri_day | 5 / 5 | 5 / 5 | 97-1614 | 0-2 |
| hyrulefield_child | 5 / 5 | 5 / 5 | 291-705 | 0-1 |
| dekutree | 5 / 5 | 5 / 5 | 0-3 | 0 |
| zoo_static | 5 / 5 | 5 / 5 | 0 | 0-3 |

**Goldens:** the old set is in work/zoo/goldens_slice46. scene_kokiri_day and scene_hyrulefield_child were re-recorded
(stale since slice 45). They match slice 45's candidates (`work/zoo/out/golden_candidate_scene_<scene>.png`) outside
the mark, but for 1 pixel by 1 level each. The mark is not stored: it is found again each run. So dekutree, zoo_static
and the items are unchanged.

**Numbers** (unchanged, as expected; all / masked / within 8): kokiri_day 18.2 / 15.9 / 34.0%, hyrulefield_child
21.1 / 18.8 / 14.0%, dekutree 9.0 / 8.4 / 49.2%.

Validation: the replays bind a colour target, so they add no warning (the same 9 `frag_color0` warnings of the depth
passes with the mark on and off).

Files: `zoo/render/renderer.{h,cpp}` (the mark, the replays, the patch, `half_to_float`), `zoo/main.cpp` (the checks,
`--no-tie-mark`, the check frames, `_ties.png`).

## Slice 47: water-volume shapes kept out of the model passes (Hyrule Field's green water)

The bright green blobs in Hyrule Field (20620 pixels, rows 681-843) were the `*_Surface` shapes of
`Land_HrlField_ZoraRiver_A_0x` (`Mt_Water_HrlField_ZoraRiver_A_Surface`, `Mt_Water_Surface`, option
`o_water_volume_surface` = 1), drawn by the zoo's colour pass with Model program 36. The game never draws these
materials' own programs: instance setup (`f_805134c0` 0x8051445c → B463) gives o_water_volume / o_water_volume_surface
materials pass bits 0x40000 / 0x80000 (`f_8051f560` 0x8051ffd4 / 0x8051ffec) instead of their pass setup, and only the
water-volume pass (`pass_closest_surface` 0x80299510, gated on `& 0xc0000` at 0x802996c4) draws them, with AglShader
`water_volume`. Full trace: docs/graphics/water.md.

- model.cpp skips shapes whose material has `o_water_volume` or `o_water_volume_surface` = "1" (skip reason "water
  volume"). HF 5 river models + 2 lake planes + 2 river rails, Kokiri 2, Deku 1.
- Not built: the water-volume pass (4 DRAW_TYPEs at 480x270 into id5193). `gsys_gbuffer_albedo` stays the game's
  WaterVolumeDataDummy (stopgap; the game binds that frame's id5193). The river surface (xlu_water) does not show in HF
  where the game has blue water (water.md 5).

Numbers (sample_vs_game all / masked / within 8):
- hyrulefield_child 21.1 / 18.8 / 14.0% → 19.7 / 17.3 / 18.8%; 0 bright-green pixels.
- kokiri_day 18.2 / 15.9 / 34.0%, dekutree 9.0 / 8.4 / 49.2%, zoo_static (zoo_regions overall) 6.5 / 5.4: unchanged
  (their goldens pass as they were).

Goldens: hyrulefield_child re-recorded (old set in work/zoo/goldens_slice47); the others unchanged. HF passed 3 / 3 runs
with the tie mark; validation 0 errors; page faults 16 throughout.

## Slice 48: the water-volume pass (M21) and the linear depth as a system texture

The water-volume pass `pass_closest_surface` (0x80299510) is built from the game's code (water.md 4a-4c: gate,
targets, the four sub-passes' clears and state, the per-view list `f_8034cea0`, the per-volume blocks, the binder B341).

- model.cpp: the o_water_volume / _surface shapes are built (non-primary: not in the model's box) into
  `GpuModel::water_draws` (Draw::water_volume 1 box, 2 surface) and still drawn by no model pass.
- renderer.cpp: AglShader `water_volume` variations 2 / 5 / 8 / 11 (checked by code key); six quarter-size targets
  (R32F, R16F, R32F, RG16F, RGBA32F, D32F); M21 recorded after the linear depth chain, before the colour pass. One volume
  per placed instance with water-volume shapes: u0.6 = (world, world, (0x40 + k, 0, 0, 0)), the 0x600-byte storage with
  `f_808a53e0`'s defaults (0, 1.0, 0, world row 1 .w); vertex blocks context / shape / environment / volume at c3-c6,
  fragment as the capture binds them; DRAW_TYPE 3's samplers at 0-3 by the stage's reflection.
- When the pass ran (`water_frame_`, obj+0x290 bit 4): `gsys_gbuffer_albedo` and the fog's cWaterVolume read the merge
  target; else WaterVolumeDataDummy (the game's "no water in this view"). Stopgap of slice 47 removed.
- `gsys_normalized_linear_depth` (system slot 20) now reads M19's linear depth `nld_` once the chain ran this frame
  (the HF water draw binds id4889, 1920x1080 R32F, there; blocks-environment.md slot 20). It was the Depth1 neutral.
- `--dump-bloom` also writes the five colour targets (bloom/water_*.bin; Renderer::read_water).

Verification (D): on the 40449 texels the game's id5193 covers, the zoo's merge matches within 1.6e-4 on all four
channels. The zoo has no view test (every volume is drawn: 14 in the HF view, the game's list has 2), so 6534 more
texels hold far volumes.

Numbers (all / masked / within 8): HF 19.7 / 17.3 / 18.8% (unchanged at this precision; 2507 pixels changed);
zoo_static 6.5 / 5.4 / 72.0% -> 6.4 / 5.4 / 72.4% (the Sage Room water cubes read the linear depth); kokiri_day and
dekutree unchanged (their frames match the goldens). The HF river surface stays flat grey: its program reads more than
the merge (water.md 6: the volume fog's volumes, id872, id895 / id898, id726 in slots the zoo fills with dummies).
Picture: work/zoo/out/water2_hyrulefield_child.png (before | after | game; the two moat crops below).
Goldens re-recorded: zoo_static, hyrulefield_child (old set goldens_slice48).

## Slice 49: the sky fog env words and UboCtx from code

**1. The sky fog words** (fog.md 2; `scene_env_procedural_update` 0x80494700). zoo/render/sky.cpp `sky_fog_words`
writes the procedural item's +0x600..+0x64c (env 0x7f0..0x83c) by B14 (0x80494a78..0x80494b9c, the sky's frame fields) or
B230 (0x80495a80, no sky), copies them reordered to env 0x640..0x68c (0x804986b8..0x80498748), then applies the two clears
after the copy (C, new in this slice): env 0x68c = 0 when the volume fog object's byte +0x1274 is 1, env 0x668 = 0 when
its byte +0x1275 is 1 (0x804987a4..0x804987c0, 0x80498b70). `scene_env_wm_apply` stores those bytes at 0x803db968 from the
palette flags VolumeFogIsEnabled (getter `f_803e7840` index 0x10) and VolumeFogDisableScatterFog (index 0x11). So the zoo's
old VolumeFogDisableScatterFog rule was right; the brief's "drop it" was not applied (fog.md 2 had it as G). `sky_set_b74`
is the sky view set's +0xb74 (`sky_atmosphere_block_write` 0x8049a148..0x8049a190; B14 reads it at 0x80494aa0). main.cpp
computes the words in scene mode, written whatever the volume fog does (scene_inputs.cpp; they were under
`volume_fog_on` before). Changes from before: 0x640 / 0x644 = 1 / (far − near), near / (far − near) (was 1 / far, near /
far); 0x64c = the palette's SfParam_oppositionscale (scene+0xde8, 0x803dbf50; was a constant 3); 0x66c = +0xb74 (was 0);
0x670 / 0x678 / 0x660 with the fmaxnm eps; 0x67c = 1 − min(0.3, g_83e61200); 0x68c from the clear; the item copy
0x7f0..0x83c (was zeros). palette.cpp's `sky_fog[20]` / `scatter_density` are gone.

Verification (bit for bit, `zoo: sky fog` log line vs the blockdump's env block): 40 / 40 words equal in
sample_kokiri_day, sample_dekutree, sample_hyrulefield_child and texdump2_sage (zoo_static).

| env | source | Kokiri | Deku | HF | Sage |
|---|---|---|---|---|---|
| 0x640 / 0x644 | 1 / (SfParam_far − near), near · that | = | = | = | = |
| 0x648 | P 0x860 (wm+0xb5c, 0) | = | = | = | = |
| 0x64c | SfParam_oppositionscale (STOPGAP default 3) | = (3, default) | = (3, default) | = (3.5) | = (3, default) |
| 0x650 / 0x654 | 1 / (FogEnd − FogStart), FogStart · that | = | = | = | = |
| 0x658 / 0x65c | the switch (1), 1 | = | = | = | = |
| 0x660 / 0x664 | fmaxnm(SfParam_attenuation, eps), SfParam_horizontal | = | = | = | = |
| 0x668 | SfParam_density, cleared by +0x1275 | = (0.85) | = (0: DisableScatterFog) | = (1.6) | = (0) |
| 0x66c | set +0xb74 | = | = | = | = |
| 0x670..0x67c | adhoc attenuations, 0, 1 − 0.3 | = | = | = | = |
| 0x680..0x68c | FogColor, alpha cleared by +0x1274 | = | = | = | = (alpha 0.7 → 0) |
| 0x7f0..0x83c | the item (before the clears) | = | = | = | = |

**2. UboCtx from code** (foliage.md 6; `vegetation_ctx_update` 0x80587c80). `Foliage::uboctx` now builds, over the
captured base: members 0..3 (view_proj, eye twice, the copy index per copy), cFoliageGlobalParam's P words (+0x98 GridSize,
+0x9c FrostEmissionRate, +0x134 TurfDensity, +0x150 200 / TurfDensity, +0x154 (TurfMinBlades + 1e-4) / TurfDensity, +0x16c
LeafShadowMargin, +0x170 TurfFarPow, +0x174 TurfRoughness, +0x1cc LeafShadowMarginEx, +0x218 / +0x21c ImpostorTransRate /
NoShdw), +0xa8 / +0xac (1 − 0x3f5db22d^step, 0x3f7d70a4^step), +0xb4 / +0x130 zero, member 11 +0x640 (fmul / fmadd
dot of the planes and the sun direction, ≥ 0), member 12 ones, member 13 subgroups. P is read from
`Foliage/ResFoliageScene/<banc>`; absent fields take the constructor `f_80e53c90`'s defaults (0x80e53ce0..0x80e53d20).
The captured words left (STOPGAP, each labelled in foliage.cpp by its untraced source): +0x60, +0x64 / +0x68 (runtime
counters), the wind +0x70.., +0x90 / +0x94 / +0xa0 / +0xa4 / +0xb0..+0xbc, the near-player boxes +0xc0..+0x12c and
+0x1a0..+0x1bc, the Turf file words +0x138..+0x14c / +0x1d0 / +0x1d4 / +0x228 / +0x22c, +0x158 / +0x15c, the view
direction +0x160.., +0x178..+0x19c, +0x1c0..+0x1c8, +0x1d8, the sun direction +0x1e0.., +0x1ec..+0x214, +0x230..+0x2af,
the interaction records +0x2b0..+0x4bf, the frustum planes +0x4c0..+0x63f.

Verification (`ZOO_UBOCTX_DUMP=<file>`: the frame's copy 0 as built; compared with every captured copy, the copy word set
to its index): sample_kokiri_day all four copies (0x147810a00, 0x147820000, 0x147820e00, 0x147830000) equal byte for byte,
87 / 87 built words. sample_dekutree (one copy) and sample_hyrulefield_child (four copies): every built word equal but
cSubgroupsPerType: Deku +0x6a0.. 0x6a / 0xb0 / 0xca vs the game's 0x7b / 0xc1 / 0xc3 / 0xdd (Undergrowth4 +17 groups,
then type 6 +2); HF from +0x6b0 (type 5 +20, the forest type 9 +0x71 that the zoo does not count). This difference
predates the slice (the zoo counts its files' cells; the game counts `[arg0+0x338]`'s per-type counts).

**Numbers** (all / masked / within 8; `--validate` 0 errors; page faults 16 before and after every run):

| Sample | before | after | pixels changed (720p) |
|---|---|---|---|
| kokiri_day | 18.170 / 15.874 / 33.96% | unchanged | 50 (tie pixels) |
| dekutree | 8.968 / 8.395 / 49.19% | unchanged | 2 (tie pixels) |
| hyrulefield_child | 19.682 / 17.321 / 18.82% | 19.709 / 17.349 / 18.82% | 89042 |
| zoo_static (zoo_regions) | 6.4 / 5.4 | unchanged | 1 |

Hyrule Field's sky and far haze change with 0x64c = 3.5 (was 3) and 0x66c: the inputs are now the game's, and the frame
moves slightly away from the game's. The missing DrawPass 5 / 3 vfx (clouds, haze; fog.md 4) dominate there. Kokiri,
Deku and zoo_static pass their old goldens (the UboCtx words built equal the captured ones they replace).
Images: `work/zoo/out/envfog_<scene>.png` (before | after | game).

Goldens: old set in work/zoo/goldens_slice49; scene_hyrulefield_child re-recorded (the sky fog words), passed a second
run against it. The others are unchanged.

## Slice 50: the vfx loader (stage a of the fog pre-pass emitters)

The fog pre-pass's content is vfx emitters (fog.md 4, vfx.md 8). Stage (a) only: nothing new is drawn yet, so every
frame is unchanged.

- `zoo/render/vfx.{h,cpp}`: the Vfx3 effect file loader (a port of tools/dump/ptcl.py), FarmHash64, TinyMT, and the
  closed form of the one-particle Single_Smoke emitters (vfx.md 8). `byml.cpp` reads the binary nodes (0xA1 / 0xA2).
- `zoo --vfx-dump <Effect file>`: the loader's view of a file (no GPU). In scene mode the bancs' `EftLoc_*` actors go to
  `SceneDesc::effects` (scene.cpp), and main.cpp lists each with its file's DrawPass 3 / 5 / 22 emitter counts.
- Verified: render state and variation indices equal ptcl.py's for 1616 renderers (the 12 scene fog files and static);
  the closed form's random values equal the HF capture's blocks (HyruleCastle `Single_SmokeR_FrontR_08`, seed 403).
- The target mapping found while matching draws (vfx.md 8): HF rt 41 is the ReducePrePass (3 draws), rt 42 the DrawPass 5
  pair (164 draws), rt 44 the DrawPass 3 pair (36). fog.md 4's rt -> method mapping (inferred) reads rt 41 as method 5.

Runs: all four samples with --validate, 0 errors; kernel page faults 16 before and after. Goldens: copied to
work/zoo/goldens_slice50; all four pass unchanged (the tie mark on HF and Kokiri), none re-recorded. Numbers unchanged
from slice 49.

## Slice 51: which esets are drawn, the single-particle blocks (stage b, first half)

Nothing new is drawn: the GPU draw of the DrawPass 3 emitters is not done, so every frame is unchanged.

- `tools/dump/elink.py`: the ELink2 (XLNK) users, call tables and asset parameters (vfx.md 9).
- `vfx.{h,cpp}`: the eset channels (`VfxEset::find`; hashed without the eset name), `vfx_eset_bound`,
  `vfx_eset_in_view` (the gsys eset cull `f_82bf1020`), the record's RandomMomentum (0x81281db0), and
  `vfx_single_particle_blocks` (c14 / instance / record pool / live list).
- main.cpp scene mode prints each eset's cull result; `--vfx-blocks FILE [--vfx-time T]` writes the blocks and exits
  (no GPU). `work/handover/tools/vfx_blocks_cmp.py <run> FILE` compares them with the capture.
- Verified: the cull matches the HF drawlog (DeathMountain SubPrt culled; ZoraArea SubPrt, HyruleCastle, KokiriEntrance
  drawn) and Kokiri (MidFog_04 / 05 culled). Blocks: 29 HF emitters match but for 1-4 ulp rotation terms, the particle
  scale (open writer, vfx.md 9) and the c14 +0x1c0 stopgap.
- No GPU run: the render path is untouched (goldens and numbers as slice 50).


## Slice 56: the HF SubPrt draws write nothing in the game either (no render change)

**Question.** The 18 DrawPass 3 quad draws of HF (`Env_Hyrule_Fog_ZoraArea_SubPrt_00` 7 emitters,
`Env_Hyrule_Fog_HyruleCastle_SubPrt_00` 11) leave the fog pre-pass pair untouched in the zoo. Were they the missing
river spray / dust?

**Answer: no. In the captured frame they cover no pixel the game writes.** Checked on the capture's own data, not the zoo's:

- Inputs equal. The zoo's c14 / instance / record 0 equal the capture (vfx_blocks_cmp.py; only the time words differ by
  ~0.002). The zoo's c13 equals the capture's c13 word for word. The FS banks the draws read also match: Context (c12:
  +0x0..+0x2c, +0xc0..+0xc8, +0x128 / +0x12c, +3024 / +3028 / +3056), Env (c15 +1504..+1676) and c13 +0x20 / +0x24.
  The u7 +0x40..+0xb8 words come from the capture (the stopgap). The FS bank mapping comes from reflection
  (`ZOO_VFX_REFL=1`): ViewParam 13, CB3 7, Context 12, Env 15. The blocks were compared with
  `ZOO_VFX_CB_DUMP=<prefix>`.
- **Positions.** Each draw's VS (its own stage: 17 programs, each with its own VS) was run on the CPU with the capture's
  blockdump (c13, c14, s9 instance, s10 records, s15 live list = index 0). The four strip corners were then clipped
  against the frustum.
  - All 11 HyruleCastle SubPrt quads have w < 0 at every corner: they are behind the camera.
  - 6 of the 7 Zora quads lie fully left of the screen (x/w < -1), or are clipped away (Mid_40 crosses w = 0).
  - Zora `Single_SmokeC_Mid_50` (prog 70f268a5) keeps 137 px at x 0..11, y 219..243 of the 960x540 target.
- **The game's targets there.** The texdump has the game's pre-pass images: #4211 (id 5223, read as c2+0x30 by fog
  TYPE 3) and #4213 (id 5224). Both are exactly (0, 0, 0, 1) in that 137 px box. So the game's draw writes nothing
  either. **I**: the corner on screen is at uv v = 1.19, clamped to the texture's edge. The smoke there is about done
  by the alpha.
- The smoke the game does write into #4211 (x 77..885, y 197..411) comes from the indexed SmokeR mesh draws
  (HyruleCastle_00, KokiriEntrance), which the zoo already draws.
- **Where the river spray is.** It is DrawPass 5 (rt 42): vfx-sim.md 1's `Land_HrlField_ZoraRiverFar_A_01` /
  `Env_Hyrule_Fog_ZoraRiver_00` (107 of rt 42's 164 draws, ELink-created, continuous). Two parts are missing:
  - the zoo draws no DrawPass 5;
  - the zoo creates no ELink effects.

**Code.** Debug output only: `ZOO_VFX_REFL=1` (main.cpp: each vfx draw's reflected names and slots) and
`ZOO_VFX_CB_DUMP=<prefix>` (renderer.cpp: the pass's Context / Env as bound, to `<prefix>.ctx` / `.env`). Results:
HF golden 0 px differ, `--validate` 0 errors, page faults 16 before and after every run. Goldens unchanged (no backup
needed).

**Scratch method** (not kept). The VS was run with a one-lane interpreter of stagetool's .flat.c (the structured IR
with Phi by last visited block). The quads were clipped against the 6 planes in clip space, with the y-flipped viewport.

## Slice 55: exact checks (the foliage lists sorted, the analyses' float adds ordered; both ZOO-ONLY)

**Why.** The zoo's checks (the two frames of a scene against each other, the frame against its golden) were not
exact: slice 46 left the foliage tie pixels and their footprint out, and allowed one level anywhere when an analysis
ran. Slices 54 / 54b showed that this cannot be made exact as a mask. The user decided (2026-11-25) to make the
foliage order deterministic instead: "Sort foliage lists". Both passes below are **ZOO-ONLY**: the game has no such
pass, and its own frames vary in the same pixels from run to run. They exist so that the zoo can compare its frames
byte for byte. `ZOO_NO_LIST_SORT=1` and `ZOO_NO_ORDERED_ADDS=1` turn them off (debugging aids).

**1. The foliage list sort** (shaders/list_sort.comp, renderer.cpp `foliage_sort`, foliage.cpp `sort_specs` and the
builder's step 7).
- The problem: the game fills the lists its foliage draws read with atomic appends (a subgroup ballot, then one
  GlobalAtomicIAdd on the list's count). The append order changes from run to run. The colour programs test EQUAL
  against the prepass depth, so where two foliage fragments pass with different colours, the last one drawn shows.
- The pass sorts each list between its last writer and its readers by a key that is total and independent of the
  append order. The counts are never written. Every read and write is clamped to the list's capacity.
  - After the mesh compute groups, before the task prep: the lists below.
  - After the task steps: the task maps. The zoo's task-shader emulation (eden emit_spirv.h TASK_HEADER_*) places a
    task workgroup's mesh workgroups in the header's map with atomicAdd, so that order varies too. The map entries
    (task << 8 | index) are sorted by value, which gives task order (Vulkan's mesh primitive order).
  - The barriers: compute to compute between steps. The final compute to indirect / mesh / fragment barrier that was
    already there covers the draws.
- The network: a bitonic sort that sorts ascending only (a "flip" step at block size h, then "disperse" steps at
  distance d). A count that is not a power of two needs no padding: pairs past the count are skipped. Steps that fit a
  512-element block run in shared memory; longer steps run globally.
- The keys. The records carry no placement or cell index, so the key is the record content, compared word by word as
  u32. On kokiri and HF the records were checked to be distinct (no two equal keys) and the same multiset across runs.
  - **Records** (the list holds the records): the records are sorted through a permutation, gathered and copied back.
  - **Index** (the list holds indices into records): the indices are sorted by the records they name. An index past
    the records' capacity sorts after every record.
  - **Value** (task draw lists, task maps): by the value.
- The lists (offsets in the list's buffer; the IR stage keys are in foliage.cpp `sort_specs`):

  | List | Key | Count word | Entries / records | Stride (words) | Capacity |
  |---|---|---|---|---|---|
  | SsboMeshPlacement4, SsboMeshPlacement1 (turf) | Records | 3 | +0x10 | 12 | 0x21c00 |
  | FoliageSsboFlower | Records | 3 | +0x10 | 12 | 0x5000 |
  | SsboMeshPlacement_Stalk | Records | 3 (and word 12) | +0x50040 | 12 | 0xa000 |
  | Stalk cascade copies 1 / 2 | Index | 7 / 11 | +0x40 / +0x28040 into +0x50040 | 12 | 0xa000 |
  | SsboMeshPlacement_Leaf (colour) | Index | 3 | +0x97060 into +0x173060 | 16 | 0x37000 |
  | Leaf near | Index | 19 | +0x96060 | 16 | 0x400 |
  | Leaf cascade copies | Index | 7 / 11 / 15 | +0x60 / +0x32060 / +0x64060 | 16 | 0xc800 each |
  | MP_ShootLeaf_LowTree, MP_ShootBranch_LowTree, MP_ShootLeaf_Ornament | Records | 3 | +0x4b040 | 16 | 0x10000 / 0x1000 / 0x1400 |
  | Their _Shadow lists | Index | 7 / 11 / 15 | +0x40 / +0x19040 / +0x32040 into +0x4b040 | 16 | 0x6400 each |
  | The task kinds' draw lists (Moss, Stone) | Value | head word 0 (limit word 3) | +0x40 | 1 | list bytes |
  | Each task header's map, per kind and pass | Value | header word 0 (limit word 8) | the map at header words 4-5 | 1 | tasks x threads |

  Only lists whose buffer exists and is drawn are sorted: dekutree sorts 7, kokiri and HF 30.
- The stalk's parent word. Stalk record word 1 is the index of its parent stalk in the same records (IR
  d38b0d52a94ab5a8: v101 = word 1, read when below the count, the parent at +0x50040 + v101 x 0x30). Word 1 is left
  out of the key and then remapped through the inverse permutation. The stalk cascade index arrays are remapped
  the same way, then sorted.
- A limit to say honestly: the game's appends keep a subgroup's entries together. A content order may therefore be an
  order the game never produces. For the frames that does not matter: any fixed order is one of the orders at a tie,
  and the game's order varies anyway.

**2. The analyses' float adds** (translate.cpp `order_float_adds`, shaders/slot_sum.comp, renderer.cpp `slot_sum`).
- With the lists sorted, the frames still varied in a few last bits on some runs. bloom/fog_probe.bin and scene.bin
  differed by a few bytes. The cause: sky_analyze (one 32x32 workgroup, 32 subgroups) and cube_map_probe_analyze
  (4x4x6 workgroups of 16x16, 768 subgroups) each sum within a subgroup and then add into gsys_user1 (+0x30..+0x6c,
  +0x80..+0x8c) with float atomic adds. The GPU adds the subgroups' sums in the order they arrive, and float addition
  does not associate.
- The fix, a translate_compute option (`ordered_adds`): every StorageAtomicAddF32 of the program goes to its subgroup's
  own 0x100-byte slot. The slot is (linear workgroup x subgroups a workgroup + linear local index / 32). The slots are
  bound in place of the adds' storage binding and zeroed by the arena. slot_sum.comp then adds the slots into the
  record in slot order, one thread a word, leaving out slots no subgroup wrote (all bits 0).
- The translation refuses (an error, not a fallback) when:
  - the adds use a dynamic binding or two bindings;
  - their binding is touched in any other way;
  - the program adds floats through global memory or in pairs.
- sky_analyze has 12 adds and 32 slots; cube_map_probe_analyze has 4 adds and 8 slots a workgroup (768 slots).
- The sums now differ from any one GPU order in their last bits. Every run gives the same bits.

**What was removed** (54b's leftovers, made obsolete by the sort):
- `set_tie_patch` and `tie_max_count`, the per-k footprint check frames, and `ZOO_TIE_PATCH_REPEAT`;
- the tie pixels / footprint mask in the checks, and the one-level allowance;
- `half_to_float`, which was unused.

The tie mark itself (slice 46) is kept as an opt-in diagnostic: `--tie-mark` writes `<out>/scene_NAME_ties.png` and
prints the tie pixel count. It is not part of the checks, and the zoo-vs-game tools do not use it. `--no-tie-mark` is
gone. Frames are byte-identical with and without `--tie-mark`. Tie pixels: dekutree 36, kokiri 223, HF 287.

**The checks are exact**: "the two frames: N pixels differ", and the golden must match in every byte.

**Determinism.** With the vfx on, each sample was run 3 times (the first with `--validate`: 0 errors). Every run
had 0 pixels different between the two frames, and every sample gave one hash across its runs. Page faults stayed at
16.

| Sample | Hash |
|---|---|
| zoo_static | 7dd51b45ee1768d7 |
| kokiri_day | 91ef64ada69e4ae3 |
| dekutree | 20d0c6c04d211380 |
| hyrulefield_child | 9df4b134603fb10d |

Controls:
- `ZOO_NO_LIST_SORT=1` on HF: the two frames differ by 1001 and 892 pixels in two runs, with different hashes.
- `ZOO_NO_ORDERED_ADDS=1`: the analyze bits vary on some runs (seen earlier as 498a14ec... vs c404783b... on
  zoo_static).

**Goldens re-recorded** (old set work/zoo/goldens_slice55). Why each changed:
- zoo_static: 2 pixels by one level. The analyses' sums are now in slot order.
- dekutree: 1 pixel by 9. It is a tie pixel (`--tie-mark`), now in the sorted order.
- kokiri_day: 480032 pixels (60168 by > 8). This is the slice 54 vfx DrawPass 3 draw (the Kokiri ground mist),
  recorded for the first time. With `ZOO_NO_VFX=1`, 2806 pixels differ from the old golden:
  - 2709 by one level (the analyses);
  - of the 97 by more, 81 are within 8 px of a tie pixel (the foliage order and its bloom footprint).
- hyrulefield_child: 19705 pixels (1800 by > 8). This is the vfx draw: one blob left of centre (around x 250, y 440)
  and a sparse halo. With `ZOO_NO_VFX=1`, 671 pixels differ: 251 by more than one, 238 of those within 8 px of a tie
  pixel.
- The 11 model goldens still pass unchanged.

**Against the game** (all / masked / within 8; before = the slice 53 goldens, which have no vfx draw):

| Sample | Before | After |
|---|---|---|
| kokiri_day | 18.0 / 15.8 / 33.7% | 17.1 / 15.1 / 34.1% |
| dekutree | 9.0 / 8.4 / 49.2% | unchanged |
| hyrulefield_child | 18.8 / 16.2 / 19.0% | unchanged at this precision |
| zoo_static | 6.4 / 5.4 / 72.4% | unchanged |

work/zoo/out/vfxfog_<scene>.png show zoo before | zoo after | game.
- Kokiri: the vfx adds ground-mist puffs around the signpost and the path, where the game has its mist. The game's
  mist is brighter and spreads further right.
- HF: the only change is a faint puff over the far left. The game's visible vfx are missing: the river spray right of
  the bridge, and the dust and haze over the field to the right. These are the Zora SubPrt draws that write no pixels
  (vfx.md 10, the next item).

## Slice 54: the DrawPass 3 vfx draw (drawn end to end; not yet deterministic, goldens not re-recorded)

The 29 HF single-particle emitters (and 26 in kokiri_day) are now drawn into the fog pre-pass pair (fog_pre_[0..1], 960x540
RGBA16F), after the pair's clear in `record_fog` and before the TYPE 2 composite, which samples the pair.

- **Draw list order (traced).** `f_8027ce80` (0x8027cef4..0x8027cf30) builds a 16-byte entry {eset, key, 0} for each eset
  with eset+0x18 == 1, eset+0x1a bit 0 clear, (eset+0x30 & a3) and (eset+0x38 & a2) nonzero, and f_81271130(eset) == -1.
  The key is dot(eset+0xa0 .xyz, c13+0x60..0x68) + c13+0x6c + [eset+0x50] (SortingOffset; 0 when null) + eset+0x28,
  then min(key, 0) (`fcsel ... gt`). If a0+0x930 is set, a callback computes the key. `f_8027ce10` sorts it ascending
  (std::sort `f_812afcc0`; not stable), and `f_8027cdc0` resets the list. The builder is called from draw_method_dispatch
  0x8027cc74 / 0x8027cca8, with x4 = {c13 (sp+0x20), info}. Within an eset the emitters are drawn in array order (matches
  the capture). Implemented as key = min(SortingOffset, 0), with the position term taken as 0 and eset+0x28 as 0. (I:
  eset+0xa0 as the eset translation would order HF as HC main, Desert, Zora, Kokiri, HC SubPrt, which contradicts the
  capture's HC main, Desert, Zora SubPrt, HC SubPrt, Kokiri.) The tie order is a **STOPGAP**: equal keys keep the capture's
  rt 44 eset order, because the game's list (creation) order is not modelled. Writer: the eset group lists a0+0x20 / +0x38.
- **c13 NnVfx3ViewParam (built per f_8027d040 / f_8027cde0).** It is built from the camera block and matches the HF
  capture's u13 to float rounding at every offset up to 0x200. +0x1c0 is the inverse view's rotation (the capture's
  +0x1c0 equals +0x100's 3x3). Two parts are not exact:
  - +0x30 = 1.57 is a **STOPGAP**; its writer, [[sys+0x1030]+0x22d0], is not traced.
  - +0x200 (the util_hash64_block hash) is 0.

  `ZOO_VFX_C13=1` prints the block.
- **Sampler state (traced, vfx_particle_renderer_res_init).** The channels are "<sampler name past 'NnVfx3Sampler'>/WrapTypeU/V/W" and
  "/FilterType". Wrap uses the table 0x03020001 >> 8v (record +0x10..+0x12). Filter 0 gives 0x2a (linear, mip linear),
  1 gives 0x15 (point). The record defaults come from f_812bd1d0. `rd.sampler` holds them, and `--vfx-dump` prints them.
- **Blocks bound by reflection name** (`bnsh_reflection`, bfsha.cpp):
  - NnVfx3ViewParam = c13, NnVfx3EmitterInstanceNativeChannel = c14, Context = the camera block at half size, Env = c4.
  - NnVfx3CustomShaderConstantBuffer3 = u7, a **STOPGAP**: 0x200 bytes captured from HF (`vfx_stopgap.h`); writer not
    traced (bound through f_801a2530's slot names).
  - Storage: EmitterInstanceChannel / ParticleChannel / ParticleContext.
  - System samplers:
    - the 3D samplers 0..2 = set A;
    - cSkyInScatter = the sky LUT;
    - DepthBufferTexture = the half depth;
    - CustomShaderTexture11 = the water depth;
    - cGSysCubeEnvMap = the probe cube.
- **Meshes:** the mesh record's +0x08 points at the pooled GUID string (the loader had read +0x00, which is empty, so no mesh
  was found). Indexed draws use a triangle list. SubPrt draws are 4 vertices with no attributes, drawn as a strip (I).
- **Render state:** blend SRC_ALPHA / ONE_MINUS_SRC_ALPHA on both attachments (capture eq0 6/7/0); alpha ONE /
  ONE_MINUS_SRC_ALPHA (I). Depth test per ZTest, against the half depth, LEQUAL (I), no write. Cull per surface (0 none,
  1 back, 2 front).
- Checks: 29 draws on HF, in the order HC main x10, Zora SubPrt x7, HC SubPrt x11, Kokiri x1 (Desert's 7 skipped:
  not single-particle; the game has 36). `--validate` gives 0 errors, and GPU page faults are 16 before and after.
- **What the pair shows on HF:** only the Kokiri entrance draw writes pixels: 991 half-res pixels at x 78..167,
  y 205..232, peak 0.16. HC main and HC SubPrt write nothing, which is expected: HC is behind the camera, whose view
  direction is +z. **Zora SubPrt also writes nothing,** even with cull and the depth test off (`ZOO_VFX_DBG=cd`,
  `ZOO_VFX_ONLY=ZoraArea`). The game's left-hand haze over the hills is in Zora's direction, so this is the next thing to
  trace: the SubPrt vertex shader's quad, or its particle / time inputs. The game's right-hand haze by the ranch is
  Desert's, which is still skipped.
- **Not deterministic yet:** HF intermittently reports "the two frames differ" (tens of pixels > 8, in the left-horizon
  region the vfx writes). kokiri_day's hash changes from run to run but stays within the golden tolerance against itself.
  Without the vfx (`ZOO_NO_VFX=1`), HF matches its golden. Two fixes ruled out the obvious causes without
  curing it: a vmaFlushAllocation of the mesh buffer, and a pre-draw memory barrier (ALL_COMMANDS writes to vertex and
  fragment reads). For that reason **the goldens were not re-recorded**. goldens_slice54 holds the old set, unchanged.
- **Slice 54b: what the nondeterminism is.** The cause is the foliage draw-order ties (slice 46). The vfx draw is not
  the cause.
  - The pair (fog_pre_after) is byte-identical across runs (three `--dump-bloom` runs, Kokiri draw only).
  - `ZOO_TIE_PATCH_REPEAT=1` re-renders the least-colour tie-patched check frame. That frame is identical to the first
    one in every run (0 bytes off by more than one), with all 29 draws on.
  - The 1-3 "over" pixels in the failing runs, e.g. (272, 374), (388, 401) and (175, 413), sit 1-7 px from tie pixels.
    (388, 401) also fails the golden with `ZOO_NO_VFX=1`, so the problem exists without the vfx; the vfx only adds a few
    more such pixels in its blob.
  - The cause is that the footprint comes from per-channel MIN and MAX patch colours. Those colours are not the colours
    the fragments actually produce, and the later passes (SMAA's edge thresholds, the bloom levels) do not respond
    monotonically to them. So a real fragment colour can reach pixels that neither patch reaches.
  - The fix belongs in the tie mark, not the vfx: patch with the actual fragment colours, i.e. replay the tape once in
    each order with blending off so that the last fragment wins. Better still, make the foliage order deterministic.
  - Ruled out along the way:
    - sync validation (the same 14 hazards with and without the vfx, none on the pair);
    - short blocks (none of the vfx banks is short);
    - the mesh indices (in range);
    - the textures (blacking all of the draw's textures still varies).
- **Slice 54b, second part: the footprint from real fragment colours. Built, but not exact; HF still fails.**
  - What changed:
    - The check frames no longer patch with the MIN / MAX colours.
    - `set_tie_patch(k)` replays the foliage tape onto the mark's depth + stencil with blending off. The stencil is
      cleared to 0, tested k >= stencil, and incremented when the depth also passes. That leaves the k-th passing
      fragment's colour (or the last one's, where the pixel has fewer), so every patch colour is a real fragment's.
    - The tie pixels are then copied into colour_ before the opaque pass; colour_ gained TRANSFER_DST for this.
    - main.cpp renders one check frame per k = 0 .. `tie_max_count()` - 1 (2 for kokiri and dekutree, 3 for HF). The
      footprint is every pixel where some check frame differs from the k = 0 frame.
  - Results, 3 runs each with the vfx on:
    - kokiri: the two frames pass every time (0 over).
    - HF: still fails every time, with 3, 8 and 10 pixels over (worst 63 levels). That is worse than the MIN / MAX
      footprint's 0-3 over.
    - dekutree and zoo_static: ok, with `--validate` at 0 errors.
  - Excluded pixels, MIN / MAX (slice 46 table) to now:
    - kokiri: 0.210% to 0.084-0.249%;
    - HF: 0.080% to 0.064-0.069%;
    - dekutree: 0.003% to 0.003%.
  - Why it is not exact: the tape order is itself the nondeterministic order. The instance lists inside each indirect draw
    are appended with atomics. So "the k-th fragment" picks a different combination of fragments across the tie pixels
    in each run, and the footprint varies from run to run (kokiri 1519 to 4936 pixels). A real frame can show any
    combination. The passes after the colour pass are not linear in the tie pixels (SMAA's edge thresholds, the bloom's
    threshold), so a union of K whole-frame patches does not cover every combination. Showing equivalence fails for that
    reason.
  - Exact options, not done:
    - one check frame per tie pixel per fragment (287 x 3 frames on HF: far too many);
    - group tie pixels whose reach (SMAA's and the bloom's footprints) cannot overlap, and vary one group member at a
      time;
    - give the replay a deterministic fragment order (e.g. sort each pixel's passing colours), so that k means the same
      fragment in every run. The combinations problem remains.
  - The goldens were not re-recorded, since HF is not consistent. `ZOO_TIE_PATCH_REPEAT=1` now repeats the k = 0
    frame.
- Numbers (all / masked / within 8), slice 53 to now: HF 18.8 / 16.2 / 19.0% to 18.8 / 16.2 / 19.0%; kokiri
  18.0 / 15.8 / 33.7% to 17.1 / 15.1 / 34.1%; dekutree 9.0 / 8.4 / 49.2% unchanged; zoo_static unchanged (golden ok).
  Visible (work/zoo/out/vfxfog_<scene>.png, before | after | game): kokiri gets soft mist patches between the trees in
  the middle distance, where the game has haze. HF barely changes: a faint haze at the far left of the horizon.
- Debug switches: `ZOO_NO_VFX=1` skips the draw; `ZOO_VFX_ONLY=<substring>` limits it to matching draws;
  `ZOO_VFX_DBG=c|d` turns off cull or the depth test. `--dump-bloom` writes bloom/fog_pre_before.bin / fog_pre_after.bin
  (read_post 10 / 11) and prints "vfx drawn N".

## Slice 53: the vfx draw groundwork; the fog composite's sampler swap fixed

The DrawPass 3 vfx are still not drawn: the pair stays (0, 0, 0, 1). Groundwork read and checked (vfx.md 9, "The GPU draw"):

- `bfsha.cpp`: `bnsh_variation_stages` (a PtclBin's bare BNSH -> a variation's stages) and `bnsh_vertex_inputs` (the
  reflection's vertex inputs and locations). `VfxFile::draw_stages`, `VfxFile::mesh` (the static mesh: indices and
  float streams). `--vfx-dump` prints each variation's vs / fs code keys; HF FrontR_08 matches the capture's codes.
- Traced: the c13 NnVfx3ViewParam writer (`draw_method_dispatch` 0x8027c9e0 -> `f_8027d040`, `f_8027cde0`), the slots
  and render state of variation 1, the pair's sampled depth (the half depth).
- **Fixed (renderer.cpp, the TYPE 2 composite):** location 4 is cWaterVolumeMask (the water merge, or the WaterVolume
  dummy) and 5 is cSkyInScatter (the sky LUT, or BlackOpaque without the sky). The zoo had the sky LUT at 4 and Black
  at 5, so the scatter fog read black. Source: the variation's reflection (post-chain.md 3) and the HF capture
  (c2+0x40 = id5193 the 480x270 water merge, c2+0x48 = id726 the sky LUT).
- Numbers (all / masked / within 8): HF 19.7 / 17.3 / 18.8% -> 18.8 / 16.2 / 19.0%; kokiri 18.2 / 15.9 / 34.0% ->
  18.0 / 15.8 / 33.7%; dekutree 9.0 / 8.4 / 49.2% and zoo_static unchanged (goldens pass). Visible: HF's distant
  mountains and the horizon get the blue aerial haze the game has; kokiri barely changes.
- Goldens: hyrulefield_child 3e23495f16b21089, kokiri_day f69f98eefa16a6e4 re-recorded; old set goldens_slice53.
  `--validate` 0 errors in all four; GPU page faults 16 before and after. Images: work/zoo/out/vfxfog_<scene>.png
  (before | after | game).

## Slice 52: the single-particle blocks exact (stage b, first half done)

Nothing new is drawn: the GPU draw of the DrawPass 3 emitters is still not done, so every frame is unchanged.

- `vfx.cpp`: `game_sincos` / `game_local` (the game's SIMD sin / cos polynomial and the local matrix term by term,
  `vfx_emitter_calc` 0x8125f8a0..0x8125fad8), the world product as the stream write's fma chain (0x81260d5c..),
  `eset_set_matrix` (the eset matrix setter `f_8012ba70`: column lengths at eset +0x2b0 = c14 +0x140, normalised
  columns at eset +0x270 = c14 +0x80, with `arm_frsqrte`), and the particle scale (`f_81291250`,
  `VfxSingleParticle::particle_scale`). Section 9 of vfx.md has the addresses.
- Verified: `vfx_blocks_cmp.py sample_hyrulefield_child`: 29 emitters matched, **0 with differences** (slice 51: 29).
- Stopgap: c14 +0x1c0 stays the captured value; its writer is now known (`f_832c4c40`, the wind object's direction x
  speed into [sys+0xea0]).
- No GPU run: the render path is untouched (goldens and numbers as slice 51; no goldens_slice52 copy was needed).

## Slice 57: the volume fog's real inputs (fog.md 7a / 7b / 7c, R6)

- **SceneContext word by word** (`BlankScene::volume_fog`, scene_inputs.cpp), from `volume_fog_update` 0x80491580:
  the view / projection / inverses and last frame's copy, +0x180 max(start, 0.01) / end / the clock / the z power,
  +0x190 the light colour x scale, +0x1a0 the normalized sun travel, +0x1ac the last z power, +0x1b0 values 0x13..0x16,
  +0x1c0 the area count, +0x1c4 the frame, +0x1d0 / +0x1e0 the height map words (foliage.cpp `volume_fog_height_map`),
  +0x1f0 the wind, +0x200 the res scale, +0x210 the global record (`volume_fog_record_pack` = f_803b1910, the sets by
  `volume_fog_set_pack` = f_803b1a20), +0x5e0 the area records.
- **Area fogs** (palette.cpp `volume_fog_area`): the banc VolumeFogArea actors (scene.cpp, by Presence, not `keep`),
  their VolumeFogAreaParam chain, f_80df8100's box (R = Rz (Ry Rx) in float, x the scale per column, mtx34_inverse =
  f_8035d5a0), f_80df8aa0's set fill; sorted as 0x80491788 (P60 descending, then tx, ty, tz), at most 32.
- **The clock, frame, wind and z power** are the sample's (games/oot/zoo/samples/*.toml `[volume_fog]`, written by
  sample_from_run.py from the blockdump). STOPGAP: Σdt and Σdt·speed·dir need the run's frame history.
- **The fog volumes as view slots** (water.md 6a): the froxel chain now runs before the colour pass (M27a before M31),
  and every draw binds set A for gsys_gbuffer_emission / gsys_depth_shadow_half / gsys_user3 (slots 11 / 2 / 27).
  HF: 192 draws read them. Slot 28 (user4) has no Model-stage reader.
- **Noise generator 2** (fog.md 7c): agl_technique_proc.sharcb noise_gradient variation 4 (VS 4bb0450e, FS
  03342c9e; the selector is checked at 0x8065397c: index = 2 x the RENDER_TYPE stride 2 + 0, the array at +0x20 holds
  variations 1..), drawn once after load into 64 R8 layers ((z + 0.5) / 64, coord_scale 2, 4.4 / 0.8), then copied
  into the 64³ volume. No texdump of id850 exists in the runs, so the noise is not checked against the game.
- **ProbeReference** stays the stand-in (labelled; light-probes.md).

**Against the blockdumps** (the 882 u slot 2 block, 0x3a00 bytes):
- Equal in all three samples: the matrices, the height map, the wind, the res scale, the global record. The area
  records are equal in Kokiri and the Deku Tree; HF has 9 of 19x0x1a0 words off by 1-3 ulp (tiny rotation terms; the
  actor matrix's maker is not read).
- +0x1c8 history: the game 1, the zoo 0 (the zoo's single frame, no history).
- +0x190 light: Kokiri 1 ulp (the same words as the env's +0x50, which shares the difference); HF 0.8% (EV' versus EV).
- +0x1a0 HF's sun direction: ~3e-6 off (the sample's travel).
- +0x3b0 the 5 water sets: zeros. Their source (spu 0x804960e4..) is not traced, and no froxel in these samples reads them.

**Numbers** (all / masked / within 8): HF 18.8 / 16.2 / 19.0% -> 18.8 / 16.2 / 18.9%; kokiri 17.1 / 15.1 / 34.1% ->
15.6 / 14.1 / 36.4%; dekutree 9.0 / 8.4 / 49.2% -> 8.6 / 7.6 / 54.0%. Images work/zoo/out/vfog_<scene>.png (before |
after | game): the Deku Tree and Kokiri get the haze the game has.
- Goldens re-recorded: hyrulefield_child, kokiri_day, dekutree, zoo_static (old set goldens_slice57). They changed
  because of the real SceneContext, the area fogs, the noise and the fog slots in the forward draws. Each sample's
  two frames give 0 differing pixels. `--validate` 0 errors; page faults 16 before and after.
