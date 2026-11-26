# Foliage: stopgap sources and open questions

The zoo runs the foliage pipeline for Moss, Turf, Stone, Undergrowth4, LowTree, Ornament and the forest: see
`zoo/render/foliage.{h,cpp}` and `tools/dump/flnt.py`. This page keeps the sources behind the foliage STOPGAP tags,
the other missing parts and open questions.

Marks: C = read in the code, the stage IR or the bytes; I = inferred; U = unknown.

## STOPGAP(forest-params): the forest's 0x5400 block

The forest draws (`foliage_forest_draw` 0x82c01af0, implemented in `zoo/render/foliage.cpp`) bind name 0xb = the
0x5400 texture-param block `[[g_84e42540]+0x120]+0x4f8` (mesh u6, FS u8). The mesh stage indexes its 80-byte records
by the forest type, (record word 1 >> 8) & 63 (c6 [type × 80] and [type × 80 + 8]; the second scales the per-instance
random byte) (C, mesh IR).

Its writer is `vegetation_tex_param_block_pack` 0x80cb3c40 (mgr +0x4f8): member 0, 0x40 records of 0x50 from the list
`[mgr+0xbd8]`; member 1, up to 0x80 records of 0x80 from `f_80cae3f0` (not read) (C for the shape, I for the source
ResForestList). The zoo binds the block from the same map's capture, so the forest is not drawn without one. To close
it, read the packer and the list's source, then build the block from the files.

### Other open forest work

- The colour fragment's IR (`aee23868f3be9186`).
- The task stage's LOD and cull rules beyond the frustum planes (UboCtx +0x4c0..).
- How many vertices an instance emits.
- The forest file's shape / material blocks (captured 0x1477e0100 / 0x1477e0600): which file they are built from
  (I: the `Model/Foliage` carrier, as for the other kinds).
- Whether ResFoliageScene `IsEnableForest` (P+0x8a) gates the forest (U).

## STOPGAP(foliage-ctx): UboCtx words not derived

`vegetation_ctx_update` writes every member through the ubo object's member table, once per copy i < `[arg1+0x480]`
(copies of 0x88 bytes at `[arg1+0x488]`; loop 0x80588540..0x80589f90). Read it with `re asm` when tracing a register:
the `re fn` listing hides some reloads (for example `ldr x25, [sp, #0x150]` at 0x80587eb0). arg0 = the culling
context, arg1 = the view, arg2 = flags.

The zoo takes these words from a capture (`zoo/captured.h` `load_captured_foliage`), or zeros without one. C for the
loads and stores; U for the marked sources:

| UboCtx | Value | Source to trace |
|---|---|---|
| +0x60 `cDebugFlag` | `[sp+0xe8]` = w26 \| w24 << 18 (0x805884a0); 0xd00a in Kokiri | the bits |
| +0x64 / +0x68 | frame count `[arg0+0x2a40]`, step rate `[arg0+0x2a3c]` | runtime counters |
| +0x70..+0x8c `cFoliageWindParam[2]` | 8 words `[[[g_84c9e898]]+0x578] + 0x12bc..+0x12d8` (the wind object; zeros when absent) | the wind object |
| +0x90 | 1 / (m × 2.1445 / `[x29−0xb8]`) (0x80588cbc..0x80588ce8); m = max(`[arg1+0x38]`, 0.2454) | `[x29−0xb8]`, the view's +0x34 / +0x38 |
| +0x94 | 1 / (m × 2.1445 / `g_84d611ec`) | |
| +0xa0 | `[f_803a8c20(..)]` (0x80588364) | `f_803a8c20` |
| +0xa4 | 1.0 when the `[g_84c9e180]` entry has byte +0x16 == 1 (0x80588b04..0x80588b90) | the table |
| +0xb0, +0xb8, +0xbc | `[arg1+0x34]`; × `[sp+0x94]` / `[sp+0x90]` (constants chosen at 0x80588530) | |
| +0xc0..+0x12c | `[arg0+0x348..+0x380]`: a point and boxes near the player; w = 0.001851 × `[arg0+0x11c]` × m, 100, 1 / (…), 22 (30 when the flag at 0x8058847c is set) | arg0 +0x348..+0x3a0's writer |
| +0x138..+0x14c, +0x1d0, +0x1d4, +0x228, +0x22c | `[[arg0+0x338]+0xc20..+0xc34]`, +0xd50, +0xd54, +0xe90, +0xe94 (the Turf and Stone files' params) | the copy from the files |
| +0x158, +0x1c8, +0x1ec | `[sp+0xfc]`, `[sp+0x104]`, `[sp+0x100]` | the stack slots |
| +0x15c, +0x1c0, +0x1c4 | m × 0.0037, m × 0.01479, m × 0.005556 | m |
| +0x160..+0x168 | `[arg1+0x28..+0x30]` (the view direction) | the view's writer |
| +0x178..+0x19c, +0x1d8, +0x1f0..+0x1fc | `f_82c24d30` / `f_82c24cc0(arg1)` (scale, bias) pairs of x29−0xc8, x29−0xbc, `g_84d611f4`, the LOD object +0x48 / +0x4c, `g_84d611dc`; `f_82c24cc0(g_84d611e8)`; `f_82c1f8c0(arg0+0x2a48, [sp+0x100])` | the three functions |
| +0x1a0..+0x1bc | `[arg0+0x384]` (8 B), +0x38c, +0x39c², +0x390 (8 B), +0x398, 0 | as +0xc0 |
| +0x1e0..+0x1e8 | `[arg1+0x3dc..+0x3e4]` (the sun direction) | the view's writer |
| +0x200..+0x214 | the LOD object (defaults 135, 40, 30, 35, 40, 60, 10, 45 stored at 0x80587ed4..) fields +0x44, +0x40, +0x38, max(+0x3c, +0x40 + 0.01), +0x50, +0x54 | the LOD object; docked against handheld (`LodSetting_hh`) |
| +0x230..+0x2af | `arg1+0x3ec..+0x468` (0x805893a0..0x80589490; I: projection-like matrices) | |
| +0x2b0..+0x4bf | the double-buffered interaction list at arg0+0x3d0 (slot `[arg0+0x3c8]`, 0x800 bytes each) under the mutex arg0+0x3a8 (0x80589494..0x80589760) | the record layout |
| +0x330..+0x33c | w27, the record count w24, flags w28, 0 (0x80589cb4..0x80589cc0) | |
| +0x4c0..+0x63f `cFrustums` | the view's planes `arg1+0x230..+0x280`; cascades from `arg1+0x2bc` (memcpy 0x120 at 0x80588854) | the planes' writer |

**The plane margin.** Without a capture the zoo builds `cFrustums[0]` from the view-projection rows. The captured
sides are a little wider and the far plane nearer. The margin comes from the view's planes at `arg1+0x230` (writer U).

## STOPGAP(foliage-blocks): parameter blocks not derived

The zoo takes these blocks from a capture: UboShootLeafParam (0x4880, draw list u2), UboShootBranchParam (0x1800, u3),
the leaf `gsys_user2` 0xa280 and `gsys_user1` 0x4000 blocks, the flower 0x6000 block, the moss params (0x4800), and
the node pool's ImpostorInfo slots.

The packing chain (C for the calls and heads, U for the record packing):

1. `vegetation_shoot_param_pack` 0x80cb14e0 calls `f_80cabe50` (ShootBranch: 0x30-byte records in the 0x1800 block at
   mgr+0xa8), then the three leaf packers:
   - `vegetation_undergrowth_leaf_params` 0x80cb56e0: ShootLeaf ids 0..202 (`[mgr+0x240]` = 0, `[mgr+0x244]` =
     `[mgr+0x888]`);
   - `vegetation_default4leaf_params` 0x80cb4c40: ids 203..263 (`[mgr+0x248]` = `[mgr+0x244]` + `[mgr+0xae0]`);
   - `vegetation_default8leaf_params` 0x80cb4350: ids 264..276.
2. It writes `[mgr+0x240 / 0x244 / 0x248]` (0, 203, 264 in every capture) into the heads of UboShootLeafParam
   (mgr+0x130: a 0x80 id-offset table, then 0x120 × 0x40) and of the 0xa280 block (mgr+0x1b8: 0x80 + 0x120 × 0x90).
3. It flushes them and mgr+0x250 (the 0x4000 block: 0x80-byte records from the texture set mgr+0x6a0, `f_80cae3f0`).
4. It calls the flower (`f_80caf250`, mgr+0x2d8, set +0x8e0), stone (`f_80cb0340`), `f_80cadc10`, turf (`f_80cb0c40`)
   and `f_80cb3c40` packers.
5. `vegetation_shoot_param_register` 0x80cb5d30 (4,368 instructions) packs each leaf record: a 0x40-byte param and a
   0x90-byte record from the ResShootLeaf handle and its ShapeParamExtra (the 0xa00 map, keyed by the u32 at
   set+0x18[i]). Its ldadds are handle refcounts, not an id counter.

All ids are clamped to 0x11f by the packers. UboShootLeafParam's records hold, by the reflection: node_tree_id, flags,
u8 size / bone / leaf params (ResShootLeafUndergrowth NumBone, NumLeaf, ScaleMin / Max), leaf_root_ofs, flower_wind, a
bounding sphere. UboShootBranchParam's 0x20-byte records: node_tree_id, flag, root_scale, size / bone u8 params, a
bounding sphere.

The captured ShootLeaf, ShootBranch and 0x6000 blocks are byte-identical across Kokiri, Deku and Hyrule Field; the
0xa280 block differs in 388 bytes and the pool in about 1,570 bytes.

- **Moss params** (0x4800): 0x20-byte records per `ResMossList` entry: +0 u32 (0, 1, 0, 0, 6, 0), +4 u32 3 (texture
  count), +8 u8[] layers in the Moss texture array (Default 9, 10, 11). I beyond that. In the mesh stage, record +0
  bit 0 culls the type, bit 2 drops the odd thread; +4 non-zero draws.
- **The node pool's ImpostorInfo region** (slots 384..488): Ornament from 384, then LowTreeShootLeaf,
  LowTreeShootBranch (headers {2, 0, n, layers}, n × 0x100 names; 36 / 200, 64 / 396, 63 / 378), rearranged. The
  builder is in `vegetation_res_lists_load` around 0x82c2cc88..0x82c2cf50; not decoded. The node-tree slots 0..383 are
  derived (slot i = ResNodeTreeShootLeaf member i, 256 + j = ResNodeTreeShootBranch member j, in Pack/Foliage.pack
  order).

## STOPGAP(moss-user3): the moss mesh stage's storage

The moss mesh stage binds `gsys_user3` (0x1840) and `gsys_user5` (0x40, a pointer table). Its atomics into `gsys_user3`
are statistics whose results are unused (I). The 0x1840 size matches FoliageSsboGather's in the draws' bindings (I). The zoo binds zeros for user3. user5 is the probe pointer table (bkprb /
bkprcb data), which the zoo builds from the files.

## Other missing parts

- **Blade (Undergrowth8)**: `foliage_blade_draw` 0x801a3d00 (vtable slot 0x84b41e00). Record and UboCtx copy as the
  leaf drawers (copy 0 outside the cascades; copy 1 / 2 for cascades 0 / 1; it returns in cascade 2, 0x801a3d88). It
  needs one of types 0..3 with a non-zero count, or the type 4 / 5 flags (0x801a3dec..0x801a3e58). Binds 0xa =
  mgr+0x250, 0xb = +0x1b8, 0xc = +0xa8, 7 = culling object a +0x110 (the blade list, `cull_list_blade_create`
  0x80c56f50), and draws `DrawMeshTasksIndirect` at 0x801a3f74 (record `[a+0x130] + idx × 0x90`, idx = `[a+0x120]`
  when < `[a+0x128]`). The `[g+0x2b0]` bits 14..16 branches (0x801a3ebc..) are not read; nor is the Undergrowth8 mesh
  compute.
- **The banc units** (`gUnitBancPlacements[0..1]`: the Land_ actors' leaves, "BancLeafMesh(LowTree|Ornament)"): built
  from the placed actors at load; layout and source not read. The zoo binds empty headers; types 0 / 1 have 0
  subgroups in all three captures.
- **Multi-layer height maps** (the Deku Tree): with `MultiLayeredMapHeight`, `scene_env_height_map_params` 0x8048ea60
  picks the first entry whose Z is below a height argument (`[obj+0x2a0]`, U), takes its X / Y as min.Y / max.Y, then
  adjusts min.Y by a player state (`f_8048e9a0`: 7 → entry 2's X, 4 → entry layer+1's X). The Deku capture has layer 1,
  Y 75..117. The zoo leaves turf out on such maps.

## Open questions

- The writer of the per-type flag / count words (obj338 +0x880 + i·0x130 / +0x88c + i·0x130 for types 4..9). Stores
  are in `cull_gpu_object_b_create`, `f_80a31220` (resets) and `vegetation_res_lists_load` (not read).
- The Turf and Stone params' packing functions (the zoo builds them from the files by the captured layout); the Turf
  default record `{1, 0, 0xff, 701.25, colours 1}` that fills records past the list.
- Record semantics of the grid files beyond the position bytes, and the unit record layout (the GPU parses them).
- The game's instance counts: the captures hold the buffers at record time, so the GPU outputs read as zero. A capture
  that reads the heads back after the compute list would give counts to match.
- `vegetation_grid_draw_list_dispatch` 0x82c22820: a second draw-list dispatch (occlusion "GridDrawList"), from
  `cull_pass_calls_a` and `cull_pass_vegetation`. The zoo does not run it; its role is not read.
- `foliage_scene_param_fields_visit_b` 0x82c0a5b0: a second visitor over the ResFoliageScene names
  (IsEnableUndergrowth4 .. TurfFarPow); which pass it serves (copy or compare) is not read.
- The draw list's cell order follows the subgroups' atomic order, so moss triangles at equal depth from different cells
  resolve differently run to run, in the game too (C, the IR).
