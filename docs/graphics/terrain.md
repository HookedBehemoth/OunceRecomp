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

`zoo/render/terrain.cpp` computes the ranges, the `gsys_user0` rows and the leaf and cull tests as the game does, and
cites the game functions (`tera_lod_ratios`, `tera_view_set_size`, `tera_lod_ranges_scale`, `tera_ground_select`,
`tera_ground_node_test`). The scene setup is `tera_scene_init` 0x80a38800 and `tera_scene_load_tscb` 0x80a34fa0; the
per-view setup is `tera_scene_view_setup` 0x80a39c40, `tera_view_init` 0x80a39ff0 and `tera_view_ranges_update`
0x80a3a1f0; the per-frame LOD scale is `tera_scene_view_update` 0x80a3ba20 → `tera_view_update` 0x80a3bbd0 (C).

Still open:

1. **The f × f10 product (U).** The Ground stage's range base is 2W × f10 × 0.75 × f, where f is view +0x55c, the
   per-frame LOD scale. The captures pin f × f10 = 0.75. Two readings give the same floats:

   | Reading | f10 | f |
   |---|---|---|
   | `[g_84e5e258]+0x2e9` != 0 | 0.75 | 1 |
   | `[g_84e5e258]+0x2e9` == 0, W ≤ 8000 | 1.5 | 0.5 |

   The byte's writer is not found (a store in `f_80b22f00` at +0x1000+0x2e9 is another object). f is 1 by default,
   or clamp(G +0x50 / `[e+0x18]`+0x1dc, G +0x54, G +0x58) when `[e+0x18]` +0x268 bit 0 is set, with e the
   0x830-byte render-view record of `f_8079d830` and G = `*g_84c9f1e8`; those values are U.
2. **The context's minimum and maximum levels (U).** `tera_ground_node_test` makes a node a leaf when k ≥ the
   minimum and d > tera end_k, or k > the maximum. The zoo takes 0 and none.
3. **The node distance (I).** d is 3D to the node's box with its height range when the area has height data, else
   2D in x, z (the branch at 0x807fb394). Which height range the box uses is not read; the zoo takes the deepest
   tscb area with a height file.
4. **The child walk, the quarters and the frustum (U).** The walk is breadth-first over two work lists
   (`tera_ground_select` from 0x807f7b00). How it recurses, when a quarter is drawn by its parent with the 16 grid,
   and the frustum test are not read. The zoo's CDLOD model predicts every non-seam tile the game drew in four
   captures, plus 19-30 tiles a frame the game does not draw (I: occlusion, the frame-start 256×144 pass with 58
   query draws, or a test not modelled). The zoo has no frustum test.
5. **The LOD program (I).** LOD 0 (`c03eaa16b910a708`) goes to max-level tiles whose centre is within the leaf
   level's morph start horizontally (about 28.95 m); observed LOD 0 at ≤ 27.5 m and LOD 1 at ≥ 29.5 m in all four
   captures. The game's rule is not read.
6. **The meshes.** `terrain_streams_create` sets up a stream of format 0x16 (RG32F) at stride 8 and one of format
   0x12 at stride 4; where the CPU writes the meshes is not found.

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

`terrain_normal_map` uses k = 1/1040, fitted against five captured normal maps (every texel within 1, 77-86 % exact;
the best k per tile is 0.000962-0.000963 for area levels 3-5). The game draws `gen_normalmap` (`tera_common.sharcb`
variation 0, VS `b82e1e8f2efb9d5b`, FS `4a0bcdc7f43821ff`) at tile load, outside the dumped frame.

**The FS (C, SPIR-V).** It reads four height texels (offsets (0,0), (1,0), (0,1), (1,1)), and writes
n = (dx, dy, 2 × c3[0x48]) normalized, × 0.5 + 0.5, with dx = (h00 − h10) + (h01 − h11) and dy = (h00 − h01) +
(h10 − h11). So k = 2 × c3[0x48].

**The writer (C).** `tera_normalmap_draw` 0x809f1e80, called by the NormalMapResource vfunc +0x40
`tera_normalmap_resource_draw` 0x809f1e10, binds program `[[g_84c9f1e8]+0x3c0]+0x750` (entry 7 of the tera_common
table 0x84c78418: `gen_normalmap`). It writes each of the program's six uniform blocks as one 16-byte inline update,
and `tera_common_programs_init` 0x80b6c8a0 names block 4 `cTextureInfo` (0x80b6ea34). Block 4's vec4 is
{0, N, 1 / (s × N), 0} (C, 0x809f2138..0x809f218c, 0x809f2884). That it lands at c3[0x40..0x4c] (16 × the block
index) is I: the header words are not decoded, but c3[0x48] is the only c3 word the FS reads.

- N = max(u16 at input +0x40, 1): the input texture's width (the same field sizes the output's temporary,
  0x809f26bc).
- s = the resource's +8. The NormalMapResource constructor (`tera_resource_create` 0x80a366c0) sets 1.0;
  `tera_scene_load_tscb` then copies scene +0x2c into every NormalMapResource (0x80a35a58..0x80a35a8c). Scene +0x2c
  is 1.0 from the scene constructor `tera_scene_ctor` 0x80a31e80, and the tscb's float at file +0x40 replaces it only
  when > 0 (0x80a35118..0x80a35138). The float is 0 in all 25 OoT tscb files (C), so s = 1.
  (`f_83a75060`, an XML scene loader, sets the same from `normal_precision_scale`; not on the tscb path.)

So k = 2 / (s × N), with s = 1 by the code.

**The capture (C, sample_kokiri_day texdump).** The input is the 260² R32F height tile, and its values equal the
zoo's heights: img1850 / 1879 / 1887 / 1915 / 1927 each pair with one 9-level RG8 normal map (img1903 / 1905 / 1906
/ 1954 / 1955), and k = 1/1040 reproduces 85-92 % of their texels exactly and all within 1, while k = 2/260 does not.
So s × N = 2080 = 8 × 260 in the game, against s = 1 and a 260-wide input by this reading.

Open (U): one of the two readings is wrong. Either the u16 at input +0x40 is not the texture's width (the input
object is `[[list entry]+8]+0x2d0`, and +0x40..+0x68 is a 0x28-byte block copied whole; its layout is not read), or
something else writes NormalMapResource +8 or scene +0x2c (no other writer found in 0x80a30000..0x80a40000; no
`fmov #8.0` feeds a +8 / +0x2c store anywhere). To close it: read who fills the input object at +0x2d0 (its +0x40).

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
