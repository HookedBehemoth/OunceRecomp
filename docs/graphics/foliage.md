# Foliage: placement files, the GPU vegetation pipeline and the Foliage shading models

Grass, moss, undergrowth plants, pebbles, flowers, the leaf crowns of the forest trees and the bushes, and their far
impostors are not models. They are a **foliage scene**: per-map placement files that the game uploads to GPU memory as
they are, a chain of compute programs from `FoliageShader.sharcb` that culls and expands them each frame, and indirect
mesh-shader draws with the `Foliage` BFSHA. This page specifies the files, the buffers, the dispatch chain and the draws,
so that the zoo can run the game's own programs on the game's own files.

Evidence marks: **C** = confirmed (byte-exact against a capture, or read in code / shader IR); **I** = inferred.
Captures: `work/oot/runs/sample_kokiri_day` (main), `sample_dekutree`, `sample_hyrulefield_child`,
`sample_kakariko_child` (draw sets). Tools: `tools/dump/flnt.py` (new), `tools/dump/sharcb.py` (stage reflection),
`work/handover/tools/stagetool.cpp` (stage -> C), `drawseq.py`, `blk.py`.

## 1. Summary

1. **Files.** Per map `Foliage/ResFoliageScene/<banc>.game__foliage__ResFoliageScene.bgyml` (switches, LOD distances,
   turf density) and up to six placement files `Foliage/Placement/Scene/<folder>/<banc>.<scene>.<Kind>.flnt.zs`
   (`Kind` = Moss, Turf, Stone, Undergrowth4, Undergrowth8; plus `<banc>.LowTree.flnt` and `<banc>.Ornament.flnt`). The
   path is formatted by `foliage_placement_file_load` (0x80388c00, "Foliage/Placement/%s/%s.%s.%s.flnt"), called six
   times from `cull_scene_blocks_init` (C). Placement is **precomputed**: there is no CPU random scatter; every grass
   tuft and fern is a record in a file.
2. **Upload as is (C).** Each placement file sits verbatim in GPU memory; a 64-byte buffer holds its 64-bit GPU address
   (`{addr_lo, addr_hi, 0...}`). The compute programs read the file header, the cell table and the records through that
   pointer (`foliage_mesh_turf` reads `n` at `+4` and the offset table at `+0x20 + 4n`). The zoo uploads the files and
   writes the pointers; it does not need to decode the records.
3. **Shapes.** The plants are node trees (`Foliage/NodeTreeShootLeaf|NodeTreeShootBranch/<name>.foliage.flnt`, and
   `Foliage/ImpostorInfo/*.flnt`), also copied byte for byte into one pool (SsboNodeTree; C: `Land_Kokiri_Plant_B_01`
   at pool +0x29a40). Their parameters (`ResShootLeaf`, `ResShootBranch`, `ResShapeParamExtra_*`, `ResTurf`, `ResMoss`,
   `ResStone`, `ResFlower`, ...) are packed into uniform blocks (section 5).
4. **Per frame (C, drawlog).** One compute list: `foliage_draw_list_unified` (169 groups) culls cells / units into
   per-kind draw lists, then 11 indirect `foliage_mesh_*` dispatches expand them into instance buffers, each with a
   0x40-byte header that is the next indirect argument. Then indirect **mesh** draws (and task+mesh for Moss and Stone)
   in three passes: depth prepass, shadow cascades, the material pass.
5. **The Foliage shading models.** 14 models in `Shader/Foliage...bfsha`, 4 programs each, one per
   `gsys_assign_type` (C): 0 `material`, 1 `zonly` (shadow), 2 `zprepass`, 3 `visualize`. No vertex stage. The 14
   `Model/Foliage.Foliage*.bfres` files the zoo census counts as "unsupported shading model" are **material carriers**:
   one dummy 36-index cube shape each, whose material (samplers, params, render infos) the foliage draws use. They are
   never drawn as models.

## 2. The scene description

`ResFoliageScene/<banc>` (BYML; `$parent`-free in the samples), KokiriForest_Child:

| key | value | use (C = seen in a block) |
|---|---|---|
| IsEnableMoss / Turf / Stone / Undergrowth4 | true | which placement kinds load (DefaultBase also has Undergrowth8) |
| DisableBlade, DisableTurfShdw, FixedProjShdwCull, HandheldAggressive, MossBoost | | I: switches (blade = the Undergrowth8/blade programs, drawn in Hyrule Field) |
| TurfDensity | 150 | C: UboCtx +0x134 |
| TurfMinBlades | 16 | I |
| LeafShadowMargin / Ex | 0.5 / 4.5 | C: 4.5 at UboCtx +0x1cc |
| LodSetting_hh {Dist_LowTree 50, Dist_LowTreeShadow 10, Dist_LowTreeShootLeaf 15, Dist_Undergrowth0 20, Dist_Undergrowth1 40, Range_LowTree01 5, Range_LowTree12 15} | | I: the `_hh` set is handheld; the docked defaults are in code (UboCtx +0x1f0.. holds 6, 0.12, 0, 40, 35, 30, 135, 40, 10, 45, 0.5, 0.1) |

Lists that index the per-kind parameter records: `ResTurfList/Default` (14 ResTurf), `ResMossList/Default` (10 ResMoss),
`ResStoneList`, `ResForestList`, `ResShootLeafUndergrowthList/Default4Leaf|Default8Leaf`. Texture arrays:
`ResTexArray/{Turf, Moss, Stone, Flower, ShootLeaf, Forest}` list `ResTexName` entries; the GPU arrays are prepared
store textures named `Foliage_<Kind>_Alb|Nrm|Rgh` (C, texdump entries: `Foliage_Turf_Alb` 64x128x4 = the 4 Turf
ResTexArray names; `Foliage_Moss_Alb` 128x128x27; `Foliage_Stone_*` 128x128x9; `Foliage_Flower_*` 256x256x42;
`Foliage_ShootLeaf_*` 128x128x88; impostors `Foliage_LowTree_Impostor_*` 128x128x378,
`Foliage_LowTreeShootLeaf_Impostor_*` 128x128x396, `Foliage_ShootLeaf_Impostor_*` 128x128x200).

## 3. Placement files (`tools/dump/flnt.py`; `--check` passes 216 of 218 grid files)

**Grid kinds** (Moss, Turf, Stone, Undergrowth4/8), C for the layout on all files:

| offset | type | meaning |
|---|---|---|
| 0x00 | u32 | 4 |
| 0x04 | u32 | n cells |
| 0x08 | f32[6] | kind parameters: dequantisation ranges (Turf Kokiri 0.01, 0.4, 0.2, 0.99997, 0, 0.29785; Stone 0.0050193, 0.125). C: copied into UboCtx (Turf at +0x138..+0x14f, Stone at +0x1d0) |
| 0x20 | u8[4] x n | cell key (x, y, z, w); cell corner = (key - 127) x cell size, cell size = UboCtx +0x98 = 4.0 m (C for the -127 on one axis and the size; the other axes I; Kokiri keys x 94..154, y 152..162, z 109..141 fit the camera at (-34, 122, -69)) |
| 0x20+4n | u32 x n | first record of each cell (ascending, starts at 0) |
| 0x20+8n | u32 | total records |
| 0x24+8n | 12 B x total | records: word 0 bytes = position in the cell in 1/256 cell; the other bytes unorm8 values the shaders scale by the kind parameters (I beyond the position) |

Kokiri child: Moss 8106 cells / 1,748,824 records (21 MB), Undergrowth4 2364 / 207,382, Stone 712 / 11,289,
Turf 1216 / 7,565. Deku Tree: Moss 2228 / 376,412, Undergrowth4 527 / 39,136, Stone 822 / 24,693, Turf 42 / 235.
The two GerudoFortress_Adult Moss files have 136 bytes more than the layout (not looked at).

**Unit kinds** (LowTree = the tree crowns and bushes built from branches; Ornament = leaf clusters): +0x00 u32 kind count
(Kokiri LowTree 15), +0x04 u32 instances (4502), +0x08 2, +0x0c 0, +0x10/+0x14 u32 (851894, 71698: I, section sizes),
+0x20 kind table, 0x100 bytes each (u8 length + `Work/Foliage/ResShootBranch|ResShootLeaf/<name>.gyml`), records after
it (variable, not decoded; the GPU reads them).

(slice 43, C) **The unit files are not uploaded as they are.** `foliage_unit_placement_file_load` (0x80c63b80) formats
`Foliage/Placement/%s/%s.%s.flnt` (0x83e21963; kind name from the table at 0x83f0ffe0 by `[arg0+0xc]`) and posts the
load; cull_scene_blocks_init calls it at +0xf8 (LowTree, object +0x628) and +0x12c (Ornament, +0x670). Its
`cull_task_block_fill` (0x80cb2a40) then builds the GPU block with `cull_task_block_create` (0x80c5da90): ten members,
each at align4 of the running offset, 1-word elements (flag `[obj+0x4b]` bit 8; the impostor IR's records at block
+0x820 confirm it), the end aligned to 0x40. The file header: +0 k kinds, +4 n instances, +8 version (>= 2 required),
+0x10 b bytes, +0x14 s words.

| member | block offset | contents |
|---|---|---|
| m0 | 0x0 | n |
| m1 | 0x4 | 1 |
| m2, m3 | 0x8, 0xc | not written by the fill |
| m4 | 0x10 | 4 words, not written |
| m5 | 0x20 | 0x200 words: per kind max(0, param id) |
| m6 | 0x820 | n x 0x40 records, verbatim from the file after the kind table |
| m7 | after m6 | align4(n) words, from the file next |
| m8 | after m7 | align4(max(s, 1)) words; s words copied (f_80cb30c0) |
| m9 | after m8 | align4(ceil(b / 4)) words, the file's last b bytes |

Check on the Kokiri LowTree file: 0x20 + 15 x 0x100 + 4502 x 64 + 4502 x 4 + 71698 x 4 + 851894 = 1,448,694 bytes, its
size. The impostor reads a record's kind as the low 16 bits of its word +0x30 and its param id as m5[kind]. The m5 ids
come from `vegetation_shootbranch_id_lookup` (0x80cb2560, map at mgr+0x820; LowTree) and
`vegetation_shootleaf_id_lookup` (0x80cb20c0, mgr+0x880; Ornament), mgr = `[[g_84c9f2c8]]+0x120`: hash maps of
{hash(name), id}; a name not in the map gives -1, stored as 0 (section 3a). Kokiri (slice 44, the zoo's notes): LowTree
ids 21, 60, 29, 14, 45, 74, 17, 39, 72, 30, 5, 22, 69, 63, 70; Ornament 129, 5, 45, 189, 197, 71, 16, 38, 191, 46, 64,
86; every kind's name is in its set. No capture holds a unit block (only the 0x40 headers), so the blocks are checked
by the file sizes and the set order by the captured param blocks (3a).

### 3a. The Res sets and the param ids (C, slice 44)

The manager (constructor `vegetation_manager_ctor` 0x80ecc2f0) holds one 0x60-byte set per Res type: +0 the map
entries {hash, value}, +8 count, +0xc capacity, +0x10 / +0x18 a u32 array, +0x20 / +0x28 count and handles, +0x40.. the
gyml / bgyml suffixes and the directory. ShootBranch at mgr+0x820, ShootLeaf +0x880, Flower +0x8e0,
NodeTreeShootBranch +0x940, NodeTreeShootLeaf +0x9a0, and two ShapeParamExtra sets at +0xa00 / +0xa60; texture sets at
+0x6a0..+0x7e0; list objects (0x30) at +0xac0 (Default4Leaf: count +0xae0, entries +0xae8), +0xaf0 (Default8Leaf: +0xb10
/ +0xb18), +0xb20, +0xb50, +0xb80, +0xbb0.

`vegetation_res_lists_load` (0x82c24db0) fills each set from the foliage archive (the handle [[g_84c9f2c8]+0x178],
Pack/Foliage.pack): it walks the archive's entries by index (count [x23+0x38], the name by vtable +0x40), keeps the
names that start with the set's directory and end with its bgyml suffix (0x82c268c4..0x82c26984), allocates the arrays
for that many, then inserts them in the same order (stores: NodeTreeShootBranch 0x82c26aec, NodeTreeShootLeaf
0x82c2759c, ShootBranch 0x82c2804c, ShootLeaf 0x82c28afc). The map value is the member's index. **A member's id is its
index in the archive's (SARC) entry order**, filtered by directory and suffix:

| ids | source |
|---|---|
| ShootLeaf 0..202 | the 203 ResShootLeaf in pack order (`vegetation_undergrowth_leaf_params` 0x80cb56e0: [mgr+0x240] = 0, [mgr+0x244] = [mgr+0x888]) |
| ShootLeaf 203..263 | Default4Leaf's 61 list entries in list order (`vegetation_default4leaf_params` 0x80cb4c40: [mgr+0x248] = [mgr+0x244] + [mgr+0xae0]) |
| ShootLeaf 264..276 | Default8Leaf's 13 entries (`vegetation_default8leaf_params` 0x80cb4350) |
| ShootBranch 0..75 | the 76 ResShootBranch in pack order (f_80cabe50, 0x30-byte records in the 0x1800 block at mgr+0xa8) |
| node-tree pool slot i | ResNodeTreeShootLeaf member i; slot 256 + j: ResNodeTreeShootBranch member j |

All ids are clamped to 0x11f by the packers. `vegetation_shoot_param_pack` (0x80cb14e0) calls f_80cabe50 then the
three leaf packers, writes [mgr+0x240 / 0x244 / 0x248] (0, 203, 264 in every capture) into the heads of the
UboShootLeafParam block (mgr+0x130: 0x80 id-offset table + 0x120 x 0x40) and of the 0xa280 block (mgr+0x1b8: 0x80 +
0x120 x 0x90), flushes them and mgr+0x250 (the 0x4000 block: 0x80-byte records from the texture set mgr+0x6a0,
f_80cae3f0), then calls the flower (f_80caf250, mgr+0x2d8, set +0x8e0), stone (f_80cb0340), f_80cadc10, turf
(f_80cb0c40) and f_80cb3c40 packers. Each leaf record is packed by `vegetation_shoot_param_register` (0x80cb5d30, 4368
instructions): a 0x40-byte param and a 0x90-byte record from the ResShootLeaf handle and its ShapeParamExtra (the
0xa00 map keyed by the u32 at set+0x18[i]); its ldadds are handle refcounts, not an id counter.

Check (zoo, slice 44, all three captures): reading each member's ResNodeTree and taking its index in the node-tree set
gives the node-tree id byte of every captured record: ShootLeaf 195 agree, 0 differ (8 have no node tree in the set);
ShootBranch 75 agree, 0 differ (1 without). The captured ShootLeaf, ShootBranch and 0x6000 blocks are byte-identical
across Kokiri, Deku and Hyrule Field; the 0xa280 block differs in 388 bytes and the pool in about 1570 bytes.
The node pool's slots 384..488 hold the ImpostorInfo files (Ornament from 384, LowTreeShootLeaf, LowTreeShootBranch:
headers {2, 0, n, layers}, n x 0x100 names; 36 / 200, 64 / 396, 63 / 378) rearranged; the builder is in
vegetation_res_lists_load around 0x82c2cc88..0x82c2cf50 and is not decoded.

Subgroups (C, the draw list IR's ten type branches, all three captures): ceil(instances / 32) for the unit kinds,
ceil(cells / 32) for the grid kinds. Kokiri LowTree 141 (4502), Ornament 145 (4618); Hyrule Field LowTree 134, Ornament
158, Undergrowth8 20 (612 cells), Forest (type 9, the sixth gUnitGridPlacements header) 93 (2968 cells); Deku LowTree 2,
Ornament 104. The banc unit types 0 / 1 have 0 subgroups in all three captures.

## 4. GPU memory the pipeline uses (sample_kokiri_day, C from the drawlog and blockdump)

All pointers below are 64-bit GPU addresses in 16-byte slots (`{lo, hi, 0, 0}`); "file" = the decompressed file as is.

**UboBindless** (0x180 B, `u1` of the draw list; reflection names): 

| offset | name | Kokiri target |
|---|---|---|
| 0x00..0x30 | `gUnitBancPlacements[0..3]` | headers -> [0] banc LowTree units, [1] banc Ornament units (CPU-built, not captured), [2] LowTree.flnt, [3] Ornament.flnt |
| 0x40..0x70 | `gUnitBancPlacementsForWrite[0..3]` | the same four data addresses, without the header |
| 0x80..0xd0 | `gUnitGridPlacements[0..5]` | headers -> Undergrowth4.flnt, (Undergrowth8: 0), Moss.flnt, Turf.flnt, Stone.flnt, 0 |
| 0xe0.. | `gDrawLists[...]` | draw-list buffers: LowTree, Ornament, LowTree, Ornament, Undergrowth4, 0, Moss, Turf, Stone |

Buffers (size; written by; role):

| buffer | size | written by | role |
|---|---|---|---|
| placement files | file size | load (verbatim) | section 3 |
| 64-byte headers | 0x40 | CPU once | `{file address}`; `SsboUnitPlacement` of the mesh programs |
| SsboNodeTree pool | 0x8bfc0 | CPU at load | node-tree shape files back to back (mostly zero) |
| UboCtx (`gsys_user0` in the draws) | 0x700 | CPU per frame | section 6 |
| UboShootBranchParam (draw list u3) | 0x1800 | CPU at load | `cShootBranch_Param[]` (0x20 B: node_tree_id, flag, root_scale, size/bone u8 params, bounding sphere) |
| ShootLeaf params (draw list u2) | 0x4880 | CPU at load | `cShootLeafIdOffset[]` at 0, `cShootLeaf_Param[]` from 0x80 (0x40 B: node_tree_id, flags, u8 size/bone/leaf params, leaf_root_ofs, flower_wind, bounding sphere) |
| draw lists (`gDrawLists`, SsboUnitPlacement_DrawList) | 0x4040 / 0xa040 | draw_list | 0x40-B header = indirect dispatch args, then entries |
| SsboMeshTemp (turf, leaf) | 0x118040 / 0xa0040 | mesh STEP 0 | header {x groups, 1, 1, count} + 8-B entries (cap 0x23000; C, turf IR) |
| mesh outputs (turf1, turf4, leaf, stalk, flower, impostors) | 0x654040, 0xf33080, 0x230040, 0xf0040, 0x44b040, 0x9b040, 0x8b040 | mesh STEP 1 / impostor | 0x40-B header = the draw's indirect args, then per-instance data the mesh stage reads |
| `AglOcclusionDepthData` | 0x3980 | engine | occlusion depth for `ENABLE_VFOC` / `VFC_TYPE` variants; shared with non-foliage passes |
| behaviour / grass cut (`SsboVegeBehaviour*`, `SsboGrassCut`, `SsboGather`) | 0x480, 0x200 | CPU + GPU | small int arrays (interaction state); zero is "untouched" (I) |

(slice 41, C from code) The mesh compute outputs are agl blocks of culling object a (`cull_gpu_object_a_create`
0x80c58a80; the list objects vegetation_mesh_placement binds at `[sp+0x58]+off`). Their members, from their constructors:
the leaf list (`cull_list_leaf_create` 0x80c57cd0, +0x38) is 5 x (mesh record u32x3, count u32), then counts, arrays and
the instances; the stalk list (`cull_list_stalk_create` 0x80c571b0, +0x148) 3 x (record, count), counts, then 0xa000
0x30-byte instances; the flower list (`cull_list_flower_create` 0x80c587e0, +0x8) one (record, count), then 0x5000 0x30-byte
instances. cull_gpu_lists_reset resets the records to `{0, 1, 1, 0}`, the counts to 0 and a **set member** to the list's
value `[list+0x30]`: leaf member 10 (word 20) = 0x37000 (0x80c57d14), stalk member 6 (word 12) = 0xa000 (0x80c571e0).
The capture's CPU-written heads hold exactly these words. The leaf STEP 1 program clamps each count with `UMin` against
that word; a zero there makes `x = ((0 - 1) >> 5) + 1 = 0x8000000` (the zoo saw it before it wrote the word).

Every header must be reset each frame to `{0, 1, 1, 0}` before the chain (C: the captured SsboMeshTemp head is
`{0, 1, 1, 0}` with stale entries behind it; docs/graphics/memory.md: the game's own record resets). The draws use
`drawMeshTasksIndirect` with count 1 on one record of the output list's head (C, slice 42: the drawers' draw methods,
section 8: the address is the list block's GPU address `[block+0x80]` plus 16 x the record).
For Moss (no mesh compute) the draw's record is the Moss draw list's own head at list +0x00, `{cells, 1, 1, cells}`
(C, zoo readback after foliage_draw_list_unified: Kokiri 215; the records at +0x10 and +0x20 stay `{0, 1, 1, 0}`,
word 15 at +0x3c is a further count, 46099 in Kokiri, I). One task workgroup per list entry.

**Moss draws (C, zoo, stage IR).**
- Task (32 threads, payload 800 words): reads list entry `workgroup` (the cell), loops over the cell's records (at most
  256), keeps an instance unless culled: frustum against UboCtx +0x4c0 (skipped when UboCtx +0x5c is non-zero), a
  dithered distance fade `(0.0325 - d * c[0xb8]) / (d * (c[0xbc] - c[0xb8])) > hash` (Kokiri 0.0029662 / 0.0016234:
  gone by about 20 m), a facing test against the eye (UboCtx +0x40), and record word 2 flags 0x40000000 / 0x20000000
  against UboCtx +0x60 bit 0x20000. Payload: word 1 mesh workgroups `ceil(2 kept / 32)`, word 4 the cell, word 5 kept,
  words 6+i / 262+i / 518+i the kept records' words 0 / 1 / 2.
- Mesh: two threads an instance, one triangle each (I, from the map writes); type `(record word 1 >> 8) & 63` indexes the moss params (0x20 B
  each; `+0` flags: bit 0 culls the type, bit 2 drops the odd thread; `+4` non-zero to draw). Position
  `(key - 127) * cell + byte * cell / 256` (cell UboCtx +0x98), x from bytes 0, y from 1, z from 2. Atomics into
  `gsys_user3` (stats, I). Frustum again on UboCtx +0x4c0.
- State: program 2 (prepass) writes depth with LESS; program 0 (material) tests EQUAL without writing, so it needs the
  prepass first (C, slice 28: capture `s28_dekutree`, the moss colour draws `drawn_gated_task+mesh` EQUAL dw 0). The
  EQUAL is not the bfres state: FoliageMoss's material says mode mask, depth test true, write true, func lequal, and
  draw_material_bind (`0x8008fc00`) does not apply a mask material's depth state. It is the render job's: a drawable
  flagged by the pass key's equal mask tests EQUAL without writing (render_job_record `0x8008703c`, the depth block
  `0x80086054`-`0x800860f8`; for gated draws draw_occlusion_gated `0x8008d6f8`, `0x8008ea28`-`0x8008eaf0`). Moss has
  no program 1 (it casts no shadow).
- **Order and ties (C, the IR).** The draw list stage (`53caac5f38279735`; the game's VFC variant `383a566958350efe`
  the same) reserves each subgroup's list slots with `GlobalAtomicIAdd32` of a ballot's bit count (clamped to 4096):
  the cells' order in the list is the order the subgroups reach that atomic. The task stage (`8fb3abacd57f1ee6`) only
  ballots; the mesh stage's (`8d46218ca9ecd4f9`) atomics are statistics (results unused). So primitive order follows
  the list, which is not fixed run to run on any GPU. Where two moss triangles from different cells have the same
  depth, both pass EQUAL and the last one drawn shows. The game's frame is not deterministic there either.

## 5. Static blocks from files

- **Turf params** (`gsys_user2` of the turf draws and `cTurfParam[]` of `foliage_mesh_turf` STEP 1, 0x1400 B), C byte
  for byte for record 0: one 0x50-byte record per `ResTurfList` entry in list order, the rest (to 64) a default
  record `{1, 0, 0xff, 701.25, colours 1}` (I: what fills it). Record: `+0` u32 tex_num, `+4` u8[4] tex_id_list (layer in
  the Turf ResTexArray), `+8` unorm8[4] tex_weight_list (`Weight`, the first entry 1.0 when absent), `+0xc` f32
  tex_weight_sum = the sum of the weight bytes (255+43+145 = 443), `+0x10` 4 x vec4 colour = (R, G, B) x A of
  `ColorScale`, w 0 (the unused fourth slot is left uninitialised).
  (slice 40) Checked against all 14 records of the Kokiri block: the byte for `Weight` is `Weight / max Weight x 255`
  truncated (Wither: 0.5, 0.5, 1, 2 -> 63, 63, 127, 255), `tex_weight_sum` the float32 sum of the unrounded values
  (Default 443.95; Gerudo 432.48, which only a float32 sum gives to the last bit). The list is fixed in code:
  `vegetation_res_lists_load` (0x82c24db0) names `Work/Foliage/ResTurfList/Default` at +0x754. The packing function
  itself is not traced (the layout is the capture's). The zoo fills the slots past a record's textures and the records
  past the list with zeros, where the game leaves unused memory and a default record.
- **Height map** (slice 40, C): `cHeightMap` is the store texture that GameBancParam `HeightMapParam.FtxbName` names
  (romfs `Tex/<FtxbName>.bntx`, R16_UNORM 2D array, Kokiri 1360x1000x8). Env 0x390 / 0x3a0 (`cHeightMapParam0 / 1`) are
  written by `scene_env_height_map_params` (0x8048ea60, from scene_env_procedural_update +0x1644; the field visitor
  0x831dc210): p0 = (min.X, min.Z, min.Y, SizePerTexel), p1 = (1 / (max.X - min.X), 1 / (max.Z - min.Z), max.Y - min.Y,
  4 x layer). Kokiri and Hyrule Field captures match to the bit with layer 0. With `MultiLayeredMapHeight` (the Deku Tree)
  the code picks the first entry whose Z is below a height argument (`[obj+0x2a0]`, not traced), takes its X / Y as
  min.Y / max.Y, and then adjusts min.Y by a player state (`f_8048e9a0`: 7 -> entry 2's X, 4 -> entry layer+1's X). The
  Deku capture has layer 1, Y 75..117. That runtime state is not traced, so the zoo leaves turf out on such maps. A
  game flag (gamedata hash 0xaae0bd8b, the 0x100 test) forces layer 1 with Y 0..250; it is clear in a new save.
- **Moss params** (`gsys_user2` of moss, 0x4800 B): 0x20-byte records per `ResMossList` entry: `+0` u32 (0, 1, 0, 0,
  6, 0), `+4` u32 3 (texture count), `+8` u8[...] layers in the Moss texture array (Default 9, 10, 11). I beyond that.
- **Stone params** (`gsys_user2` of the stone draws, 0x1000; slice 43): one 0x40-byte record per `ResStoneList/Default`
  entry in list order: +0 u32 the `StoneTexName`'s index in `ResTexArray/Stone`, +4 VtxTransRange, +8 two zero words,
  +0x10 HeightRate, HeightRateRange, WidthRate, WidthRateRange, +0x20 ColorScale (absent: 1), ColorDiffPlus,
  ColorDiffMinus, RghScale (absent: 1), +0x30 ColorAdjust R, G, B (absent: 1; A not stored), +0x3c Metalness (absent:
  0); zeros past the 39 records. C: byte for byte against the whole Kokiri block, which the Deku and Hyrule Field
  captures repeat exactly. The packing code is not traced (as for Turf). The stone drawer binds it as name 0xb from
  `[[g_84e42540]+0x120]+0x360` (0x82c02ca8).
- **Flower 0x6000, leaf `gsys_user2` 0xa280 / `gsys_user1` 0x4000, ShootBranch 0x1800, ShootLeaf 0x4880:**
  captured, not yet derived. Their member names and offsets are in the stage reflection (`sharcb.py --key`).
  Until derived the zoo may take them from the capture (blockdump of sample_kokiri_day, by address), as a stated gap.
- **Materials:** the fragment stage binds `gsys_shape` (0x100) and `gsys_material` (0x3d0) of the kind's
  `Model/Foliage.Foliage<Kind>.bfres` material, like a model draw (I: the zoo's material block code applies).

## 6. UboCtx (0x700, per frame; `gsys_user0` of the draws, `UboCtx` of the computes)

Members (reflection): `cLodViewPos` +0x40, `cDebugFlag` +0x60, `cFoliageCurrFrameCount` +0x64,
`cFoliageCurrFrameStepRate` +0x68, `cFoliageWindParam[]` +0x70, `cFoliageGlobalParam[]` +0x90, `cFrustums[][]` +0x4c0,
`cViewFrustumShadowMarginScale` +0x640, `cSubgroupsPerType[]` +0x660.

**Writer (C, deep RE 2026-11-25): `vegetation_ctx_update` 0x80587c80** (arg0 = the culling context, x25; arg1 = the
view, x21; arg2 = flags, x28). The `re fn` listing hides some reloads of saved registers (e.g. `ldr x25, [sp, #0x150]`
at 0x80587eb0); read this function with `re asm` when tracing a register. Every UboCtx member is written through the
ubo object's member table (`[[copy+0x10]] + 4 + 0xc·i` = member i's offset), once per copy i < `[arg1+0x480]` (copies
of 0x88 bytes at `[arg1+0x488]`; loop head 0x80588540, back edge 0x80589f90).

| member | UboCtx | written at | value (source) |
|---|---|---|---|
| 0 | +0x00..+0x3f | 0x8058861c | the 3x4 rows of `[arg1+0x478]` (4 vec4) multiplied by the 3x3 of `[arg1+0x470]` (fmla chain 0x805885b4..0x80588610) |
| 1 | +0x40 `cLodViewPos` | 0x80588988 | `[arg1+0x10..+0x18]` (eye) |
| 2 | +0x50 | 0x805889bc | `[arg1+0x1c..+0x24]` (the eye again in the captures) |
| 3 | +0x5c | 0x80588898 (0), 0x80589d48 | the copy index (0 main, 1..3 cascades) |
| 4 | +0x60 `cDebugFlag` | 0x80588a14 | `[sp+0xe8]` = w26 \| w24 << 18 (0x805884a0); 0xd00a in Kokiri (bits not split) |
| 5 | +0x64 frame count | 0x80589368 | `[arg0+0x2a40]` |
| 6 | +0x68 step rate | 0x8058939c | `[arg0+0x2a3c]` |
| 7 | +0x70 `cFoliageWindParam[2]` | 0x80588ad0..adc | 8 words `[[[g_84c9e898]]+0x578] + 0x12bc..+0x12d8` (the wind object; zeros when absent) |
| 8 | +0x90 `cFoliageGlobalParam[0x43]` | memcpy 0x80589d20 | the 0x430-byte struct built at sp+0x168 (table below) |
| 9 | +0x4c0 `cFrustums[0]` | 0x80588650..0x805887fc | 6 planes: `arg1+0x230, +0x240, +0x250, +0x260, +0x270, +0x280` (via sp+0xe0, +0xd0, +0xa8, +0xa0, +0xc8, +0xc0) |
| 10 | +0x520 `cFrustums[1..3]` | memcpy 0x120 at 0x80588854 | from `[sp+0xd8]` = `arg1+0x2bc` (the three cascades' planes) |
| 11 | +0x640 `cViewFrustumShadowMarginScale` | 0x80588950 | `max(0, dot(plane.xyz, [arg1+0x3dc..0x3e4]))` for the planes at `arg1+0x230, +0x240, +0x270, +0x280` (arg1+0x3dc = the sun direction) |
| 12 | +0x650 | 0x805889ec | (1, 1, 1, 1) |
| 13 | +0x660 `cSubgroupsPerType[10]` (stride 0x10) | 0x80589eac..0x80589ef4 | prefix sums of `ceil(count / 32)` over types 0..9: flag / count pairs of `[arg0+0x338]` at +0x5a0/+0x5b8, +0x5e8/+0x600, +0x630/+0x648, +0x678/+0x690, +0x880/+0x88c, +0x9b0/+0x9bc, +0xae0/+0xaec, +0xc10/+0xc1c, +0xd40/+0xd4c, +0xe70/+0xe7c (a type counts 0 when its flag is clear) |

Checked against sample_kokiri_day's 0x147810a00: +0x5c = 0, +0x60 = 0xd00a, +0x64 = 1106, +0x68 = 1.0, +0x640 =
(0, 0.1305, 0.5349, 0), +0x650 = 1, +0x660.. = 0, 0, 0x8d, 0x11e, 0x168, 0x168, 0x266, 0x28c, 0x2a3, 0x2a3 (C).

**P**, the scene's ResFoliageScene param object = `[[arg0+0x2a90]+0x150]`. Each getter is "if the field's override flag
byte is clear and the object has a parent (+0x10), take the parent's" (0x80588bb8 pattern). Field offsets and flags from
its field visitor `foliage_scene_param_fields_visit` 0x82c091f0 (C): DropParam +0x38 (flag 0x9b), FrostEmissionRate
+0x50 (0xa0), GridSize +0x54 (0xa3), ImpostorTransRate +0x58 (0xa1), ImpostorTransRateNoShdw +0x5c (0xa2),
LeafShadowMargin +0x60 (0xae), LeafShadowMarginEx +0x64 (0xaf), TurfDensity +0x68 (0x9c), TurfFarPow +0x6c (0xb1),
TurfMinBlades +0x70 int (0x9d), TurfRoughness +0x74 (0x9e), TurfShadowAlpha +0x78 (0x9f), TurfStart +0x7c (0xb0),
Undergrowth8DistCoef +0x80 (0xad), DisableBlade +0x84, DisableLieError +0x85, DisableTurfShdw +0x86,
DisableVfocImpostor +0x87, FixedProjShdwCull +0x88, HandheldAggressive +0x89, IsEnableForest +0x8a, IsEnableFrost +0x8b,
IsEnableMoss +0x8c, IsEnableStone +0x8d, IsEnableTurf +0x8e, IsEnableUndergrowth8 +0x90, IsExistLakeHylia +0x91,
MossBoost +0x92, StoneBoost +0x93, IsEnableUndergrowth4 +0x94.

**cFoliageGlobalParam (struct offset s = UboCtx 0x90 + s; C for the loads and stores, from the stores 0x80588d2c..
0x80589490 and 0x80589cb4..0x80589cc0).** `m` = max([arg1+0x38], 0.2454) (fcsel against w22 = 0x3e7b5003).

| UboCtx | value | Kokiri |
|---|---|---|
| +0x90 | 1 / (m · 2.1445 / [x29−0xb8]) (0x80588cbc..0x80588ce8; [x29−0xb8] not traced) | 65 |
| +0x94 | 1 / (m · 2.1445 / g_84d611ec) | 35 |
| +0x98 | GridSize (P+0x54; 4.0 without P) | 4 |
| +0x9c | FrostEmissionRate (P+0x50) | 0.333 |
| +0xa0 | `[f_803a8c20(..)]` (0x80588364; not traced) | 0.2 |
| +0xa4 | 1.0 when the `[g_84c9e180]` table entry has byte +0x16 == 1 (0x80588b04..0x80588b90), else 0 | 0 |
| +0xa8 / +0xac | 1 − 0.866^step, 0.99^step (step = [arg0+0x2a3c]; math_powf 0x80588c74 / 0x80588c8c) | 0.134 / 0.99 |
| +0xb0, +0xb4 | [arg1+0x34], 0 | 0.466, 0 |
| +0xb8 / +0xbc | [arg1+0x34] · [sp+0x94] / · [sp+0x90] (constants chosen at 0x80588530) | |
| +0xc0 | ([arg0+0x348], [arg0+0x34c], [arg0+0x350], 0) | near Link |
| +0xd0 / +0xe0 | midpoints ([arg0+0x354..] + [arg0+0x36c..]) / 2 and ([arg0+0x360..] + [arg0+0x378..]) / 2, w 0 | |
| +0xf0, +0x100, +0x110, +0x120 | xyz = [arg0+0x354..], [arg0+0x360..], [arg0+0x36c..], [arg0+0x378..]; w = 0.001851 · [arg0+0x11c] · m, 100 (or a [arg2+0x1d] path), 1 / (…), 22 (30 when the flag at 0x8058847c is set) | radii 100 / 60 / 22 |
| +0x130, +0x134 | 0, TurfDensity (`[f_8058c770(P)]`) | 0, 150 |
| +0x138..+0x14c | `[[arg0+0x338]+0xc20..+0xc34]` (the Turf file's params, section 5) | |
| +0x150, +0x154 | 200 / TurfDensity, (TurfMinBlades + 1e-4) / TurfDensity | |
| +0x158, +0x15c | [sp+0xfc] (not traced), m · 0.0037 | |
| +0x160..+0x168 | [arg1+0x28..+0x30] (view direction), +0x16c LeafShadowMargin (P+0x60) | (−0.4226, 0, −0.9063), 0.5 |
| +0x170, +0x174 | TurfFarPow (P+0x6c), TurfRoughness (P+0x74) | 1, 0.8 |
| +0x178..+0x19c | five (scale, bias) pairs from f_82c24d30 / f_82c24cc0(arg1) of: x29−0xc8, x29−0xbc, g_84d611f4, (sp+0x15c = the LOD object's +0x48 / +0x4c), g_84d611dc | |
| +0x1a0..+0x1bc | [arg0+0x384] (8 B), [arg0+0x38c], [arg0+0x39c]², [arg0+0x390] (8 B), [arg0+0x398], 0 | |
| +0x1c0, +0x1c4 | m · 0.01479, m · 0.005556 | |
| +0x1c8, +0x1cc | [sp+0x104] (not traced), **LeafShadowMarginEx** (P+0x64) | 0, 4.5 |
| +0x1d0, +0x1d4, +0x1d8 | [[arg0+0x338]+0xd50], [..+0xd54], f_82c24cc0(g_84d611e8) | |
| +0x1e0..+0x1ec | [arg1+0x3dc..+0x3e4] (sun direction), [sp+0x100] | (−0.284, 0.775, 0.565) |
| +0x1f0..+0x1fc | f_82c1f8c0(arg0+0x2a48, [sp+0x100]) (4 floats) | 6, 0.12, 0, 40 |
| +0x200..+0x214 | the LOD object (x19 chain, defaults 135, 40, 30, 35, 40, 60, 10, 45 stored at 0x80587ed4..) fields +0x44, +0x40, +0x38, max(+0x3c, +0x40 + 0.01), +0x50, +0x54 | 35, 30, 135, 40, 10, 45 |
| +0x218, +0x21c | ImpostorTransRate (P+0x58), ImpostorTransRateNoShdw (P+0x5c) | 0.5, 0.1 |
| +0x228, +0x22c | [[arg0+0x338]+0xe90], [..+0xe94] | |
| +0x230..+0x2af | arg1+0x3ec..+0x468 (8-byte and 4-byte loads, 0x805893a0..0x80589490): matrices (I: projection-like) | |
| +0x2b0..+0x4bf | cleared / filled from the double-buffered interaction list at arg0+0x3d0 (slot [arg0+0x3c8], 0x800 bytes each) under the mutex arg0+0x3a8 (0x80589494..0x80589760); record layout not read | 8 spheres r 0.15 / 0.095 at +0x340 |
| +0x330..+0x33c | w27, the record count w24, flags w28, 0 (0x80589cb4..0x80589cc0) | 0, 4 |

So the old reading "TurfDensity at sp+0x29c" was off by the member offset 0x90: sp+0x29c is UboCtx +0x1c4.

**Implemented (zoo slice 49):** `Foliage::uboctx` builds members 0, 1, 2, 3 (by the renderer per copy), 11, 12, 13 and the
P words of member 8 (+0x98, +0x9c, +0x134, +0x150, +0x154, +0x16c, +0x170, +0x174, +0x1cc, +0x218, +0x21c), +0xa8 / +0xac,
+0xb4, +0x130 from the sources above. P's defaults are the constructor `f_80e53c90`'s (0x80e53ce0..0x80e53d20: +0x50
0x3eaa7efa, +0x54 4.0, +0x58 0.5, +0x5c 0.1, +0x60 / +0x64 0, +0x68 50, +0x6c 1.0, +0x70 1, +0x74 0.8, +0x78 0.97, +0x7c 8.0,
+0x84 DisableBlade 1). The built words equal sample_kokiri_day's four copies byte for byte (the whole block too);
dekutree and hyrulefield_child differ only in cSubgroupsPerType (the zoo's counts per type, not the culling object's).
The other words stay captured, each labelled in foliage.cpp by its untraced source.
Not traced yet (marked above): [x29−0xb8], f_803a8c20, [sp+0xfc], [sp+0x104], [sp+0x100], f_82c24cc0 /
f_82c24d30 / f_82c1f8c0's formulas, the LOD object's identity, the interaction records, arg0's +0x348..+0x3a0 writer.

## 7. The dispatch chain (one compute list, kind 5, lr 0x80665580; C, sample_kokiri_day order)

| # | program (variation options) | grid | reads | writes |
|---|---|---|---|---|
| 1 | `foliage_draw_list_unified` (VFC_TYPE 1) | 169x1x1 | UboCtx, UboBindless, ShootBranch / ShootLeaf params, occlusion, behaviour | `gDrawLists` (+ indirect heads) |
| 2 | `foliage_mesh_impostor` (LowTree, VFC 1) | indirect LowTree list | node pool, LowTree units | impostor + shoot-leaf-impostor instances |
| 3 | `foliage_mesh_impostor` (Ornament) | indirect Ornament list | | ornament impostor instances |
| 4 | `foliage_mesh_turf` STEP 0 (VFOC) | indirect Turf list | Turf file | SsboMeshTemp (turf) |
| 5 | `foliage_mesh_leaf` STEP 0 (type 0 = undergrowth) | indirect Undergrowth4 list | Undergrowth4 file | SsboMeshTemp (leaf) |
| 6 | `foliage_mesh_leaf` STEP 0 (type 3 = LowTree leaves) | indirect | | |
| 7 | `foliage_mesh_turf` STEP 1 | indirect SsboMeshTemp head | Turf file, turf params, env, height map | turf1 / turf4 instances |
| 8 | `foliage_mesh_leaf` STEP 1 (type 0) | indirect leaf temp | node pool, ShootLeaf params, env, shadow-projection textures | leaf, stalk, flower, gather |
| 9 | `foliage_mesh_leaf` STEP 1 (type 2 = Ornament) | | | |
| 10 | `foliage_mesh_leaf` STEP 1 (type 3 = LowTree) | | | |
| 11, 12 | `foliage_mesh_impostor` IS_DEPTH_SHADOW 1 (LowTree, Ornament) | | | the shadow-pass impostor instances |

Turf with `ENABLE_VFOC 0` (slice 40, sharcb reflection): STEP 0 is variation 0 (`bdcc9ddf7ca7cabd`: u0 UboCtx, s0
SsboUnitPlacement, s1 SsboMeshTemp, s2 the Turf draw list). STEP 1 is variation 8 (`3de6d86ec7e6720e`, the same binary
as the game's: u0 UboCtx, u1 Env = `gsys_environment`, u2 cTurfParam, s0 SsboUnitPlacement, s1 SsboMeshTemp, s2
SsboMeshPlacement1, s3 SsboMeshPlacement4, t0 cFluidSimulationVelocity, t1 cHeightMap). The CPU side is
`vegetation_mesh_placement` (0x808833e0): the first dispatch group binds these names, `DispatchComputeIndirect` at
0x808838d0. The draws: `Foliage.FoliageTurf` = turf4, with a prepass mesh `a8370ece30f3eb42` like the Kokiri draw that binds
SsboMeshPlacement4. `Foliage.FoliageTurf1` = turf1 (`ac8b839aadfe397f`). Each reads its instances as storage
`gsys_user6` and draws mesh-only, indirect on the buffer's head. The clamps (IR): SsboMeshTemp UMin 0x23000 entries,
the placements UMin 0x21c00 entries of 0x30 bytes, so 0x654040-byte buffers hold them.

Undergrowth4 with `ENABLE_VFOC 0` (slice 41, sharcb reflection; the CPU side is vegetation_mesh_placement's GridLeafMesh
group, 0x80883c44..).

The turf's t0 (Deep RE 3, C; fluid.md 7): `vegetation_mesh_placement` 0x8088349c..0x808834b8 binds `[fluid+0x80] +
0xe70` (view 0's current velocity of the fluid `[[g_84c9e740]+0x1e8]+0xb68`) when the fluid's byte +0x30 == 1, else
`[[g_84ca2d50]+0x18]` (the default texture); slot 0 at 0x808836f8 (also 0x80883ca0, 0x8088409c, 0x80884564, so the
leaf STEP 1 t0 is the same texture). Without the fluid sim the exact input is that default texture.

Undergrowth4 leaf STEP 0 FOLIAGE_TYPE 0 is variation 0 (`6b176c683d045857`: u0 UboCtx, u1 UboShootLeafParam
[mgr+0x130], s0 the Undergrowth4 draw list, s1 its header, s2 SsboMeshTemp (the leaf temp, 0xa0040), t0 / t1
cSamplerProjectionShadow0 / 1). STEP 1 is variation 32 (`102f5b0abb0f1e63`, the game's binary: u0 UboCtx, u1
UboShootLeafParam, u2 Env; s0 SsboNodeTree, s1 header, s2 SsboMeshPlacement_Leaf, s3 _Stalk, s4 FoliageSsboFlower, s5
FoliageSsboGather (0x1840), s6 the temp; t0 fluid velocity, t1 cHeightMap, t2 / t3 the projection shadows, which the Kokiri
drawlog binds to ShadowClouds and `KokiriForest_shadow_leaves`). Zoo readback, Kokiri: list 382 cells, temp 22172, leaf
records 50944 / 6241 / 23023 / 4357 / 0 (+ word 21: 51379), stalk 2884 / 972 / 942, flower 88.

Stage keys (Kokiri): 383a566958350efe, 44511d69b52282ad, 4247f1b4c3ce6cf3, d5a9475f2790532e, 521f8ef53a7fec7f,
6344c53d07706e30, 3de6d86ec7e6720e, 102f5b0abb0f1e63, abccf81b45c5eb50, 7650519f88e59b19, cb2e06ddfb9d7d27,
f0fed2bbccae7bdc (the variation listed is the first with that binary). Textures the computes sample: the height map
(`cHeightMap`, store texture named after the banc, R16 1360x1000x8 array, `KokiriForest_Child`; parameters env
+0x390/+0x3a0), the fluid velocity (512x512, `cFluidSimulationVelocity`), the cloud shadow maps. Moss and Stone have no
mesh compute: their task stage reads the file and the draw list directly.

**Simplest correct choice for a still frame:** the `ENABLE_VFOC 0` / `VFC_TYPE 0` variations exist for every program;
they skip the occlusion buffer. Occluded instances are then drawn and hidden by depth: the same opaque pixels (I), more
work. The wind, interaction and grass-cut inputs only move things; zero interaction state is the untouched scene.

## 8. The draws (C, sample_kokiri_day; the same set in dekutree, kakariko; Hyrule Field adds `blade` and `forest`)

| shading model | instance buffer (mesh `s0`) | material pass (0) | shadow (1) | prepass (2) |
|---|---|---|---|---|
| turf4 / turf1 | turf4 / turf1 output | yes | - (DisableTurfShdw) | yes |
| moss (task+mesh) | Moss file + moss draw list | yes | - | yes (programs 1 and 2 share one binary) |
| stone (task+mesh) | Stone file + stone draw list | yes | x3 | yes |
| leaf / leaf_near | leaf output (0xf33080) | yes | leaf x3, leaf_near - | yes |
| stalk | stalk output | yes | x2 | yes |
| flower | flower output | yes | x2 | yes |
| low_tree_impostor, low_tree_shootleaf_impostor, ornament_impostor | impostor outputs | yes | x3 each | yes |

(slice 45) The impostor drawers: low_tree_impostor 0x801a60f0 (guard mgr [[g_84e42540]+0x120] flags +4 bit 2),
low_tree_shootleaf_impostor 0x801a6720 (bit 1), ornament_impostor 0x801a6410 (bit 0); each also needs its type's file
flag / count. Name 9 = UboCtx copy w23 (cascade + 1 in passes 1 / 8 for cascades 0..2, csinc 0x801a6178; else 0); name
3 = node pool (gsys_user2, s7.3); name 7 = the instance list (gsys_user6, s7.2): a + shadow x 0x210 + 0x358 (branches)
/ +0x2a8 (LowTree shoot leaves) / +0x1f8 (Ornament); outside the depth passes names 0xa (+0x250, 0x4000 block) and 0xb
(+0x1b8, 0xa280 block). DrawMeshTasksIndirect at [list+0x80] + 16 x w23: record 0 of the colour list in the prepass
and colour pass, records 1..3 of the shadow list (the +0x210 copy) in cascades 0..2.

(slice 41) The Kokiri drawlog's mesh banks of the Undergrowth4 carriers: leaf / leaf_near c5 `gsys_user2` = a 0xa280 block,
c6 `gsys_user1` = a 0x4000 block; stalk c5 `gsys_user0` UboCtx, c6 `gsys_user2` the 0xa280 block, c7 `gsys_user3` the
ShootBranch 0x1800; flower c5 `gsys_user0` UboCtx, c6 `gsys_user2` a 0x6000 block; storage s7.2 the instance list. The
flower cascade draws are in cascades 0 and 1 only (contexts 124cf3500, 124d03500), the leaf ones in all three.

**The drawers (slice 42, C).** Each foliage draw kind is a drawer class whose vtable holds two name methods and a draw
method (Leaf: "Leaf" / "FoliageLeaf" f_82c021b0 / f_82c021c0, draw at slot 0x84b41fe0). The draw method reads the pass
from the render context: `[ctx+0x39]` is the layer pass (program-selection.md 4.3; 1 zonly, 8 depthshadow are the
cascade passes) and `[ctx+0x64]` the cascade. It binds UboCtx (name 9) as copy `[obj+0x488] + 0x88 x i` of the UboCtx
ubo object, the leaf / flower blocks by name from the manager `[[g_84c9f2c8]+0x120]` (name 0xa = +0x250, the 0x4000
`gsys_user1`; 0xb = +0x1b8, the 0xa280 `gsys_user2`, for the flower +0x2d8, the 0x6000 block; 0xc = +0xa8,
ShootBranch `gsys_user3`), the instance list as storage (`mesh_bind_name4`, name 7: culling object a `[...+0x340]` +
0x38 leaf, +0x148 stalk, +0x8 flower), then `DrawMeshTasksIndirect` on `[block+0x80]` + 16 x record:

| kind | draw method | prepass / colour | cascade 0 | cascade 1 | cascade 2 | UboCtx copy |
|---|---|---|---|---|---|---|
| leaf | `801a46a0` | record 0 | record 1 | record 2 | record 3 | cascade + 1 (csinc 0x801a4718) |
| leaf_near | `801a4090` | record 4 (+0x40, 0x801a42f0) | - | - | - (returns, 0x801a40fc) | 0 |
| stalk | `801a4a30` | record 0 | record 1 | record 2 | - (returns, 0x801a4abc) | cascade + 1 |
| flower | `801a43e0` | the one record | the one record | the one record | - (returns, 0x801a4464) | cascade + 1 |

The Kokiri drawlog agrees (leaf x3, leaf_near none, stalk x2, flower x2). Moss (`82c024f0`) and Turf (`82c03470`) have
no cascade program. **Stone** (`82c02bc0`, slice 43) is task + mesh like Moss: UboCtx copy cascade + 1 in the zonly /
depthshadow passes for cascades 0..2 (csinc at 0x82c02c20), else 0, so it draws in all three cascades (Kokiri drawlog:
prepass 116a3b54 seq 361, cascades 0af26971 with copies 0x147820000 / 0x147820e00 / 0x147830000, colour 494b9757 seq
1247; before Moss in both passes, 373 / 1252). The task stage reads the copy, so each cascade has its own task step. **The UboCtx copies:** vegetation_ctx_update fills every copy the same and stores the copy's index at
+0x5c (0x80589d48); the Kokiri blockdump's cascade copies 0x147820000 / 0x147820e00 / 0x147830000 differ from the main
0x147810a00 only there (1 / 2 / 3). All four draw methods return without drawing when none of six per-type flags of
`[[drawer+0x18]+0x338]` (+0x5a0, +0x5e8, +0x630, +0x678 with a non-zero count 0x18 after each, +0x880, +0x9b0) is set;
vegetation_ctx_update reads the same object's flags and counts for cSubgroupsPerType (0x80589d50..0x80589e28).

Kokiri: 11 prepass + 19 shadow-cascade + 11 material-pass draws (41), one indirect draw per kind and pass. Pass targets:
prepass and material pass 1920x1080 (the material pass is the "gated" G-buffer pass: I), shadow 1600x1600.
Blocks (mesh stage): c3 `gsys_context`, c4 `gsys_environment` (material pass) or UboCtx, c5.. UboCtx / `gsys_user2`
/ `gsys_user1` as the reflection gives; storage: exposure record (0xc0), a pointer table (0x40), the instance buffer,
the node pool. Fragment: `gsys_context`, `gsys_shape`, `gsys_material`, `gsys_environment`, a 0xf0 block, UboCtx,
`gsys_user2`, `gsys_user1`; samplers: the kind's `Foliage_*` arrays, the SSAO / shadow / cloud textures like a model.
**Hyrule Field's two extra drawers (C, deep RE 2026-11-25; captured in sample_hyrule_field):**

- **Forest (type 9), `foliage_forest_draw` 0x82c01af0** (vtable slot 0x84b41ef0; names f_82c01e40 / "FoliageForest"
  f_82c01e50). It returns unless `[[g_84e42540]+0x31]` bit 3 is set, `+0x142` bit 0 is clear, `+0x2b1` bit 3 is clear
  and the type-9 file flag `[obj338+0xe70]` == 1, and **it returns in passes 1 (zonly) and 8 (depthshadow)
  (0x82c01b6c..): the forest casts no cascade shadow and has no zonly draw**. It binds name 9 = UboCtx copy 0, 0xb =
  `[g_84e42540]+0x120` +0x4f8 (the 0x5400 texture-param block, writer `vegetation_tex_param_block_pack` 0x80cb3c40,
  section 5), 4 = obj338+0x1b0 (mesh_bind_name4), 5 = obj338+0xea0 (mesh_bind_name5), 7 = obj338+0xf70 (its draw
  list; 0x147a40000, 0x4040 in the capture), and issues DrawMeshTasksIndirect on record 0 of the list at
  `x22+0xf90` (stride 0x90, args `[rec+0x80]` + aligned offset; 0x82c01cac..0x82c01d14). Programs: prepass
  `8150e8e2866d4df9` (9d026703ad5da78c / c5f8c2c8c0969b9f), colour `30dcbaf546843b46` (b86297c24c8d8c7a /
  aee23868f3be9186), Foliage__forest.json, textures Foliage_Forest_*. Its fragment u1.4 / u1.5 are the forest file's
  shape / material blocks (0x1477e0100 / 0x1477e0600).
- **Blade, `foliage_blade_draw` 0x801a3d00** (vtable slot 0x84b41e00; names f_82c01940 / f_82c01950). Record and
  UboCtx copy as the leaf drawers (copy 0 outside the cascades; copy 1 / 2 for cascades 0 / 1; it returns in
  cascade 2, 0x801a3d88). It needs one of types 0..3 with a non-zero count or the type 4 / 5 flags (0x801a3dec..
  0x801a3e58); binds 0xa = mgr+0x250, 0xb = +0x1b8, 0xc = +0xa8, 7 = culling object a +0x110 (the blade list), and
  draws DrawMeshTasksIndirect at 0x801a3f74 (record `[a+0x130] + idx · 0x90`, idx = `[a+0x120]` when < `[a+0x128]`).
  The `[g+0x2b0]` bits 14..16 branches (0x801a3ebc..) were not read.
- **Not foliage: the far forest.** Hyrule Field's distant tree band is also a meshlet **Model**:
  `bee3d34e53bf3e34` model_meshlet_taskmesh_override (6eaef39e69dd118b / 28b6342b2e8b0493),
  CmnTex_Plant_HrlField_FarForest_A, storage 0x1aa660000+0x44600 (meshlets.md path, not this pipeline).

### 8a. The forest (type 9) end to end (Deep RE 8; C from sample_hyrulefield_child's blockdump and the stage IR unless marked)

**cSubgroupsPerType (C, capture).** HF child UboCtx 0x147811100 +0x660.. = 0, 0, 0x86, 0x124, 0x1e5, 0x1f9, 0x30e,
0x3b0, 0x432, 0x48f: per type 0, 0, 134, 158, 193, 20, 277, 162, 130, 93. Each equals ceil(cells / 32) of the scene's
placement file of that kind (`tools/dump/flnt.py`'s header word 1): Undergrowth4 6173 -> 193, **Undergrowth8 612 ->
20**, Moss 8840 -> 277, Turf 5160 -> 162, Stone 4131 -> 130, **Forest 2968 -> 93** (LowTree / Ornament: units / 32).
Deku's Undergrowth4 (`InsideTheDekuTree.InsideTheDekuTree.Undergrowth4`) has 527 cells -> **17**. So the game counts
every placement file the scene has, whether or not the zoo draws that kind; the zoo's shortfalls (Deku 17, HF type 5
20, HF type 9 93) are the files it skips. The writer of the per-type flag / count words (obj338 +0x880 + i·0x130 /
+0x88c + i·0x130 for types 4..9) was not found (`re field 0x88c`: stores in `cull_gpu_object_b_create`, `f_80a31220`
(resets), `vegetation_res_lists_load` (12394 instructions, not read)); the capture match makes the rule exact for
these samples.

**The list (C, capture).** UboBindless (the draw-list dispatch's u1, 0x147821e00, 0x180 bytes) holds
`gUnitGridPlacements[0..5]` at +0x80..+0xd0 = the headers of Undergrowth4, Undergrowth8, Moss, Turf, Stone and
**Forest (0x17ab2bac0)**, and `gDrawLists[0..9]` at +0xe0..+0x170, the tenth = **0x147a40000, the forest's list**
(obj338+0xf70, the forest draws' task s1). So `foliage_draw_list_unified` (dispatch 1 of section 7) culls the forest
cells into list 9 with the other types; there is no forest-specific compute. The forest header is the usual 0x40
block `{file address 0x17cd00000}`. Zoo: header 5 = the Forest file, list 9, cSubgroupsPerType[9] = 93 (the zoo's
`gUnitGridPlacements[5] = 0` and `gDrawLists[0..8]` are short by one each).

**The draws (C, blockdump; programs in section 8).** Prepass `8150e8e2866d4df9` and colour (gated material pass)
`30dcbaf546843b46`, both task + mesh + fragment, indirect on list 9's record. Task stage `d91e4f46becaba90` (one
binary for all four programs; bfsha `forest` program 0..3 share task sha1 48fcc0eeca8536ad): u3 `gsys_context`, u4
UboCtx; s0 the forest header, s1 the forest list, s2 0x823c0580 (ProbeReference, light-probes.md). Colour mesh
`b86297c24c8d8c7a`: u3 context, u4 `gsys_environment` (0x124c94300), u5 UboCtx, u6 the 0x5400 texture-param block;
s0 the ambient record 0x120681f00+0xc0, s1 ProbeReference, s2 the forest header, s3 FoliageSsboGather (0x147960000,
not read by this stage's IR). Colour fragment `aee23868f3be9186`: u4 / u5 the forest file's `gsys_shape` /
`gsys_material` (0x1477e0100 / 0x1477e0600), u6 env, u7 a 0xf0 block, u8 the 0x5400 block; s0 0x124e70000
(0x980000), s1 0x126588040; textures `Foliage_Forest_Alb` (id 844, 192x384x10 array, NVN 0x48), `_Nrm` (845, 0x4b),
`_Rgh` (846, 0x49), then the scene's shadow / AO textures. bfsha options (program 0, `gsys_assign_material`): albedo
texture 0, normal map texture 1 (decoded), roughness texture 2, alpha from albedo .a with alpha test (func 6), SSS and
transmission on, backface normal modify, fog on, probe fetch in the vertex (mesh) stage (`o_enable_probe_fetch_vertex
1`).

**The instance decode (C, mesh IR %100..%555).** Per instance: cell word (bytes 0 / 8 / 16 ×32 − 4064) + record bytes
×0.125 = the position (x, y, z); record word 0 bytes 0..2 = the offsets, byte 3 = b, a direction index: u = 1 − (2b + 1)/256 (%301) and a
golden-angle spiral, angle b · 3.883221 rad (%310, %391, %400; a spherical-Fibonacci normal, the polar term a
polynomial in u at %358); the second record word >> 8 & 63 = the forest type, which indexes the 0x5400
block in 80-byte records (c6 [type · 80] and [type · 80 + 8]); a hash of the position gives a per-instance random
byte (%374) scaled by record +8 .y. The camera (UboCtx +0x40..+0x48) gives the view vector.

**Lighting inputs (C, mesh IR %4435..%5695).** Per vertex: the sky SH from the ambient record (s0 +0x30 / +0x40 /
+0x50 / +0x60) scaled by env +0x224 · 0.2820948 plus env +0x220 · env +0x50..+0x58, times the probe SH of 8 probes
fetched through ProbeReference (global loads), blended with normalised weights (%4700 = 1 / Σw). This is the same
probe ambient as Moss (section 10 item 6, ambient-probe.md); without the probe term (zeros or ones) the forest is lit
by the unoccluded sky (I: the "too bright" look). The fragment adds the sun and shadows as a Foliage material.

**The zoo's state (I, from `zoo/render/foliage.cpp`):** no forest drawer; `kTypes` = 9 (types 0..8), so type 9 is not
loaded, counted, listed or drawn. The forest is the canopy layer of the Hyrule Field tree band (I: the Alb array's
192x384 portrait crowns); the far-forest meshlet Model below is a separate path. That fits "the forest's top missing".

Not read: the colour fragment's IR, the task stage's LOD / cull rules beyond the frustum planes (c4 +0x4c0..), the
0x5400 block's forest records (writer `vegetation_tex_param_block_pack` 0x80cb3c40, section 5), how many vertices a
forest instance emits.

The zoo's pass-manifest join already lists these slots by program (docs/graphics/pass-manifest.md: Foliage mesh stages
put `gsys_environment` at c4, `gsys_user0` at c3..c6 and `gsys_user2` at c5..c8).

## 9. What the zoo needs, in order of visual impact

1. **Moss** (the green cover on every rock, cliff and the ground in Kokiri and Deku Tree): upload Moss.flnt, the
   header, the moss params; task+mesh draws in the three passes. No compute but the draw list.
2. **Turf** (the grass on the paths): Turf.flnt, turf params (section 5, from files), draw list -> turf STEP 0 -> STEP 1
   -> turf1 / turf4 draws. Needs the height map texture.
3. **Undergrowth4 leaves** (the ferns and leafy plants left and right in the Kokiri frame): Undergrowth4.flnt, the node
   pool (NodeTreeShootLeaf files), ShootLeaf params; leaf STEP 0 / 1 (type 0); leaf, leaf_near, stalk, flower draws.
4. **LowTree / Ornament** (the forest canopy and bush leaves; impostors in the distance; the background trees of the
   Kokiri frame): the unit files, ShootBranch params, the banc units (not yet specified), impostor + leaf type 2/3.
5. **Stone** (pebbles; done in slice 43, params from files), **flowers** (come with 3).

Common first step: the draw-list dispatch with UboCtx, UboBindless and the draw-list headers; `VFC 0` variations.

## 10. Gaps

1. The CPU packing of ShootLeaf / ShootBranch / Flower / leaf `gsys_user1|2` blocks from the Res* files. (slice 44) The
   ids, the block heads and the callers are traced (3a); the record packing inside `vegetation_shoot_param_register`
   (0x40 / 0x90), f_80cabe50 (ShootBranch 0x30), f_80cae3f0 (0x4000) and f_80caf250 (0x6000) is not.
2. The banc units (`gUnitBancPlacements[0..1]`: Land_ actors' leaves, "BancLeafMesh(LowTree|Ornament)"): built from the
   placed actors at load; layout and source not read.
3. UboCtx beyond the fields in section 6 (wind, interaction spheres, LOD set selection docked vs handheld).
4. (slice 40) Turf counts (zoo readback, VFC 0): Kokiri list 60 cells, SsboMeshTemp 735, turf1 6, turf4 708; Hyrule
   Field list 25 cells, temp 16323, turf1 10385, turf4 4260.
   Instance counts: the captures hold the CPU-visible buffers at record time, so GPU outputs read as zero. The zoo's
   readback (zoo.md Slice 25) gives its own: Moss Kokiri 215 cells listed, 12221 instances kept by the task. A capture
   with the heads read back after the compute list would give the game's to match.
5. Record semantics of the grid files beyond the position bytes, and the unit record layout (only needed to check, the
   GPU parses them).
7. (slice 41; the records done in slice 42, section 8) The SsboNodeTree pool's slot order (0x490-byte NodeTree*/ImpostorInfo files at
   slots of 0x490, not in name order: Land_Plant_C_02 slot 1, Land_ShadowTemple_Plant_A_01 slot 3, ...; built under
   vegetation_res_lists_load 0x82c24db0, 12k instructions) and the UboShootLeafParam packing (0x80 id-offset table, then
   0x40-byte records from ResShootLeafUndergrowth (NumBone, NumLeaf, ScaleMin / Max) + ResShootLeaf + a bounding sphere).
   (slice 42, C from the capture) A pool slot's index is the node-tree id the records carry: UboShootLeafParam record
   word 0 low byte (Kokiri record 0 id 0x9d, record 1 0x3f, record 2 0x1d = slot 29, Land_HrlCity_Plant_A_03). 490
   slots of 0x490 (+0x420 bytes), 231 non-zero; identical files share a slot (Land_Plant_E_01 / _02 at 9). Not
   `murmur64a(name) mod 490 / 512` for the plain name or the file paths (tried). Where the ids are assigned is not
   found yet; vegetation_res_lists_load (12394 instructions) is too long for `re fn`, so it has to be read by its
   callees (f_82c04000 / f_82c04200 / f_82c04a00, the ubo_object_init / memcpy sites).
   (slice 44) Done for the node trees: slot i = ResNodeTreeShootLeaf member i, 256 + j = ResNodeTreeShootBranch member
   j, members in Pack/Foliage.pack order (3a). Open: the ImpostorInfo region (slots 384..488).
8. (slice 43) The LowTree / Ornament unit blocks' m5 param ids (section 3): assigned in registration order by
   `vegetation_shoot_param_register`; the order of the arrays at mgr+0xae8 / +0xb18 it walks is not traced. Next:
   find the writer of those arrays (the res manager's ShootBranch / ShootLeaf resource lists, probably filled while
   vegetation_res_lists_load reads the Res*List files), then the impostor and leaf type 2 / 3 dispatches can run
   (chain order in section 7; variations: impostor VFC 0 LowTree 16 / shadow 20, Ornament 0 / shadow 4; leaf STEP 0
   type 3 var 24, STEP 1 type 2 var 48, STEP 1 type 3 var 56). The ShootBranch block (gsys_user3) is still captured.
   (slice 44) Done: the ids are set indices in pack order (3a); the zoo builds both unit blocks and runs them through the
   draw list (Kokiri heads: LowTree {1548, 1, 1, 1548}, Ornament {73, 1, 1, 2310}, within the 2048 / 0x1000 clamps).
   Open: the impostor dispatches (not in vegetation_mesh_placement; probably cull_pass_calls_a / f_80583e70) and their
   VFC 0 keys, the leaf type 2 / 3 dispatches, the impostor draws, and the pool's impostor slots.
   (slice 45) Done: the impostor dispatches are `cull_dispatch_lists` 0x80583e70 (colour from cull_pass_calls_a
   0x80290ffc, the cascades' from cull_pass_calls_c 0x80583e0c; argument 3 bit 0 = IS_DEPTH_SHADOW; LowTree then
   Ornament, each when its file's flag / count is set ([scn+0x630] / +0x648, +0x678 / +0x690); indirect on the type's
   list, record 0 or +0x20). The leaf groups of types 2 / 3 are vegetation_mesh_placement's block B101 (0x80883fa4..
   0x80884420): STEP 0 type 3 on the LowTree list's record 1 with its own temp; STEP 1 type 2 on the Ornament list's
   record 1; STEP 1 type 3 on that temp. The three impostor drawers (section 8) are traced and drawn. The transition
   states are filled once by cull_scene_blocks_init with {0, -1, -1, 1.0} (0x80c6301c); the lie states are zeroed
   (0x80c62af0). Kokiri readback: LowTree list {1548, 1, 1, 1548 | 15, 1, 1, 45 | 1553, 1, 1, 1553}; impostor outputs
   ShootLeaf LowTree 6280, ShootBranch 1203, Ornament 2165 (clamps 0x10000 / 0x1000 / 0x1400); shadow lists per cascade
   0 / 642 / 9006 (LowTree leaves), 0 / 15 / 1209 (branches), 0 / 453 / 1544 (Ornament); LowTree leaf temp 302 (clamp
   0x4000); Leaf 56547 (clamp 0x37000), Stalk 14132 (0xa000). Open: the ImpostorInfo region of the pool (slots
   384..488; still the captured pool), the banc units (types 0 / 1: bound as empty headers). Resolved (deep RE): the impostor draws'
   gsys_user1 0x120681f00+0xc0 is the ambient record (exposure object +0xc0, ambient-probe.md 1), the same buffer as
   every Model's user1; the Blade and forest drawers are in section 8.
6. (slice 26) Moss in shade is near black because of the probe SH (I, strong). The mesh stage's Generic9 is the
   diffuse ambient: a Geomerics-style SH evaluation (0.162868, 0.2820948, env 0x384), multiplied by env 0x440. Its
   inputs are `gsys_user1` (the sky SH) and the probe SH through `gsys_user5`, a pointer table into the bkprb /
   bkprcb data. The zoo binds user5 as zeros. The env cube (slot 19) is specular only here, because env 0x440 = 1
   makes the diffuse-cube weight 0. See ambient-probe.md Open.
   (slice 27) Done: the zoo now builds the probe buffers from the files and binds their table as the moss's user5
   (light-probes.md; zoo.md Slice 27). The Deku moss in shade is lit by the probes. user3 is still zeros.
