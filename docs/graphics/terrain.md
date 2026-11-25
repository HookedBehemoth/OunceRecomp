# Terrain: stopgap sources and open questions

The zoo draws the terrain from the game's files with the game's TerrainGround programs (`zoo/render/terrain.{h,cpp}`,
`zoo/scene.{h,cpp}`). It does the following:

- reads `TerrainSceneName` and the terrain actors;
- parses the `.tscb` and the TARB tiles (the block-linear GPU parts, deswizzled);
- makes the normal map on the CPU;
- builds the grid meshes and the `gsys_user0` / `gsys_user1` blocks;
- draws the prepass (zonly 2 and program 54), the colour pass (48 / 24) and the cube programs.

`tools/dump/tera.py`, `terrain_mesh.py` and `terrain_select.py` read the same formats. This page keeps the sources behind
the terrain STOPGAP tags, the seams the zoo does not draw, and open questions.

Marks: C = read in the code, the IR or the bytes; I = inferred; U = unknown.

Captures: `work/oot/runs/sample_kokiri_day`, `terrain_mesh_kokiri` (the same overlay with the mesh bytes),
`sample_hyrulefield_child`, `sample_hyrulefield_adult`, `sample_kakariko_child`, `sample_dekutree`, `s28_dekutree`.

## STOPGAP(terrain-lod): ranges and tile selection

The zoo selects tiles with a CDLOD model that reproduces four captures. The game's CPU selection code is not read.

**Ranges (C, the `gsys_user0` 0x10a0 rows in all four captures):**

- The render quadtree's root is the scene's square: side W = root_size × world_scale, centred on the origin. Level L
  has nodes of side W / 2^L.
- The leaves are 15.625 m, so the max level is log2(W / 15.625): Kokiri 6, Kakariko 7, Hyrule Field 8. This is not
  the area quadtree's depth.
- end_L = 2.25 × W / 2^L for L ≥ 1; end_0 = 4 × end_1 (Kokiri 4500, 1125, 562.5, ...).
- start_L = end_L × 14 / 17 for L ≥ 1; start_0 = end_1.
- Neither 2.25 nor 14/17 is in the image as a float. They may be parameters or `fmov` immediates (U).

**Selection (I; checked on terrain_mesh_kokiri, sample_hyrulefield_child, sample_hyrulefield_adult,
sample_kakariko_child).** The node's box is `[x0, x0+s] × [lo, hi] × [z0, z0+s]`, with lo..hi the height range of the
deepest tscb area with a height file that contains the node.

```
select(node, L):                                   # returns "handled"
  if no height area contains node: return true
  if dist(camera, box) > end_L: return false       # the parent draws this quarter
  if box outside the frustum: return true
  if L == max or dist(camera, box) > end_{L+1}:
      draw node whole: 32 grid, size s, level L; return true
  for each child quarter c:
      if not select(c, L + 1):
          draw c with the 16 grid at level L (size s/2)
  return true
```

- Every non-seam tile the game drew is predicted (position, size, level, grid): Kokiri 18 of 18; Hyrule Field child
  and adult all; Kakariko all of the main scene.
- The model also predicts 19-30 tiles a frame the game does not draw. They pass the box and frustum tests. Some other
  cull removes them: occlusion (the frame-start 256×144 pass has 58 query draws) or an unmodelled test (I).
- The zoo has no frustum test: tiles behind the eye are drawn too.
- **The LOD program.** LOD 0 (`c03eaa16b910a708`) goes to max-level tiles whose centre is within about 28.95 m
  horizontally, the leaf level's morph start (I). Observed: LOD 0 at ≤ 27.5 m, LOD 1 at ≥ 29.5 m in all four captures.
  The distance to the box does not separate them (Kokiri LOD 1 at 19.5 m, Hyrule Field LOD 0 at 18.5 m).

To close it: read the tera library's selection around `f_80a320e0`. `terrain_streams_create` sets up a stream of
format 0x16 (RG32F) at stride 8 and one of format 0x12 at stride 4; where the CPU writes the meshes is not found.

## STOPGAP(terrain-material): the material block c5

The colour programs' `gsys_material` (c5, 976 bytes) is not found in the files. The zoo writes the archive's
defaults with the captured words that differ (`kMaterialLod0` / `kMaterialLod1`). They are the same in
sample_dekutree, sample_kokiri_day, sample_hyrulefield_child and sample_kakariko_child. Among them c5[0x368] = 0.05 is
FS 48's soft-edge width: alpha = sat((linear scene depth − fragment distance) / c5[0x368]) (C, IR). To read it from a
capture: `blk.py <run> c03eaa16b910a708`, u5.

## STOPGAP(terrain-fade): `gsys_user1` +0x48 / +0x4c

A distance fade sat(d × a + b) that scales env 0x224 × SH0 in the VS: the bake against the probe (C, IR). Captured
values:

| Capture | a, b | Range |
|---|---|---|
| sample_kokiri_day | 1/27, −5/27 | 5 → 32 m |
| sample_dekutree | 1/55, −5/55 | 5 → 60 m |

The source is U. The zoo picks by the scene's name.

## STOPGAP(terrain-morph-y): `gsys_user1` +0x30

The four corner heights of the morph distance (the VS bilerps them by the grid uv). Every capture holds the camera's
y in all four, so the morph distance is horizontal (I). The writer is U.

## STOPGAP(terrain-bake-category): adult or child bake files

bake_ao and bake_gi exist per area as `<area>.adult.bake_*.extm` and `<area>.child.bake_*.extm`. The Deku Tree also has
plain, `.reverse.` and `.dream.` files, and its `.child.` files of `InsideTheDekuTree_03` are all zero. The child files
match the Kokiri child capture byte for byte (C). The zoo picks by GameBancParam `TerrainSceneCategoryForBake`: child
maps 3784557986, HyruleField_Adult 3748694268, none for the Deku Tree (plain files first). The hash → variant map is I;
the code that picks the file is not read.

## STOPGAP(terrain-normal-k): the normal map constant

`terrain_normal_map` uses k = 2 × `cTextureInfo.z` = 1/1040 (c3[0x48] of `gen_normalmap`). This value is fitted
against five captured normal maps (every texel within 1, 77-86 % exact); the best k per tile is 0.000962-0.000963 for
area levels 3-5 (I). The game draws `gen_normalmap` (`tera_common.sharcb` variation 0, VS `b82e1e8f2efb9d5b`, FS
`4a0bcdc7f43821ff`) at tile load, outside the dumped frame. To close it: find the writer of its c3 block
(`cTextureInfo`).

## The seams the zoo does not draw

The `tera_render_hiatus_x` / `_y` programs draw seam strips (C, byte for byte from `terrain_mesh_kokiri`; generator
`terrain_mesh.py hiatus`):

- 66 vertices, 190 indices: 32 separate quads, each followed by `0xffff, 0xffff` except the last.
- `hiatus_y` (`1aea2d8205bb6a0e` prepass, `d8fb2215aaaa28fe` colour, LOD 2): vertices `(i/32, 0), (i/32, 1)`; quad i
  is `2i+2, 2i, 2i+3, 2i+1`.
- `hiatus_x` (`3b09769bed11c369` prepass, `413ef39aea7f63f6` colour): vertices `(0, i/32), (1, i/32)`; quad i is
  `2i, 2i+2, 2i+1, 2i+3`.
- Their `gsys_user1` differs from a tile's: +0x00 / +0x04 = (length, 1) or (1, length); +0x08 / +0x0c the seam's
  start corner; +0x58 / +0x5c two small integers ((2, 5), (3, 5), (2, 1), (1, 0); not decoded).

Open: the placement (seams were drawn between equal levels as well as unequal ones; Kokiri below the LOD-0 tiles at z
= −62.5), the +0x58 / +0x5c words, and how the hiatus VS uses the second coordinate.

## Open questions

- The CPU copy part of the height and custom tiles (270,400 bytes, not linear texels).
- `gsys_user0` 0x50..0x9f: (0, 100000, 0, 1), (0.01, 100, 40, −4000), (19.004, 0.0042, 0.5042, 0.9916), (1, 50, 0, 0)
  in Kokiri; not read by programs 48, 24, 54 or zonly 2.
- `gsys_user0` +0x10 .x / .z (captured as twice the actor's x / z): not read by those programs either.
- The CPU code that records the LOD-0 tile's two prepass draws (terrain_zonly 2 and program 54). The depth funcs are
  the render job's (`render_job_record` 0x80084de0, the depth block 0x80086054..0x800860f8).
- `KokiriForest_01_sub.tscb` (114 areas; not drawn in the Kokiri capture) and `InsideTheDekuTree_B01.tscb` (not used
  by the Deku actors).
- The link from `TerrainSceneName` to the load: `f_80a06fa0` formats `"%s/%s.tscb"` with `"TerrainArc"` (I).
- tscb header +0x08 (1) and area +0x40 (1), +0x64 (4; I: the child count).
- The terrain job's cull in the env cube faces (the game draws 55 tiles in a Kokiri face, 88 in a Deku face).
