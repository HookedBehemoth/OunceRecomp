# Terrain: open questions

How the game's terrain works is in [tera](../../libs/docs/tera.md): `GroundSelect` (the walk), `DrawView::Select`
(`SelectLevelByHeight`), `ClassifyRecordDistance`, `SeamBlockWrite`, `GameSceneSetup` (the bake files' variant),
`SceneViewSetup` (the class ranges and fade, `gsys_user1` +0x48 / +0x4c). `tools/dump/tera.py`, `terrain_mesh.py` and
`terrain_select.py` read the formats. This page keeps facts the code does not show and open questions.

Marks: C = read in the code or the bytes; I = inferred; U = unknown.

## STOPGAP(terrain-lod): ranges and tile selection

The game's walk is `tera::GroundSelect`; `tools/dump/terrain_select.py` checks a model of it against a capture's tiles.
Still open: f × f10 = 0.75 (captures). Either f10 = 0.75 and f = 1 (byte `[g_84e5e258]+0x2e9` ≠ 0), or f10 = 1.5 and
f = 0.5. The byte's writer is not found; the scene words behind f (`[g_84c9f1e8]` +0x50..+0x58) are U.

## How a pass reaches the drawer (C)

`draw_shape` 0x8008f8e0 binds the material; the tera view index is byte `[[[g_84eb0cf8]+0x68]+0x158 + 2·ctx+0x38]` (−1:
nothing is drawn). It then calls the drawable's vfunc +0x30, if the view's entry has +0xc6 = 1. So every tile uses the
program that `draw_shape` bound for the pass slot.

**The env cube's view and test (C, mirror_draw_26, 28..30).** The game draws one face a frame, +x, −x, +y, −y, +z, −z. A
pass keeps one tile mask per key `a1<<16 | ctx+0x38<<8 | ctx+0x63` and stamp F+0x46c. The mask is built with camera
record `[[ctx+0x18]+0x18] + 0x480·ctx+0x63 + 0x60`; the far argument s0 is `[G+0xf00]` for pass byte 7, else −1. With s0
< 0 the box test runs and the far plane is F's (25000 in the main view); with 0 there is no far plane; else s0 is the
far plane. The cube's s0 is 1000, so F's own far (45) does not apply. The main view's mask: near 0.1, fovy 0.873, O =
`entry+0xd0` set (w[O] 0x7801, f[O+0x6a0] 5.28, b[O+0x6df] 0). The cascades' masks have O = 0.

## The normal map

See [tera](../../libs/docs/tera.md). `gen_normalmap`: VS `b82e1e8f2efb9d5b`, FS `4a0bcdc7f43821ff`; the FS reads four
heights, n = (dx, dy, 2 × c3[0x48]) normalized × 0.5 + 0.5, dx = (h00 − h10) + (h01 − h11), dy = (h00 − h01) +
(h10 − h11). Block 4 (`cTextureInfo`) is {0, N, 1 / (s × N), 0} (N = 260). `STOPGAP(terrain-normal-k)`: k = 1/1040.

## The seams hr did not draw

The seams are drawn by libs (`tera::GroundSelect`, `SeamBlockWrite`). Their meshes (from `terrain_mesh_kokiri`,
`terrain_mesh.py hiatus`): 66 vertices, 190 indices (32 quads, each but the last followed by `0xffff, 0xffff`).
`hiatus_y` (`1aea2d8205bb6a0e` prepass, `d8fb2215aaaa28fe` colour): vertices `(i/32, 0), (i/32, 1)`, quad
`2i+2, 2i, 2i+3, 2i+1`. `hiatus_x` (`3b09769bed11c369`, `413ef39aea7f63f6`): vertices `(0, i/32), (1, i/32)`, quad
`2i, 2i+2, 2i+1, 2i+3`. The env cube uses programs 4 and 5 (I).

## The bake files

The files are `<area>.adult.bake_*.extm` and `<area>.child.bake_*.extm`; the Deku Tree also has plain, `.reverse.` and
`.dream.` files, its `.child.` files of `InsideTheDekuTree_03` are all zero. The Kokiri child capture matches the child
files byte for byte (C).

## Open questions

- The morph corner heights (`gsys_user1` +0x30, the record's `corner_heights`) equal the eye's y in all four captures,
  so the morph is horizontal (I). Why is U.
- The CPU copy of height and custom tiles in captures (270,400 bytes, not linear texels).
- `gsys_user0` 0x50..0x9f (0, 100000, 0, 1), (0.01, 100, 40, −4000), (19.004, 0.0042, 0.5042, 0.9916), (1, 50, 0, 0) in
  Kokiri and +0x10 x / z (twice the actor's); programs 48, 24, 54 and zonly 2 do not read them.
- The job code that records the LOD-0 tile's two prepass draws (zonly 2, program 54).
- `KokiriForest_01_sub.tscb` (114 areas, not drawn) and `InsideTheDekuTree_B01.tscb` (unused by the Deku actors);
  `f_80a06fa0` formats `"%s/%s.tscb"` with `"TerrainArc"` (I).
- Where the CPU writes the grid meshes (`terrain_streams_create`: RG32F stride 8 and one stream of stride 4).
