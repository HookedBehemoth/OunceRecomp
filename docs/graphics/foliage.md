# Foliage: stopgap sources and open questions

The zoo runs the foliage pipeline for Moss, Turf, Stone, Undergrowth4, LowTree, Ornament and the forest: see
`hr/foliage.{h,cpp}` and `tools/dump/flnt.py`. This page keeps the sources behind the foliage STOPGAP tags,
the other missing parts and open questions.

Marks: C = read in the code, the stage IR or the bytes; I = inferred; U = unknown.

## STOPGAP(forest-params): the forest's 0x5400 block

The forest draws (`foliage_forest_draw` 0x82c01af0, implemented in `hr/foliage.cpp`) bind name 0xb = the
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

In game hr runs libs (`gsys::FoliageCullContext::UpdateCtxBlocks`, `libs/src/gsys/gsys_Foliage.cpp`) on the captured entry state (`hr/foliage_ctx_port.cpp`); the game's copies (0x20f00) are compared by `hr::port_check`. The zoo runs no foliage dispatch (they run only on the port's plan, from the game's state), so it draws no foliage. C for the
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

The moss mesh stage binds `gsys_user3` (0x1840) and `gsys_user5` (0x40, a pointer table). user5 is the probe pointer
table (bkprb / bkprcb data), which the zoo builds from the files.

The buffer bound as user3 is the gather list at `b+0x1b0`, where `b = [mgr+0x338]`. Both drawers bind it as name 4,
and `vegetation_mesh_placement` binds the same address as FoliageSsboGather (C). That name 4 is `gsys_user3` rests on
the 0x1840 size match alone (I).

- **CPU writer**: `actor_records_read_a` 0x82c1d750, which `cull_object_b_frame` calls once a frame (C). It only flips
  the list's current block and stores 0 to the first word of members 0, 2, 3 and 6..11, plus members 1 and 4 when the
  list's first byte is 1. The port is `hr/port/foliage/gather_list_reset`.
- **GPU writer**: the gather dispatches write the rest, so the game's user3 is not all zeros.
- **What `hr` does**: it binds zeros. To match, `hr` must run or supply the gather.

In the patched game, `games/oot/patches/cull_lists.c` replaces the engine's zero stores with its own resets. With
`debug.cullgpureset` off, those rows make the engine's stores. With it on, the resets run as GPU-order buffer clears on
`pass_vegetation_compute`'s command buffer. An in-process comparison therefore sees the shim's reset, not the engine's
stores.

## Other missing parts

- **Blade**: `foliage_blade_draw` 0x801a3d00 (vtable slot 0x84b41e00). Record and UboCtx copy as the
  leaf drawers (copy 0 outside the cascades; copy 1 / 2 for cascades 0 / 1; it returns in cascade 2, 0x801a3d88). It
  needs one of types 0..3 with a non-zero count, or the type 4 / 5 flags (0x801a3dec..0x801a3e58). Binds 0xa =
  mgr+0x250, 0xb = +0x1b8, 0xc = +0xa8, 7 = culling object a +0x110 (the blade list, `cull_list_blade_create`
  0x80c56f50), and draws `DrawMeshTasksIndirect` at 0x801a3f74 (record `[a+0x130] + idx × 0x90`, idx = `[a+0x120]`
  when < `[a+0x128]`). The `[g+0x2b0]` bits 14..16 branches (0x801a3ebc..) are not read. The blade list is not an
  Undergrowth8 list: only the leaf STEP 1 variations of FOLIAGE_TYPE 2 and 3 bind `SsboMeshPlacement_Blade` (C, the
  sharcb reflection). In `verify_hf_batch15` the draw is issued in the depth prepass (`9ff985a4` / `f8deb922`), the
  colour pass (`55e5c685` / `e3b7271c`) and cascades 0 and 1 (`aecefbb3` / `87cd1f63`), and its list holds no record,
  so it draws nothing there (C).
- **Undergrowth8 (type 5)**: see "Recipe: the Undergrowth8 groups" below.
- **The banc units** (`gUnitBancPlacements[0..1]`: the Land_ actors' leaves, "BancLeafMesh(LowTree|Ornament)"): built
  from the placed actors at load; layout and source not read. The zoo binds empty headers; types 0 / 1 have 0
  subgroups in all three captures.
- **Multi-layer height maps** (the Deku Tree): with `MultiLayeredMapHeight`, `scene_env_height_map_params` 0x8048ea60
  picks the first entry whose Z is below a height argument (`[obj+0x2a0]`, U), takes its X / Y as min.Y / max.Y, then
  adjusts min.Y by a player state (`f_8048e9a0`: 7 → entry 2's X, 4 → entry layer+1's X). The Deku capture has layer 1,
  Y 75..117. The zoo leaves turf out on such maps.

## Recipe: the Undergrowth8 groups

`vegetation_mesh_placement` 0x808833e0 runs the grid-leaf pair of dispatches twice: for Undergrowth4 (loop index
u = 0, grid type 4) and for Undergrowth8 (u = 1, grid type 5). The zoo runs only u = 0. Everything below is C from the
decompile and the sharcb reflection unless marked.

**Gates.** With g = `[g_84c9f2c8]`'s object and i the grid type's index (0 for Undergrowth4, 1 for Undergrowth8):

- the function runs when b`[g+0x141]` bit 0 is clear, `[g+0x2b0]` bit 2 is clear and `[[a0+0x338]+8]` bit 1 is set;
- group u runs when `[g+0x2b0]` bit 6 + u is clear (bit 7 for Undergrowth8), bit 12 is clear, and
  `[obj338 + i·0x130 + 0x880] == 1` (the type's flag word, see "Open questions").

**The two dispatches.** Program `foliage_mesh_leaf` (FoliageShader.sharcb), FOLIAGE_TYPE 1 for both u.

| | STEP 0 | STEP 1 |
|---|---|---|
| Game variation | 12 (ENABLE_VFOC 1), key `93be496778e568b5` | 40, key `6977fe01e8c8b426` |
| Without occlusion | 8 (ENABLE_VFOC 0), key `8cdd2e05de450b67` | the same |
| Uniform blocks | UboCtx (0) | UboCtx (0), Env (2) |
| Storage 0 | the type's draw list, `obj338 + i·0x130 + 0x980` | SsboNodeTree, the pool `mgr+0x18` |
| Storage 1 | SsboUnitPlacement, the type's header `obj338 + i·0x130 + 0x8b0` | the same header |
| Storage 2 | AglOcclusionDepthData (variation 12 only) | SsboMeshPlacement_Leaf, `l19+0x38` |
| Storage 3 | SsboMeshTemp, the list object `l19 + 0x70 + u·0x28` | SsboMeshPlacement_Stalk, `l19+0x148` |
| Storage 4 | SsboVegeBehaviour | SsboMeshPlacement_Flower, `l19+8` |
| Storage 5 | | SsboMeshPlacement_Gather, `obj338+0x1b0` |
| Storage 6 | | SsboMeshTemp, the same list object |
| Other | | UboShootLeafParam `mgr+0x130`; the textures of the type 0 STEP 1 group |
| Dispatch | indirect, on the draw list's record | indirect, on the SsboMeshTemp list |

Group u = 1 differs from the Undergrowth4 group the zoo runs only in the header, the draw list, and the SsboMeshTemp
list (a second temp list: the game's is 0xa0040 bytes). Both groups append to the same Leaf, Stalk, Flower and Gather
lists. In the chain, the two STEP 0 dispatches of u = 0 and u = 1 come after the type 0 STEP 0 leaf dispatch, and the
two STEP 1 dispatches after the type 0 STEP 1 leaf dispatch (the game's order in `verify_hf_batch15`, list 261432:
dn 5 = `93be4967`, dn 9 = `6977fe01`).

**Ownership.** Ours: the grid file (the placement header 0x147851940 points at the Undergrowth8 file), the draw
list, the temp list and both dispatches. Game: nothing new; wind, cut state and the player boxes reach these stages
through the blocks the Undergrowth4 group already binds.

**Size of the effect in Hyrule Field.** The Undergrowth8 draw list holds 47 subgroups in both the game and the zoo.
The game's temp list holds 3 records, and the game's Leaf list holds 3 more records than the zoo's (13144 against
13141; I: these are the Undergrowth8 leaves).

## Hyrule Field: what the zoo's foliage lacks

Compared: `work/oot/runs/verify_hf_batch15` against the zoo trace `work/zoo/pcc/trace8`. Game counts are the records
present in the dumped buffers (the list heads are reset before the dump), so they are upper bounds where a stale
tail exists. Zoo counts are the list heads.

- Foliage draws per pass (game / zoo): depth prepass 13 / 12, colour 13 / 12, cascade 0 8 / 7, cascade 1 8 / 7,
  cascade 2 5 / 5. The missing draw is the blade draw each time; it draws nothing in the game (above).
- Compute dispatches after the grass cut: 13 / 11. Missing: the two Undergrowth8 dispatches.
- Draw-list subgroups and mesh-list instances agree to within a few records (cull timing), except the impostor
  shadow lists: `ShootBranch_LowTree` 589 / 649, `ShootLeaf_LowTree` 1114 / 1076, Ornament 40 / 343 (cascade 2:
  25 / 328). The Ornament shadow draw list holds 42 subgroups in the game and 389 in the zoo. The rule that removes
  Ornament subgroups from the game's shadow record is not read (U); it is the next thing to trace in
  `cull_dispatch_lists`' shadow variation (`f0fed2bb`).

The crowns that are visibly missing on the spruce trees are not foliage-system draws: see the next section.

## Recipe: the spruce trees' crowns (model LOD)

The spruce trees (`Land_HrlField_Tree_A_01`, `Obj_Tree_A_01`, `Land_LakeHrl_Tree_B_02`) are ordinary model draws.
Each shape has 3 LOD meshes. The far crown is a billboard shape whose LOD 0 mesh is a degenerate stub, and the leaf
and trunk shapes' LOD 2 meshes are stubs:

| Shape (`Obj_Tree_A_01`) | LOD 0 | LOD 1 | LOD 2 |
|---|---|---|---|
| `Leaf_00` | 2364 | 2364 | 12 |
| `Trunk` | 5904 | 12 | 12 |
| `trunk_lod` | 12 | 2886 | 12 |
| `billboard_display` | 12 | 108 | 108 |

| Shape (`Land_HrlField_Tree_A_01`) | LOD 0 | LOD 1 | LOD 2 |
|---|---|---|---|
| `LeafEdit1` (two materials) | 1242, 858 | 1242, 858 | 3 |
| `BranchA_Lv1_024` | 5196 | 6 | 6 |
| `Trunk` | 6 | 5196 | 3 |
| `billboard22` | 6 | 87 | 87 |

(Index counts, C from the bfres.)

- **The game** draws every one of these trees at LOD 2 in `verify_hf_batch15` (C: the index counts in the drawlog are
  3, 6, 12, 87 and 108; the cull walk's rec+0x14 is 2 for all 20 `Land_HrlField_Tree_A_01` instances at view depth
  265..324, and the 9 `Obj_Tree_A_01` at 92..236 draw 12 / 12 / 12 / 108).
- **The zoo** runs the distance rule below for models with a sample row (`STOPGAP(lod-table)`,
  [zoo-inputs.md](zoo-inputs.md): the owner's words and Q+0x38, +0x3c, +0x84, bit 5), with T computed from files as "The
  writer of T+0 / T+4 / T+8" says and Q+0x40 / +0x44 / +0x48, the kind 3 and bits 22 / 24 from the placement and the
  bfres user data, and draws LOD 0 of every other model. At LOD 0 it draws the full leaf, branch and
  trunk meshes and the billboard's stub; the leaf material then fades the leaves out by distance (its prepass
  discards beyond the material's fade distances 55 / 32 and 65 / 34), which leaves trunks without crowns.

**The rule to implement** is the instance LOD choice, `f_836b82e0`(rec, P), called from step 9 of the per-view
instance cull (`docs/graphics/shadows.md`, "Recipe: the per-view instance cull"). P is built by
`cull_instances_view`: P+0 = T, the model's per-view LOD table `[model+0x40] + 0x100·view`; P+0x18 = `[model+0x88]`,
an owner object; P+0x28 = the minimum LOD; P+0x2c = n, the LOD count (b`[model+0x17]` when cull flag bit 5 is set,
else 1). C for these.

1. When rec+0x16 bit 0 is set, the LOD stays rec+0x14.
2. When `[rec+0]` does not point at rec+0x14, the LOD is min(b`[[rec+0]]`, n − 1) (a forced LOD).
3. **Owner null.** `gfx_system_init` sets b`[g_84ea2cd0]` = 1 unconditionally (0x831de518; every other reference is
   a load), so the size-table branch (largest k in 1..n with rec+0xc < f`[T+8+4k]`, 0x836b8680) is dead. With
   z = rec+0x10 (view z, negative in front) and V = P+0x30 = the cull view's +8 (−vd+0x54d4, `cull_view_setup`
   0x807cda2c; vd+0x54d4 = −1000 from `f_80eceee0` 0x80ecf298, no other writer found): when z + T+0 < V and n ≥ 2,
   f = (V − z − T+0)·T+8, and the LOD is n − 1 when f > 1, else trunc((n − 2)·f + 1) (0x836b8348..0x836b8714).
   Otherwise the minimum.
4. **Owner = the scene** (`[model+0x88]`; `cull_cpu_shapes` reads the same field at 0x8009e000). When its vfuncs 0 / 1
   are 0x831f48b0 / 0x831f4d80 (`g_84caa3e0` / `g_84caa3e8`), the rule below runs inline (0x836b841c..0x836b8c24);
   any other owner's vfunc 1 returns the LOD (0x836b8ae4). S is the scene, Q = `[[U+0x78]+0x18]` the model unit U's
   LOD parameter object (U from the instance: `[[[[I+0x18]+0x68]+8]]`, 0x836b8474..0x836b8540, after a
   resources-ready test; a failed test keeps the minimum). The start LOD m = P+0x28.
   1. n = 1, or S+0xe30 bit 3: m.
   2. (rec+8 & 0x21) == 0, or (P+0x24 & 6) != 0 with rec+8 bit 5 clear: n − 1.
   3. Q+0x87 (the kind) with S+0xe36: kind 0 and bit 5, kind 1 and bit 6, kind 2 and bit 7, kind 3 and bit 4: the
      LOD is n (0x836b8a5c).
   4. Q+0x3c == 1 and m ≤ Q+0x38: m = Q+0x38. Q+0x84 != −1: min(Q+0x84, n − 1).
   5. **Screen size** when kind != 3, S+0xe20 bit 22 and Q+0x48 ≥ 0 (0x836b8580..0x836b867c; `cull_cpu_shapes` has
      the same rule at 0x8009e1d8..0x8009e2a8). p = rec+0xc = −(C+0x1e0 · r) / v.z, FLT_MAX when v.z ≥ 0
      (`cull_instances_view` 0x8363c67c..0x8363c6a4), r the record's sphere radius (`[[P+0x10]+0xc]`):
      - p > 1: m. m ≥ n − 1: n − 1.
      - s = H · p / (K · S+0x1514), H = S+0x1510, or 1080 when Q+0x8a bit 7 (`lod_ignore_low_resolutions_for_handheld`);
        K = S+0x1518 + 4·kind when the kind is below 4 (unsigned), else S+0x1518.
      - For k from m while k < n − 1, T = Q+0x48 + 4·(k < 15 ? k : 0): the LOD is k when T < 0, or when T ≥ 1e-7
        (`g_83e61094`) and 2r / T < s. Past the last k, n − 1.
      - HF child at present 1500 (`mirror_draw_46`): S+0x1510 1080, +0x1514 1, +0x1518..+0x1524 5, 1.5, 1, −1.
   6. **Distance** otherwise (S+0xe36 bit 4: n). With D = T+0, E = T+8 (0x836b8734..0x836b8890):
      - g = 0.02·D − 1; c = 1 when g < 0, else 1 − min(g, 1);
      - v = z + D·((S+0xd90 · Q+0x40 − 1)·c + 1);
      - L = S+0xd8c; when Q+0x8b bit 0 and S+0xd88 != 0, L = F·(S+0xd84 + S+0xd8c + O)/S+0xd88 − (O + S+0xd84),
        F = ModelLodParam FovyScaleForNoraml (`f_831c2f60`), O = StaticOffset (`f_831c2e70`);
      - v > L: m;
      - n' = min(n, 5) − (Q+0x88 bit 22); W = Q+0x44 · ModelLodParam MaxLevelDistScale (+0x50) · (3 when n' > 3);
        x = E·(L − v); LOD = n' − 1 when W < x, else trunc(double(x·(n' − 2))/W + 1); then max(LOD, m);
      - when n ≥ 6, LOD 1..4 become n'' − 5, n'' − 3, n'' − 2, n'' − 1 with n'' = n − (Q+0x88 bit 22).
5. The result is raised to the minimum LOD and stored in rec+0x14. When it is ≥ b`[T+0x4c]`, the mask bits 5..8 (the
   cascades) are cleared (0x836b8378). The cascades use this same LOD (I: one rec+0x14 per instance and view).

**A model without an instance set** (an actor's, such as `Obj_Tree_A_01`) is not handled by `cull_instances_view`.
`cull_cpu_shapes` gives it a model-level record instead: rec+0x60 = v.z of its sphere `[model+0x60]` (the union of its
placed shape records) through the view's row 2, with the same fused multiply-adds (0x8009dec4..0x8009def0). The same
owner test and rule then run inline (0x8009e000.., `g_84caa3e8` / `g_84caa3e0` at 0x8009e058..0x8009e074). hr computes
that depth in `Renderer::render` from `GpuModel::placed_sphere`.

**The distance rule's operations** (C, 0x836b876c..0x836b8874): g = fma(D, 0.02f, −1) (0.02f is `g_83e610ec`);
c = 1 when g < 0, else 1 − (1 when g > 1, else g); v = fma(fma(c, fma(Q+0x40, S+0xd90, −1), 1), D, z); L − v and
E·(L − v) in single precision; x·(n' − 2) in single, converted to double, divided by double(W), plus 1.0, truncated
(`fcvtzs`); LOD = n' − 1 only when W < x (an unordered compare takes the truncated value). The step 4.6 remap for
n ≥ 6 is at 0x836b8b70..0x836b8c24. Step 5 is 0x836b8368: max(LOD, P+0x28) into rec+0x14 as a byte.

**The table T** (0x100 bytes per view at `[model+0x40]`): `f_80516f10` (from `model_unit_init`) writes T+0 = 0.25,
T+4 = 0.0625, T+8 = 16/3, T+0xc = 0.25, T+0x10 = 0.125, T+0x14 = 0.0625 and b T+0x4c = 16 (0x80516fcc..0x80517078).
**T is rewritten at run time** (`verify_hf_batch19`, `debug.modelwalk` `lodwalk` lines, view 0 at present 1500):

| Model | n | T+0 | T+4 | T+8 | T+0xc | T+0x10 | T+0x14 | b T+0x4c |
|---|---|---|---|---|---|---|---|---|
| `Land_HrlField_Tree_A_01` | 3 | 31.4285 | 1 | 0.0328639 | 0.25 | 0.125 | 0 | 16 |
| `Land_LakeHrl_Tree_B_02` | 3 | 30.7595 | 1 | 0.0336028 | 0.25 | 0.125 | 0 | 16 |
| `Land_Kokiri_OuterTree_A_01` | 9 | 29.0497 | 1 | 0.035651 | 0.25 | 0.125 | 0.0625 | 16 |

(6 significant digits: the walk prints `%g`.) **n** is the shapes' LOD mesh count (3 for the trees, 9 for
`Land_Kokiri_OuterTree_A_01`, C from the bfres; every shape of each model has the same count).

**The writer of T+0 / T+4 / T+8** is `f_80516d50`(M, U) (C). It runs at the end of `model_instance_setup` (0x8051505c)
and in `model_probe_point_update` for each unit after that function writes Q+0x40 / +0x44 (0x8050e008, 0x8050e4e8).
M is the model manager `[[g_84c9e740]+0x1e0]`, built by `f_80eed9f0` in `gfx_system_init` (0x831de5e8; vtable
0x84bab4b8, 0x2c0 bytes). Q = `[[U+0x78]+0x18]`.

1. Run only when (Q+0x88 & 0x20000001) == 1. Otherwise T keeps `f_80516f10`'s values.
2. Read the inputs:
   - r = Q+0x24, half the diagonal of the ActorInfo row's `ModelAabbMax` − `ModelAabbMin`;
   - R = Q+0x20, the row's `DisplayRadius`, or −1 when the actor record has no row.
   `model_unit_actor_info_flags` 0x80511c10..0x80511c58 writes both from the row at `[[U+0x78]+8]+0xc8`. The row
   parser `f_805cb760` stores `DisplayRadius` at +0xa8, `ModelAabbMax` at +0xbc and `ModelAabbMin` at +0xc8. Q+0x24 is
   left unwritten when the diagonal is 0.
3. When Q+0x88 bit 5 is clear (0x80516d8c..0x80516e1c), set k = b`[U+0x17]` − (Q+0x88 bit 22), then:

   | k | a | b |
   |---|---|---|
   | < 3 | 1 | M+0x17c |
   | 3 | M+0x180 | M+0x17c |
   | > 3 | M+0x180 · 0.3 | M+0x17c · 0.5. When M+0x184 == 1: · 0.2 if Q+0x94 == 1, · 0.35 if Q+0x94 == 2 |

   D = max(a · (r² · M+0x174 + M+0x16c · min(R, M+0x168)), r + b).
4. When Q+0x88 bit 5 is set (0x80516ecc..0x80516ef8): s = r + M+0x168, t = min(R, M+0x178), and
   D = s + M+0x170 · (t − s), or t · M+0x170 when t − s < 0.
5. Write Q+0x34 = D. In every view, write T+0 = D, T+4 = 1 and T+8 = 1 / (D − 1), or 1 when D == 1
   (0x80516e20..0x80516e94). Vfunc +0x2c8 of the model (`f_8366c900`) recomputes T+8 = 1 / (T+0 − T+4) per view.

The constructor's M values are M+0x168 = 500, +0x16c = 0.1, +0x170 = 0.1, +0x174 = 0.02, +0x178 = 2000,
+0x17c = 20, +0x180 = 0.6 and b+0x184 = 0 (`f_80eed9f0` 0x80eedb50..0x80eedb88; C). The only other writer found is
`f_832dafd0`, which sets b+0x184 from a bool. No float store to M+0x168..+0x180 was found elsewhere, so these values
hold (I). The batch19 values confirm them: with the ActorInfo rows (`ActorInfo.Product.111`), the rule reproduces
all three models' T+0 and T+8 to the printed digits.

| Model | r | R | k | Term a·(…) | r + b | D |
|---|---|---|---|---|---|---|
| `Land_HrlField_Tree_A_01` | 11.4285 | 400 | 3 | 25.57 | **31.4285** | 31.4285 |
| `Land_LakeHrl_Tree_B_02` | 7.95537 | 600 | 3 | **30.7595** | 27.955 | 30.7595 |
| `Land_Kokiri_OuterTree_A_01` | 19.0497 | 800 | 9 | 10.31 | **29.0497** | 29.0497 |

So T comes from files alone: the ActorInfo row of the model's actor, the bfres LOD count, and the unit flags. It does
not depend on the camera or on Q+0x40 / +0x44.

**The walked words.** For all three models, the owner `[model+0x88]` is one object with vtable `0x84babc00`, and the
job node's h+0xe is 0. The owner read as S: w+0xe20 = 0x458806 (bit 22 set), w+0xe30 = 0, b+0xe36 = 0,
f+0xd84..+0xd90 = 0, 0, −0, 1. Q: +0x38 = +0x3c = 0, +0x40 = 1, b+0x84 = 0xff (−1) for all three; +0x44 = 0.7 /
1 / 1; +0x48 = −1 / −1 / 0.302264; +0x87 (the kind) = 3 / 3 / 0; +0x88 = 0x1200801 / 0x1300801 / 0x380801 (bit 22
clear); +0x8b bit 0 = 1 / 1 / 0. `Obj_Tree_A_01` is in no render job list or population chain at that present.

**The trees.** All three tree models carry bfres user data `disable_deviation` 1 (Q+0x87 = 3) and
`lod_ignore_fovy_scale_timeline` 1 (C), so they take the distance rule. With S+0xd88 = 0, L = S+0xd8c = −0. For the
HF spruce (D = 31.4285, so c = 1 and v = z + D): LOD 0 when the view depth d < 31.43 m; otherwise x = E·(d − D),
LOD 1 up to x = 0.7 (d = 52.7 m), LOD 2 beyond. The capture's 20 + 14 trees at 265..382 m are LOD 2 (C), as are the
`disable_deviation` broadleaf trees at 115 and 179 m. The Kokiri outer tree (kind 0, Q+0x48 ≥ 0, S+0xe20 bit 22)
takes the screen-size rule instead.

**The owner's vtable.** In the image, `0x84babc00` holds `0x831f48b0` at +0 and `0x831f4d80` at +8. The GOT slots
`g_84caa3e0` / `g_84caa3e8`, which the test compares against at 0x836b83f4..0x836b8418, hold the same two addresses
(C, from the image). So the owner takes the inline rule (step 4), provided the build relocates the vtable and the GOT
alike (I).

Open: the mesh for LOD n (step 4.3); the S+0xe36 / +0xe30 bits' writers; the minimum LOD P+0x28 and P+0x24; the
writer and meaning of Q+0x88 bits 5 and 29 and Q+0x94 (none are set for the three models: bit 0 set, bits 5 and 29
clear).

**Ownership.** Ours (LOD choice, `docs/graphics/responsibility.md`). The owner object's words, when the owner path is
the one taken, are scene state to capture.

**The second input these draws lack: `gsys_user1`.** The leaf and billboard prepass programs sample system texture
slot 25 (`gsys_user1`, a 3D texture) in their discard test; 177 draws in the capture sample it. The zoo binds its
black neutral. The game binds noise generator 1's texture (64×64×64; C: `view_system_slots_env_write` 0x803503c0
writes slot 25 from holder entry 1 when ctx+0xa bit 1 is clear; `texdata_noise_generators` 0x809eb4a0 makes entry 1
the cellular generator, `texdata_noise_cellular_ctor` 0x80cff070). To generate it:

- the texture: `noise_tex3d_create`(gen, agl format 1 = R8_UNORM, 64, 64, 64), as generator 2's (vtable +0x60 =
  0x809e6050);
- the render: vtable +0x70 = 0x80653810: the agl technique entry after `noise_gradient`'s (`[..+0x6f8]`; the archive
  program `noise_cellular`, variation 0 = IS_RENDER_CUBEMAP 0, VS `4bb0450e0636233b` / FS `25364b9625b6b3b7`; I for
  the name, from the entry order and the block name), one 16-byte block `CellularNoiseParam` whose word 0 is
  f`[gen+0x288]` = 1.0 (the constructor's value), then `noise_render_common` 0x80653a60, the per-slice loop the zoo
  already runs for generator 2;
- the coord scale (gen+0x238..+0x240) is (3, 3, 3) (`texdata_noise_generators`).

The game samples a BC4 copy of it (image 581 in the capture: 64×64×64, sampler wrap repeat on all axes), so values
differ from the R8 render by the compression error. Slot 12 is generator 0's texture (the caustics generator) by
the same function.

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
