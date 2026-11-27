# Terrain: stopgap sources and open questions

The zoo draws the terrain from the game's files with the game's TerrainGround programs (`hr/terrain.{h,cpp}`,
`hr/map.{h,cpp}`). It does the following:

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

`hr/terrain.cpp` computes the ranges, the `gsys_user0` rows and the leaf and cull tests as the game does, and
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
5. **The LOD program.** Read in the code; see "Recipe: the shader LOD class, the pass's tera view and the seam
   programs" below.
6. **The meshes.** `terrain_streams_create` sets up a stream of format 0x16 (RG32F) at stride 8 and one of format
   0x12 at stride 4; where the CPU writes the meshes is not found.

## Recipe: the shader LOD class, the pass's tera view and the seam programs

### How a pass reaches the terrain drawer (C)

1. `draw_shape` 0x8008f8e0 binds the shape's material with `draw_material_bind` (0x8008f92c). The program entry is
   slot ctx+0x62, or `binding+0x2c[ctx+0x39]` when ctx+0x62 is −1 (0x8008f938..0x8008f948). ctx+0x39 is the pass
   byte.
2. It takes the tera view index c = byte `[[[g_84eb0cf8]+0x68]+0x158 + 2·ctx+0x38]`, where ctx+0x38 is the render
   view. When c is −1, nothing is drawn (0x8008f9c0..0x8008f9e4).
3. It calls the deformable drawable's vfunc +0x30, `draw_deformable_model` 0x80435bc0, with a1 = c, but only when
   tera view entry c (`[scene+0x1e30]` + 0xf8·c) has +0xc6 == 1 (0x8008fa18).

`draw_deformable_model` binds no program of its own: it has no material-bind callee and does not write ctx+0x62. So
every tile or seam it draws uses the program that `draw_shape` bound for the pass slot.

### The shader LOD: the record's class (C)

Each terrain shape's material name (`[[[shape+0x68]+8]+8]`, read from name+2) sets which records the shape draws:

| Material name | Class mask | Address |
|---|---|---|
| `…NormalNear` | 1 | 0x80435e78 |
| `…NormalMiddle` | 2 | 0x80436994 |
| `…NormalFar` | 4 | 0x8043736c |
| `…ZOnly` | 1; only when the pass byte is 2 | 0x804369d8 |
| `…DegeneracyX`, `…DegeneracyY` | the seam lists (below) | 0x80437a20 |

A leaf record is drawn when `(mask >> (rec+5 & 3)) & 1` (0x804380fc). So the record's class bits are the shader
LOD: class 0 draws with the NormalNear material, class 1 with NormalMiddle, class 2 with NormalFar. That these
materials carry `o_terrain_shader_lod` 0, 1, 2 is I (material data). The program index also depends on the pass:
each material has one entry per pass slot, for example 48 (colour pass) and 51 (env cube) for lod 0 (I: from the
captures).

`tera_ground_node_test` 0x807fb000 writes the class when it records a node (0x807fbdc8..0x807fbffc). V is
view+0xc, so V+0xc is view+0x18:

1. When the node is not a leaf, or the selection flag is not 1, the class is 2 (0x807fbdf4). The flag (context
   +0x40 → +0x18) is bit 9 of word +0 of `tera_ground_select`'s argument 1 (0x807f79d8..0x807f79f8).
2. Otherwise, with d the node's near eye distance (the same d as the leaf and cull tests):
   c = 0 when d ≤ view+0x18, c = 1 when d ≤ view+0x20, else c = 2 (0x807fbddc..0x807fbdec).
3. c = max(c, view+0x39) (0x807fbfc4).
4. When c ≠ 2 and the far distance is greater than view+0x1c (c = 0) or view+0x24 (c = 1), c = c + 1, once
   (0x807fbfd0..0x807fbff8). The far distance is the farthest of the four corners at their own heights in the 3D
   branch (0x807fbc50..0x807fbcec), or the far corner in x and z in the 2D branch (0x807fb414..0x807fb430).

The thresholds are written by `tera_scene_view_setup` 0x80a39c40 for every view entry, and the LOD scale
view+0x55c does not scale them. W = scene+0x20 × scene+0x24 (root size × world scale); g_83e6115c is 499.0
(0x80a39cec..0x80a39d18, 0x80a39ddc, 0x80a39e14):

| Field | W > 499 | W ≤ 499 |
|---|---|---|
| view+0x18 (near end, class 0) | 32 | 60 |
| view+0x1c (far start, class 1) | 40 | 70 |
| view+0x20 (near end, class 1) | 300 | 300 |
| view+0x24 (far start, class 2) | 350 | 350 |

The minimum class view+0x39 = clamp(data+7 − view+0x37, 0, 2), where view+0x37 is the view's maximum level
(`tera_view_select` 0x80a3c460..0x80a3c488). view+0x37 = w24 − view+0x560 + 1 from the eye-height loop at
0x80a3c444..0x80a3c45c; `tera_scene_view_setup` sets view+0x560 = 2 and view+0x564 / +0x568 = 2.5 / 25. The loop's
terms are I (not fully read). The select context's levels are min = min(data+7, view+0x36) and max = min(data+7,
view+0x37) + w14 (0x807f796c..0x807f79b8); the writer of view+0x36 is U.

### The env cube's view and test

- **Selection (C).** A pass draws the selection (records and classes) of the tera view its render view maps to
  (step 2 above). `terrain_views_update` 0x8079d830 uses the same map, `[obj+0x158]`, per 0x830-byte render-view
  record (0x8079dc44..0x8079dc6c). For that tera view it passes the LOD scale 1.0, or clamp(G+0x50 / F+0x1dc,
  G+0x54, G+0x58) when F+0x268 bit 0 is set (F = record+0x18, F+0x1dc = tan(fovy / 2), G = `*g_84c9f1e8`;
  0x8079dc78..0x8079dc9c). `tera_scene_view_update` stores it at entry+0x18 only when (entry+0x10 & the frame bit)
  ≠ 0 (0x80a3ba94). The eye is entry+0x1c / +0x24, copied to +0x28 / +0x30 and passed to `tera_view_update`
  (0x80a3bb3c..0x80a3bb5c). The range factor (f10 × 0.75, for the stage named "Ground", 0x80a39d90) and the level
  limits are that view entry's.
- **Which tera view each pass draws (C, mirror_draw_26).** Every pass maps to tera view 0: the main pass (pass byte 0),
  the prepass (2), the env cube (7) and the cascades (8, cameras 5 / 6 / 7). So the cube draws the main view's
  selection and classes, tested again against each face's planes. The map's writer is not found.
- **The test runs per pass (C).** `draw_deformable_model` keeps one record mask per key
  `a1<<16 | ctx+0x38<<8 | ctx+0x63` plus the stamp F+0x46c (0x80436038, 0x80436120). On a miss it calls
  `tera_view_mask_build` 0x8043d720 (0x80436d10) with these arguments:
  - F, the camera record `[[ctx+0x18]+0x18] + 0x480·ctx+0x63 + 0x60`: its planes and box;
  - the cascade flag, set when the pass byte is 8;
  - O, entry[a1]+0xd0 when the pass byte is 0 or 3 (0x80435fe0), else 0;
  - s0, `[G+0xf00]` when the pass byte is 7, else −1.0.

- **The env cube's test (C, mirror_draw_28..30).**
  - The game draws one cube face per frame, in the order +x, −x, +y, −y, +z, −z. Each face uses camera 0 of the
    cube's render view, so ctx+0x63 is 0 for every face. The record holds that frame's face, and the mask is built
    again for each face.
  - `tera_view_mask_build` builds the planes with `f_8043e080` (bl at 0x8043d880) and s0 as its far argument
    (0x8043e080..0x8043e184):
    - a1+1 = (s0 < 0) turns on the box pre-test against F+0x250..+0x264;
    - when s0 = 0, the far plane is left out (5 planes);
    - when s0 > 0, the far plane is at s0;
    - when s0 < 0, the far plane is F's far, F+0x1cc.
  - For the cube, s0 = `[G+0xf00]`, which is 1000 in the HF run. So a face tests its side planes and near 0.1
    against a far plane at 1000, with no box pre-test. F's own far (45) applies to the cube's other drawables, not to
    the terrain.
  - With these planes, hr's HF cube face 1 holds 5 / 34 / 30 tiles of class 0 / 1 / 2, as the game's face 1 does
    (programs 51 / 27 / 3).
  - The main view's mask is built by `f_83a741c0` (lr 0x83a74380) with F near 0.1, far 25000, fovy 0.873, and
    O = `entry+0xd0`, which is set (w[O] 0x7801, f[O+0x6a0] 5.28, b[O+0x6df] 0). The cascades' masks are built
    by the same caller, with O = 0.

### The seam programs (C)

- The seam materials are `…DegeneracyX` (list stage+0xc0) and `…DegeneracyY` (list stage+0xb0), with no LOD in the
  name (0x80437424..0x80437a20, 0x80436af0..0x80436b04).
- Each seam shape draws every gated seam of its list with the one program `draw_shape` bound for the pass slot.
  There is no per-seam program choice, so the program depends on the pass, not on the seam type or the neighbour's
  class. The pairs in "The seams the zoo does not draw" (prepass / colour) are those per-pass entries; the env cube's
  pass uses programs 4 (`hiatus_y`) and 5 (`hiatus_x`) (I: from the captures).
- A seam is drawn when both bordering records (seam+8 and seam+0x10) are leaves (+5 bit 3) and visible (the even
  mask bit) (0x8043ad2c..0x8043ad70). The drawer compares no level or class.
- The class changes only data: the row stage+0x330 + 0x10·class of the bordering tile goes to `gsys_user1`
  +0x40 / +0x48, and stage+0x364 then replaces +0x40 (0x8043b4d0..0x8043b4f0).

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
`tera_normalmap_resource_draw` 0x809f1e10, binds program `[[[[g_84c9f1e8]+0x78]+0x750]+8]+0x10` (entry 7 of the tera_common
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

### Recipe: which seams are made (C)

`tera_ground_select` 0x807f75e0 builds the two seam lists after its walk (0x807fa500..0x807faa18). The records are
the walk's (0x80 bytes apart in the list at G+0xa8, count G+0xa0); `tera_ground_node_test` writes +0x40 / +0x44 and
clears the neighbour links +0x58 / +0x60 / +0x68 / +0x70, which the walk then sets (0x807f94xx..0x807f98xx). For each
record R in list order:

1. Stop at the first record whose level b`[R+4]` is 0. Skip R unless it is a leaf (b`[R+5]` bit 3).
2. For each neighbour N in the order +0x58, +0x60, +0x68, +0x70, skip it when it is null or has R's tile
   (`[N+0x28]` = `[R+0x28]`). Let A(X) = b`[[X+0x28]]` & 0xf (the tile's level), H(X) = b`[X+5]` bit 2, and
   start(L) the walk's range start of level L (the stage's vfunc +0x28 table).
3. Make no seam when (N.level = R.level and A(N) = A(R)), or (N.level + H(N) = R.level + H(R) and f`[N+0x40]` <
   f`[R+0x40]`).
4. Otherwise, when f = G'+0x14 / h`[T+2]` ≤ f`[N+0x24]` and A(N) ≤ A(R): with i = |N.level + A(R) − A(N) − R.level|,
   make no seam when i = 0, or when i = 1 and N.level = R.level and start(R.level) > f`[R+0x44]`. In every other case
   make the seam.
5. The seam is 0x20 bytes: +0 the type, +4 h the index (both lists' counts so far), +8 R, +0x10 N, +0x18 0 (the block,
   set when first drawn). Type 0 (+0x58) and type 3 (+0x70) go to the Y list (stage+0xb0), type 1 (+0x60) and type 2
   (+0x68) to the X list (stage+0xc0).

`f_807fae40` then sorts each list (not read).

### Recipe: a seam's `gsys_user1` (C)

`draw_deformable_model` writes it when the seam is first drawn (0x8043b36c..0x8043b8xx). With s = f`[R+0x10]`, the
centre (cx, cz) = f`[R+8]`, f`[R+0xc]` and h = s / 2:

| Type | +0x00..+0x0c | +0x30..+0x3c |
|---|---|---|
| 0 | (s, 1, cx − h, cz − h) | (R+0x48, R+0x4c, R+0x48, R+0x4c) |
| 1 | (1, s, cx − h, cz − h) | (R+0x48, R+0x48, R+0x50, R+0x50) |
| 2 | (1, s, cx + h, cz − h) | (R+0x4c, R+0x4c, R+0x54, R+0x54) |
| 3 | (s, 1, cx − h, cz + h) | (R+0x50, R+0x54, R+0x50, R+0x54) |

The rest is R's, as a tile's: +0x10 the level, +0x14 the stage's u32 +0x374, +0x18 / +0x1c the level's range row
+0x238 / +0x23c, +0x20..+0x2c the 16 bytes at the stage's +0x378 (R+5 bit 2 clear) or +0x388 (set), +0x40 / +0x48 the class row (R+5 bits
0..1) with +0x40 then the stage's +0x364, and +0x50..+0x5c (1 / s, 1 / s, 0.5 − cx / s, 0.5 − cz / s). The two bordering
records' texture rows follow: the first (N for types 0 and 1, else R) at +0x60 and the per-kind rows from +0x70, the
second at +0xd0 and from +0xe0.

hr's terrain walk (`STOPGAP(terrain-lod)`) has no records with these fields, so hr draws no seams yet.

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
- Which tera view the env cube's render view maps to (see "The env cube's view and test" above; the game draws 55
  tiles in a Kokiri face, 88 in a Deku face).
