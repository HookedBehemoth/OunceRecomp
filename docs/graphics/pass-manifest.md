# Pass manifest: what each pass's programs expect bound

The native renderer keeps the game's shader binaries unchanged, so it must give every program the bytes it reads.
This page explains how the manifest is made and what the archives' own reflection covers. It also lists the blocks
whose layout still needs reverse engineering. The data is in `work/graphics/manifest/`, which is not in git:
`manifest.json` holds one frame, and `reflect/*.json` holds every shading model.

## Method

1. **Archive reflection** (`tools/dump/bfsha.py` `ShadingModel.reflection()`). Every BFSHA v9 shading model is read:
   `romfs/Shader/{Model,Foliage,TerrainGround,SceneMaterial}`, the ApplicationPackage SARC's four `.bfsha`, and
   `Layout2Shader/MergeShader`.
   - Each uniform block is 0x20 bytes: the uniform array, the member dictionary, the default data, then index, type,
     size and member count.
   - Each uniform is 0x10 bytes: an empty name, an index, `offset + 1` and the block index. The member names are the
     block dictionary's keys, in the same order.
   - Each program's location tables have one i32 per stage the model has, in NVN stage order. That is (vertex,
     fragment) for vertex models and (fragment, task, mesh) for the meshlet models. The column count matches the
     table pointer gaps in every model.
2. **Code scan** (`tools/dump/pass_manifest.py` `cbuf_usage`). Each stage binary is scanned for constant-buffer reads:
   LDC, ULDC, and the ALU RegCbuf/CbufReg forms. The decoding follows
   `third_party/eden/shader_recompiler/frontend/ampere`. For each bank, the scan records the end of the reads at
   constant offsets and whether any read is indexed. Stage keys are the renderer's code keys (FNV-1a over the control
   section, then the code). They come from the shader census seed when it exists, otherwise they are hashed. Both
   ways give the same keys for all 11,977 `Model/model` stages.
3. **Frame join.** A headless Kokiri Forest run gives one frame at 1920x1080:
   - `debug.pstats=<present>` gives every command with its list, its pass key and target, and its GPU timestamps
     (`pstats.csv`).
   - `debug.drawlog=<present>` gives, for each draw, the uniform-buffer slots, storage buffers and texture words it
     read.

   Commands are grouped by (list kind, list lr, pass, target) and ordered by GPU time. Each group is labelled with
   its [engine-frame](../../work/assets/native/engine-frame.md) pass from its target's shape, format and order. These
   labels are INFERRED. Programs are matched to archive programs by their stages' code keys.

**Conventions, checked against the draw log** (every case in the frame agreed, except 2 storage-buffer reads):

| Resource | Rule | Check |
|---|---|---|
| uniform block at location L | the stage's constant buffer **c(3+L)** | 989 of 989 slots the code reads are bound |
| sampler at location L | the texture handle word **c2 + 0x20 + 8L** | 1,055 of 1,055 texture words |
| storage buffer at location L | the driver bank's storage slot L | 399 bound; 2 Foliage `stone` task reads of s2 (64 B) are not in the table |

**The slot depends on the program, not on the block.** In vertex models c3..c7 hold context, shape, material,
environment and scene material, and the skeleton sits at VS c6 or c7. Other models pack the slots differently:

- Foliage mesh stages put `gsys_environment` at c4, `gsys_user0` at c3..c6 and `gsys_user2` at c5..c8.
- Terrain uses c6..c9 for `gsys_user0`/`gsys_user1`.
- The meshlet task stage has the skeleton at c5.

The renderer has to bind each block through the program's own location table.

## What reflection gives

| Archive kind | Block names | Block sizes | Member names + offsets | Member types | Sampler / storage names | BNSH reflection |
|---|---|---|---|---|---|---|
| Model (both models), TerrainGround, Foliage (14 models), package copies | yes | yes, except option and `_ex` blocks (0) | only `gsys_material` (129) and `gsys_scene_material` (40); `gsys_shader_option` has 243 names, no offsets | no (a size is the gap to the next member) | yes, with locations | none |
| SceneMaterial | yes | yes | its one `gsys_material` block (240 B, 40 members) | no | yes | none |
| MergeShader (UI) | yes | yes | `opt` (43 members with offsets) and `proceduralshapeshadow` (3) | no | yes | none |
| agl / gsys / Terrain-lib `.sharcb` (BAHS v11), particle BNSH | not parsed | - | - | - | - | - |

- The BNSH reflection record of every variation is 0x40 zero bytes: the stage tables were stripped.
- The material block carries its default data (976 B).

Constant-offset reads never pass the declared block size. Over all 25,565 archive programs, the end of every
constant-offset read is within the block's declared size. Two blocks are smaller than what the game binds:

- `gsys_environment` declares 1,824 B, but the game binds 16,960 B. Most fragment stages index it dynamically
  (14,636 of 18,654 `Model/model` programs).
- `gsys_skeleton` declares 48 B (one 3x4 matrix), but the game binds the 13,440 B palette. It is always indexed.

## Regenerate

```sh
work/venv/bin/python -I tools/dump/pass_manifest.py reflect work/dump/romfs          # 40 s; work/graphics/manifest/reflect/
ounce/target/release/ounce run oot --headless --exclusive --seconds 40 --name manifest \
  --set fs.overlay=$HOME/.local/share/ounce/oot/golden/kokiri_outdoor/overlay \
  --set debug.drawlog=1500 --set debug.pstats=1500
work/venv/bin/python -I tools/dump/pass_manifest.py join work/oot/runs/manifest     # manifest.json + Markdown summary
```

`manifest.json` has the following parts:

- `passes`: per group, the label, list, pass, target, command count and programs.
- `programs`: per program, its archive program, and per stage and slot the block name, type, declared size, member
  count, `read_end` (bytes read at constant offsets), `indexed`, and the writer from the
  [uniform-buffers notes](../../work/assets/native/uniform-buffers.md). It also lists samplers (name, location and
  handle word), storage buffers (name, location and bound sizes) and what the draw log showed bound.
- `slot_check`: the convention counts above.
- `reads_past_declared_size`

## One frame (Kokiri Forest bridge, present 1500)

The frame has 1,042 commands (89 of them dispatches) and 255 programs. 135 of the programs come from an archive, and
they make 760 of the commands. The other 120 have no archive reflection, so their slots are known only from the code
scan. In the table, "Archive blocks" are the blocks the archive programs use (`gsys_` dropped), and "Other slots" are
the slots the non-archive programs read.

| Pass (INFERRED) | Commands | Programs | Archive | Archive blocks | Other slots |
|---|---|---|---|---|---|
| 1 occlusion-test depth | 44 | 2 | 0 | - | c3 c4 |
| 2 GPU culling graphics / sky LUT; 3 1x1 depth | 3 | 2 | 0 | - | c3 c4 |
| 4 env cubemap prefilter | 21 | 4 | 0 | - | c3 c4 c7 c12-c16 |
| 4b cube-map capture (jobs, 128x128) | 184 | 25 | 25 | context, environment, material, scene_material, shape, skeleton, user0, user1 | - |
| task/mesh draws in jobs (no target recorded) | 26 | 13 | 13 | context, environment, material, scene_material, shape, skeleton, user0, user2 | - |
| 8/10 opaque (jobs) | 230 | 34 | 33 | context, environment, material, shape, skeleton, user0-3 | c13 c14 |
| 11 linear depth, 12 HalfNld(Max) | 2 | 2 | 0 | - | c3 |
| 13 quarter-res merge | 16 | 5 | 0 | - | c3-c6 |
| 14 sun shadow cascades (jobs) | 43 | 12 | 12 | context, environment, material, shape, skeleton, user0-3 | - |
| 15 local light shadow (+ colour) | 19 | 15 | 14 | context, environment, material, shape, skeleton | c3-c5 |
| 18 deferred lighting, 19 fog pre-pass depth | 2 | 2 | 0 | - | c3 c4 |
| 20 skin shading / blur | 10 | 8 | 4 | context, environment, material, scene_material, shape, skeleton | c3-c5 |
| 21 FogPrePass::HalfDepth | 3 | 1 | 1 | context, environment, material, shape | - |
| 22/24 ReducePrePass, FogPrePass water | 10 | 8 | 0 | - | c3-c5 c7 c12-c16 |
| 23 fluid volume depth | 1 | 1 | 0 | - | c3 |
| 26/30 transparent and scene layers (jobs) | 237 | 66 | 60 | context, environment, material, scene_material, shape, skeleton, user0-3 | c7 c12-c15 |
| 27/28, 29/31, 30 list draws (full and half res) | 18 | 17 | 0 | - | c3 c4 c7 c12-c15 |
| unmatched: 480x270 RGBA16F, 44 draws | 44 | 2 | 0 | - | c3 c4 |
| 32 bloom chain, 33 copy / AA | 17 | 6 | 0 | - | c3 c4 |
| 34 UI | 20 | 2 | 2 | opt, view, proceduralshapeshadow, UiMaterialFont, UiMaterial, CaptureEffectBlur | - |
| 35 final composite | 1 | 1 | 0 | - | c3 |
| compute (layer list, async lists) | 89 | 59 | 0 | - | c3-c7 |

Who writes each block today (from `WRITERS` in the tool, after the uniform-buffers notes):

- **context (c3):** the view block, written by `f_806dc520` and `f_80364ee0` after the draws record.
- **shape (c4):** the model pools or instanced draws (`f_806002e0`, `f_800715e0`, `f_800955a0`).
- **material (c5):** the model pools, from the bfres params over the defaults.
- **environment (c6):** filled by `f_808a3050` from the binder `f_8008fc00`.
- **scene_material (c7 FS):** the per-view block (`f_814f2c80`, `f_80680730`, `f_80075d40`).
- **skeleton:** the animation palette.
- **user0/user1:** the deformable / terrain blocks (`f_80435bc0`).
- **c12/c15:** the sky (`f_80102024`).
- **c13/c14:** vfx3.

## Layouts not recoverable from reflection (need RE)

- **Archive blocks with a size and no members:**
  - `gsys_context`: 13,552 B, bound as 13,568.
  - `gsys_shape`: 256.
  - `gsys_environment`: declares 1,824, bound as 16,960.
  - `gsys_skeleton`: 48 per bone.
  - `gsys_user0`: 1,792 in Foliage, 5,024 in Terrain.
  - `gsys_user1`: 320, or 16,384 in Foliage.
  - `gsys_user2`: 4,096 to 41,600 in Foliage.
  - `gsys_user3`: 6,144.
  - UI: `UiMaterial` 64, `CaptureEffectBlur` 256, `UiMaterialFont` 16, `view` 144.
- **Blocks of size 0:** `gsys_shape_ex` and `gsys_skeleton_ex` are declared but never read in this frame. The
  `gsys_shader_option` names have no offsets, and the block is not bound.
- **Every storage buffer:** names only. These include `gsys_view_proj_data` (9.5 MB bound), `gsys_env_obj_data`,
  `gsys_meshlets`, `gsys_user0`-`gsys_user7`, `UiMaterialBuffer` and `textCharacterParam`.
- **Every non-archive program (120 in this frame)** has no archive reflection: the post-process passes, sky, vfx3 and
  compute. The agl `.sharcb` (BAHS v11) files hold names (for example `cLocalExposure*`, `ContextUBO` and
  `ObjectUBO`), so a BAHS parser may recover them.
- **Member types** are missing everywhere, even for `gsys_material`.

## Bound size against bytes read

The draw log prints each uniform buffer's address but not its bound size, so this frame cannot test "bound smaller
than read" directly. `debug.uborange` logs at most 400 bindings, and in Kokiri the dynamically indexed ones fill that
limit (environment FS c6, skeleton VS c6, camera FS c3).

What is known:

- No archive program reads past its declared block at a constant offset.
- A short binding therefore means the game bound less than the declared block. Candidates are a bfres material
  smaller than the 976 B `gsys_material`, or a non-archive program.
- Program `cac5e39c810dd741` (688 B read, 128 bound) is not in this frame.

To list every short binding, the draw log's `u<stage>.<slot>=<address>` would also need the bound size. That is a
renderer change.
