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

The zoo selects tiles with a CDLOD model that reproduces four captures. The game's ranges are now read (C below). Its
node walk is read only in part.

Names used here:

- *scene*: the tera scene (`tera_scene_init` 0x80a38800, 0x3450 bytes). Its views are an array of 0xf8-byte entries
  (count +0x1e28, base +0x1e30).
- *view*: the object at view entry +8.
- *stage*: an entry of the view's list (count +0xf0, base +0xf8). The terrain's is the "Ground" stage (vtable
  0x84c77a20).
- W = scene +0x20 × scene +0x24 = tscb root_size (hdr +0x58) × world_scale (hdr +0x10), as the loader
  `tera_scene_load_tscb` 0x80a34fa0 copies them (C).

### The ranges (C)

`tera_lod_ratios` 0x80a3c0d0 (m, 0.5, out) fills 16 levels (k = 0..15):

- end_k = 0.5^k.
- start_15 = 0, then start_k = start_{k+1} + m × (end_k − start_{k+1}).

m is view +0x3c = 0.7 (`tera_view_init` 0x80a39ff0; nothing else writes it). Away from k = 15, start_k / end_k
tends to 2m / (1 + m) = 14/17. At level 7 the difference is under 1e-7.

`tera_lod_ranges_scale` 0x80a3bfc0 (f, r, ratios) writes r +8 + 8k = f × r[0] × start_k and r +0xc + 8k =
f × r[0] × end_k. The stage's range struct is stage +0x18 (vfunc +0x20 `0x807fae20`; vfunc +0x28 calls it). The
parts of r[0] (C, `tera_scene_view_setup` 0x80a39c40 and `tera_view_set_size` 0x80a3a2d0):

1. `tera_view_set_size` sets the stage's r[0] = 2W and r[4] = 16.
2. `tera_scene_view_setup` multiplies the Ground stage's r[0] by f10 × 0.75 and sets r[4] = 16 again. f10 is:

   | Mode | W ≤ 8000 | W > 8000 |
   |---|---|---|
   | x2 == 1 | 1.5 | 2.5 |
   | x2 != 1 | 0.75 | 0.75 |

   Its callers pass x2 = (`[g_84e5e258]+0x2e9` == 0). The byte's writer is not found (U).
3. `tera_view_ranges_update` 0x80a3a1f0 then recomputes the ranges with f = view +0x55c.

View +0x55c defaults to 1. Each frame `tera_scene_view_update` 0x80a3ba20 → `tera_view_update` 0x80a3bbd0 sets it to
the view entry's +0x18. The caller `f_8079d830` passes the following (C):

- 1 by default.
- When `[e+0x18]` +0x268 bit 0 is set: clamp(G +0x50 / `[e+0x18]`+0x1dc, G +0x54, G +0x58). Here e is the
  caller's 0x830-byte render-view record (0x8079dc30..0x8079dc9c) and G = `*g_84c9f1e8` (values U).

So tera end_k = f × f10 × 0.75 × 2W × 0.5^k. The four captures need f × f10 × 0.75 = 0.5625, that is
end_k = 1.125 W / 2^k. That holds for f = 1 with x2 != 1, or for f = 0.5 with x2 == 1. Which one applies is U.

### The `gsys_user0` rows (C)

The Ground stage's per-frame update (vfunc +0x40, `tera_ground_select` 0x807f75e0, 0x807faa24..0x807faaa8) builds
16 rows at stage +0x230. The block's LOD rows at 0x10a0 + 16 L are these rows:

- Row 0 = {e, 4e, 1 / (3e), 1/3}, with e = tera end_0.
- Row L ≥ 1 = {start_{L−1}, end_{L−1}, 1 / (end − start), start / (end − start)}. This is the tera range one level up.

This gives the captured rows: start_0 = end_1 (row) = 1.125 W, end_0 = 4.5 W, and end_L = 2.25 W / 2^L for L ≥ 1.
Tera level k is node level k: the root node's size is W (0x807f7a80). So the zoo's end_{L+1} is the game's tera end_L.

### The node test (C in `tera_ground_node_test` 0x807fb000, 0x807fbbe8..0x807fbd04; the stack-context mapping is I)

The walk is breadth-first over two work lists (0x807f7b00 on). The root record is at (x, z) = world_scale ×
(scene +0x18, +0x1c) + (scene +0x30, +0x38), with size W (0x807f7a74..0x807f7ac8).

For a node of size s at level k, d is the distance from the eye to the node. It is 3D to the box with the height
range when the area has height data, else 2D in x, z (the branch at 0x807fb394). The node is a leaf when any of these
holds:

- s < r[4] (16 m);
- k ≥ the context's minimum level and d > tera end_k;
- k > the context's maximum level.

A leaf's draw record gets flag 8. Flag 4 is set when k > 0 and d > tera end_{k−1}.

The node is culled (return 1) when d > view +0x10. view +0x10 defaults to 40000 (`tera_view_init`); the setup copies
it.

How the walk recurses into children, the 16-grid quarters and the frustum test is not yet read (U). This is the rest
of `tera_ground_select` and `tera_ground_node_test`.

**The zoo's selection model (I; checked on terrain_mesh_kokiri, sample_hyrulefield_child, sample_hyrulefield_adult,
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

To close it: read the rest of `tera_ground_select` / `tera_ground_node_test` (the child walk, the quarters, the
frustum and occlusion tests) and the writer of `[g_84e5e258]+0x2e9`. `terrain_streams_create` sets up a stream of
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
