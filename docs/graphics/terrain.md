# Terrain: stand-ins and open questions

How the game's terrain works is in [tera](../../libs/docs/tera.md). hr draws it from the game's files with the game's
programs (`hr/terrain.{h,cpp}`, `hr/map.{h,cpp}`); `tools/dump/tera.py`, `terrain_mesh.py` and `terrain_select.py` read
the same formats. This page keeps the sources of hr's stand-ins.

Marks: C = read in the code or the bytes; I = inferred; U = unknown. Captures: `sample_kokiri_day`,
`terrain_mesh_kokiri`, `sample_hyrulefield_child`, `sample_hyrulefield_adult`, `sample_kakariko_child`,
`sample_dekutree`, `s28_dekutree`.

## STOPGAP(terrain-lod): ranges and tile selection

`hr/terrain.cpp` computes the ranges, the `gsys_user0` rows and the tests as the game does. Not certain:

1. f × f10 = 0.75 (captures). Either f10 = 0.75 and f = 1 (byte `[g_84e5e258]+0x2e9` ≠ 0), or f10 = 1.5 and f = 0.5. The
   byte's writer is not found. The scene words behind f (`[g_84c9f1e8]` +0x50..+0x58) are U.
2. The level limits: hr takes 0 and none. libs has the eye-height rule (`SelectLevelByHeight`), hr does not run it.
3. hr's walk is a model of the game's. It finds every tile the game drew in four captures, plus 19 to 30 tiles a frame
   the game does not draw (I: occlusion or the frustum). libs `GroundSelect` is the game's walk; hr does not run it yet.

## Recipe: the shader LOD class, the pass's tera view and the seam programs

Moved to [tera](../../libs/docs/tera.md). Two parts of it:

**The shader LOD: the record's class.** `ClassifyRecordDistance`; hr's `STOPGAP(terrain-class)` takes the minimum class
as 0, draws class 2 with the class-1 programs, and samples the corner heights unfiltered.

**How a pass reaches the drawer (C).** `draw_shape` 0x8008f8e0 binds the material; the tera view index is byte
`[[[g_84eb0cf8]+0x68]+0x158 + 2·ctx+0x38]` (−1: nothing is drawn). It then calls the drawable's vfunc +0x30, if the
view's entry has +0xc6 = 1. So every tile uses the program that `draw_shape` bound for the pass slot.

**The env cube's view and test (C, mirror_draw_26, 28..30).** The game draws one face a frame, +x, −x, +y, −y, +z, −z. A
pass keeps one tile mask per key `a1<<16 | ctx+0x38<<8 | ctx+0x63` and stamp F+0x46c. The mask is built with camera
record `[[ctx+0x18]+0x18] + 0x480·ctx+0x63 + 0x60`; the far argument s0 is `[G+0xf00]` for pass byte 7, else −1. With s0
< 0 the box test runs and the far plane is F's (25000 in the main view); with 0 there is no far plane; else s0 is the
far plane. The cube's s0 is 1000, so F's own far (45) does not apply. hr's HF face 1 then has the game's 5 / 34 / 30
tiles by class. The main view's mask: near 0.1, fovy 0.873, O = `entry+0xd0` set (w[O] 0x7801, f[O+0x6a0] 5.28,
b[O+0x6df] 0). The cascades' masks have O = 0.

## STOPGAP(terrain-material): the material block c5

The colour programs' `gsys_material` (976 bytes) is not found in the files. hr writes the archive's defaults with the
captured words that differ (`kMaterialLod0` / `kMaterialLod1`; equal in four samples). c5[0x368] = 0.05 is FS 48's
soft-edge width. Read it from a capture with `blk.py <run> c03eaa16b910a708`, u5.

## STOPGAP(terrain-fade): `gsys_user1` +0x48 / +0x4c

The bake-to-probe fade sat(d × a + b) in the VS (C). Kokiri a = 1/27, b = −5/27 (5 → 32 m); Deku 1/55, −5/55 (5 → 60 m).
The source is U; hr picks by the scene's name. (libs `SceneViewSetup` sets the first class range to start at 5: I the
same 5.)

## STOPGAP(terrain-morph-y): `gsys_user1` +0x30

The corner heights of the morph distance (the VS blends them by the grid uv). Captures hold the camera's y in all four,
so the morph is horizontal (I). libs writes the record's `corner_heights` there; why they equal the eye's y is U.

## STOPGAP(terrain-bake-category): adult or child bake files

`tera_scene_game_setup` 0x82ee2d80 takes the file variant from the component +0x50 (libs `GameSceneSetup`). The files
are `<area>.adult.bake_*.extm` and `<area>.child.bake_*.extm`; the Deku Tree also has plain, `.reverse.` and `.dream.`
files, its `.child.` files of `InsideTheDekuTree_03` are all zero. The Kokiri child capture matches the child files byte
for byte (C). hr picks by `TerrainSceneCategoryForBake`: child maps 3784557986, HyruleField_Adult 3748694268, none for
the Deku Tree (plain first). The hash → file map is I.

## The normal map

See [tera](../../libs/docs/tera.md) and `hr`'s `NormalmapCpu`. `gen_normalmap`: VS `b82e1e8f2efb9d5b`, FS
`4a0bcdc7f43821ff`; the FS reads four heights, n = (dx, dy, 2 × c3[0x48]) normalized × 0.5 + 0.5, dx = (h00 − h10) +
(h01 − h11), dy = (h00 − h01) + (h10 − h11). Block 4 (`cTextureInfo`) is {0, N, 1 / (s × N), 0} (N = 260).
`STOPGAP(terrain-normal-k)`.

## The seams the zoo does not draw

hr's walk has no seam records. The programs (from `terrain_mesh_kokiri`, `terrain_mesh.py hiatus`): 66 vertices, 190
indices (32 quads, each but the last followed by `0xffff, 0xffff`). `hiatus_y` (`1aea2d8205bb6a0e` prepass,
`d8fb2215aaaa28fe` colour): vertices `(i/32, 0), (i/32, 1)`, quad `2i+2, 2i, 2i+3, 2i+1`. `hiatus_x`
(`3b09769bed11c369`, `413ef39aea7f63f6`): vertices `(0, i/32), (1, i/32)`, quad `2i, 2i+2, 2i+1, 2i+3`. The env cube
uses programs 4 and 5 (I). Which seams are made and their blocks: `tera::GroundSelect`, `SeamBlockWrite`.

## Open questions

- The CPU copy of height and custom tiles in captures (270,400 bytes, not linear texels).
- `gsys_user0` 0x50..0x9f (0, 100000, 0, 1), (0.01, 100, 40, −4000), (19.004, 0.0042, 0.5042, 0.9916), (1, 50, 0, 0) in
  Kokiri and +0x10 x / z (twice the actor's); programs 48, 24, 54 and zonly 2 do not read them.
- The job code that records the LOD-0 tile's two prepass draws (zonly 2, program 54).
- `KokiriForest_01_sub.tscb` (114 areas, not drawn) and `InsideTheDekuTree_B01.tscb` (unused by the Deku actors);
  `f_80a06fa0` formats `"%s/%s.tscb"` with `"TerrainArc"` (I).
- Where the CPU writes the grid meshes (`terrain_streams_create`: RG32F stride 8 and one stream of stride 4).
