# Foliage: stand-ins and open questions

How foliage works is in [gsys: foliage](../../libs/docs/gsys-foliage.md). hr runs the game's programs in
`hr/foliage.{h,cpp}`; `tools/dump/flnt.py` reads the files. This page keeps the sources of the stand-ins, what is
missing, and open questions.

Marks: C = read in the code, the shader IR or the bytes; I = inferred; U = unknown.

## STOPGAP(forest-params): the forest's 0x5400 block

`foliage_forest_draw` 0x82c01af0 (`hr/foliage.cpp`) binds block `[[g_84e42540]+0x120]+0x4f8` as name 0xb (mesh u6, FS
u8). The mesh stage reads 80-byte records by the forest type, (record word 1 >> 8) & 63; the second word scales the
random byte. Its writer is in libs: `VegetationManager::UpdateTexSetParams`, from the list at `[mgr+0xbd8]` (I:
ResForestList). hr does not run it yet and binds a capture's block, so without a capture no forest is drawn. Open: the
colour fragment (`aee23868f3be9186`), the task stage's rules after the planes (UboCtx +0x4c0..), vertices per instance,
the shape block's file (0x1477e0100; I: the `Model/Foliage` carrier), and if ResFoliageScene `IsEnableForest` (P+0x8a)
gates it.

## STOPGAP(foliage-ctx): UboCtx words

`gsys::FoliageCullContext::UpdateCtxBlocks` writes them, from the captured entry state (`hr/foliage_ctx_port.cpp`;
compared by `hr::port_check`). The zoo has no such state, so it draws no foliage. Not known where these come from:

- +0x60 (debug flags; 0xd00a in Kokiri), +0xa0 (`f_803a8c20`), +0xa4 (`[g_84c9e180]` byte +0x16), +0xc0..+0x12c (arg0
  +0x348..: the player point and boxes), +0x138.. (the files' Turf and Stone parameters), the stack values behind +0xb8,
  +0xbc, +0x158, +0x1c8, +0x1ec.
- +0x70..+0x8c: the wind object's 8 words `[[[g_84c9e898]]+0x578]`+0x12bc.
- The LOD object's defaults (135, 40, 30, 35, 40, 60, 10, 45 at 0x80587ed4); docked or handheld (`LodSetting_hh`).
- Interaction list arg0+0x3d0 (slot +0x3c8) under mutex +0x3a8: its record layout.
- **The plane margin.** The captured `cFrustums[0]` sides are a little wider than the view's, the far plane nearer. They
  come from the view's planes at `arg1+0x230` (writer U).

## STOPGAP(foliage-blocks): parameter blocks not derived

Taken from a capture: UboShootLeafParam (0x4880), UboShootBranchParam (0x1800), the leaf `gsys_user2` (0xa280) and
`gsys_user1` (0x4000), the flower block (0x6000), the moss parameters (0x4800) and the node pool's ImpostorInfo slots.
libs has the packers (`VegetationManager::UpdateShootBranchParams`, `UpdateShootLeafParams`, `UpdateFlowerParams`,
`UpdateTexSetParams`); the order of the calls is `vegetation_shoot_param_pack` 0x80cb14e0. Still not in libs: the
default-leaf, stone, turf and moss packers ([list](../../libs/docs/gsys-foliage.md#still-engine-code)). The blocks:
ShootLeaf 0x80 bytes of id offsets + 0x120 × 0x40; the 0xa280 block 0x80 + 0x120 × 0x90; heads (0, 203, 264).

- The ShootLeaf, ShootBranch and flower blocks are equal in Kokiri, Deku and HF; the 0xa280 block differs in 388 bytes,
  the pool in about 1,570.
- **Moss** (0x4800): 0x20-byte records per `ResMossList` entry: +0 u32 (0, 1, 0, 0, 6, 0), +4 u32 3, +8 layers (9, 10,
  11). Record +0 bit 0 culls, bit 2 drops the odd thread; +4 must be non-zero (I beyond that).
- **ImpostorInfo** (slots 384..488): Ornament from 384, then LowTreeShootLeaf, LowTreeShootBranch (headers {2, 0, n,
  layers}; 36 / 200, 64 / 396, 63 / 378), rearranged; built around 0x82c2cc88. Slots 0..383 are derived: i =
  ResNodeTreeShootLeaf member, 256 + j = ResNodeTreeShootBranch member, in pack order.

## STOPGAP(moss-user3): the moss mesh stage's storage

It binds `gsys_user3` (0x1840) and `gsys_user5` (0x40). user5 is the probe pointer table, built from files. user3 is the
gather list at `b+0x1b0`, `b = [mgr+0x338]`: both drawers bind it as name 4 and `vegetation_mesh_placement` binds it as
FoliageSsboGather (C); that name 4 is user3 rests on the size 0x1840 (I). The CPU only resets it (`actor_records_read_a`
0x82c1d750, libs `FoliageGatherList`); the gather dispatches fill it. hr binds zeros. In a patched run, `cull_lists.c`
replaces the resets.

## Other missing parts

- **Blade:** `foliage_blade_draw` 0x801a3d00 (vtable 0x84b41e00), draws `DrawMeshTasksIndirect` at 0x801a3f74; needs one
  of types 0..3 or the flags of 4 / 5. The list is empty in HF (`verify_hf_batch15`): its draws do nothing there. It is
  not an Undergrowth8 list; only the leaf STEP 1 variations of FOLIAGE_TYPE 2 and 3 bind `SsboMeshPlacement_Blade`.
  Programs: prepass `9ff985a4` / `f8deb922`, colour `55e5c685` / `e3b7271c`, cascades 0, 1 `aecefbb3` / `87cd1f63`.
- **The banc units** (`gUnitBancPlacements[0..1]`, the leaves of Land_ actors): built at load; source not read. hr binds
  empty headers; types 0 / 1 have 0 groups in all three captures.
- **Multi-layer height maps** (Deku Tree): `gsys::CalcHeightMapLayerWords` is the rule. The zoo leaves turf out there
  (layer 1, Y 75..117 in the capture).
- **Undergrowth8:** in HF the game's list holds 47 groups and 3 leaves more (13144 against 13141); hr does not run it.
  Programs and binds: `DispatchMeshPlacement`; the zoo's `STEP 0` variation is 8, the game's 12 (occlusion on); STEP 1
  is 40.

**HF against the zoo** (`verify_hf_batch15`, zoo trace `trace8`): draws per pass 13 / 12 (blade), 8 / 7, 8 / 7, 5 / 5;
dispatches after the grass cut 13 / 11; lists agree to a few records, except the impostor shadow lists:
ShootBranch_LowTree 589 / 649, ShootLeaf_LowTree 1114 / 1076, Ornament 40 / 343. The Ornament shadow rule is not read
(`cull_dispatch_lists`' shadow variation `f0fed2bb`).

## Recipe: the spruce trees' crowns (model LOD)

The trees are ordinary model draws (`Land_HrlField_Tree_A_01`, `Obj_Tree_A_01`, `Land_LakeHrl_Tree_B_02`). Index counts
(C):

| `Obj_Tree_A_01` | LOD 0 | 1 | 2 | | `Land_HrlField_Tree_A_01` | LOD 0 | 1 | 2 |
|---|---|---|---|---|---|---|---|---|
| `Leaf_00` | 2364 | 2364 | 12 | | `LeafEdit1` (two materials) | 1242, 858 | same | 3 |
| `Trunk` | 5904 | 12 | 12 | | `BranchA_Lv1_024` | 5196 | 6 | 6 |
| `trunk_lod` | 12 | 2886 | 12 | | `Trunk` | 6 | 5196 | 3 |
| `billboard_display` | 12 | 108 | 108 | | `billboard22` | 6 | 87 | 87 |

The game draws all of them at LOD 2 in `verify_hf_batch15` (depth 92..382 m). The zoo runs the LOD rule for models with
a sample row (`STOPGAP(lod-table)`, [zoo-inputs.md](zoo-inputs.md)) and draws LOD 0 of the rest; then the leaf
material's fade hides the leaves and the trunks have no crowns.

The rule is `gsys::EvalSceneLodRule` (`f_836b82e0`); words and checks are in [gsys:
models](../../libs/docs/gsys-models.md). The trees carry `disable_deviation` 1 and `lod_ignore_fovy_scale_timeline` 1,
so they take the distance rule. The Kokiri outer tree takes the screen-size rule.

**The writer of T+0 / T+4 / T+8:** `gsys::WriteModelLodTables`; checked (n = LOD count):

| Model | n | r | R | T+0 | T+8 | Q+0x44, +0x48, +0x87, +0x88 |
|---|---|---|---|---|---|---|
| `Land_HrlField_Tree_A_01` | 3 | 11.4285 | 400 | 31.4285 | 0.0328639 | 0.7, −1, 3, 0x1200801 |
| `Land_LakeHrl_Tree_B_02` | 3 | 7.95537 | 600 | 30.7595 | 0.0336028 | 1, −1, 3, 0x1300801 |
| `Land_Kokiri_OuterTree_A_01` | 9 | 19.0497 | 800 | 29.0497 | 0.035651 | 1, 0.302264, 0, 0x380801 |

T+4 is 1; r half the box's diagonal, R the DisplayRadius. The walked owner S (vtable 0x84babc00): w+0xe20 0x458806,
w+0xe30 0, b+0xe36 0, +0xd84.. 0, 0, −0, 1. A model without an instance set gets a record of its own (`cull_cpu_shapes`
0x8009dec4).

**The second input:** the leaf prepass samples slot 25 (`gsys_user1`, 3D): 177 draws. The game binds the cellular noise,
`gsys::CellularNoiseTexture`, 64³ R8 as a BC4 copy (image 581, wrap repeat), coordinate scale 3. The zoo binds black.
Slot 12 is generator 0 (caustics).

## Open questions

- Writers of the per-kind flag and count words (obj338 +0x880 / +0x88c + i·0x130): `cull_gpu_object_b_create`,
  `f_80a31220`, `vegetation_res_lists_load`.
- The Turf and Stone packing; the Turf default record `{1, 0, 0xff, 701.25, colours 1}`.
- The grid files' records past the position bytes; the unit records; the game's GPU counts (the captured heads read
  zero).
- `foliage_scene_param_fields_visit_b` 0x82c0a5b0: its pass. The LOD's start level and Q words: [gsys:
  models](../../libs/docs/gsys-models.md).
- Moss triangles of equal depth from different cells differ run to run in the game too (C, the IR: the cell order
  follows atomics).
