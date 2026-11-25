# Terrain: TerrainArc scenes, tiles and the terrain draws

The outdoor maps' ground (Kokiri Forest, Hyrule Field, Kakariko, ...) and some dungeon floors (Deku Tree) are not
models: they are a **terrain scene** (`TerrainArc/<scene>.tscb`) drawn as height-mapped grid tiles from a quadtree,
with the programs of `Shader/TerrainGround...bfsha`. This page specifies the files, the textures the game makes from
them, the draws and their blocks, so that the zoo can draw the terrain from the game's files with the game's programs.

Evidence marks: **C** = confirmed (byte-exact against a capture, or read in code/IR); **I** = inferred.
Captures used: `work/oot/runs/sample_kokiri_day` (main), `terrain_mesh_kokiri` (the same overlay, with the mesh bytes), `sample_hyrulefield_child`, `sample_kakariko_child`
(spot checks). Tools: `tools/dump/tera.py` (tscb and tile reader, the tile deswizzle), `drawseq.py`,
`blk.py`, `hstex.py`.

## 1. Summary

1. The scene's name comes from the banc: `Banc/GameBancParam/<banc>.game__banc__GameBancParam.bgyml`,
   `TerrainSceneName` (KokiriForest_Child: `KokiriForest_01`; HyruleField_Child: `HyruleField_02`;
   KakarikoVillage_Child: `KakarikoVillage_01`). **C** for the file values. The link from the field to the load
   (f_80a06fa0 formats `"%s/%s.tscb"` with `"TerrainArc"`) is I.
2. `TerrainArc/<scene>.tscb` is a quadtree of square **areas**. Each area lists which tile kinds it has. The tiles
   are files `TerrainArc/<scene>/<area name>.<ext>`.
3. Each tile file is a zstd-packed TARB holding a 260x260 texture (256 + a 2-texel border) in block-linear layout. The
   game copies it into a texture as is. Five kinds are files: height, material, bake_ao, bake_gi, custom. The normal
   map is made on the GPU from the height.
4. The draws are a fixed unit-grid mesh per tile (32x32 or 16x16 cells). The VS displaces it by the height texture
   and morphs it between LOD levels (CDLOD). The FS blends up to 3 of 90 ground materials (texture arrays
   `MaterialAlb` / `MaterialCmb`) by the material tile.

## 2. The scene file `.tscb` (C: parsed, the values check against the draws)

All offsets inside the file are **self-relative u32** (target = the field's address + its value).

### Header

| Offset | Type | Value (KokiriForest_01) | Meaning |
|---|---|---|---|
| 0x00 | char[4] | `TSCB` | magic |
| 0x04 | u32 | 0x10d | version |
| 0x08 | u32 | 1 | ? |
| 0x0c | rel | | string pool |
| 0x10 | f32 | 500 | **world scale**: file units to metres |
| 0x14 | f32 | 800 | **max height** (metres; heights are stored as `h / 800`) |
| 0x30 | u32 | 6 | image kind count |
| 0x34 | u32 | 90 | material count |
| 0x38 | u32 | 411 | area count |
| 0x58 | f32 | 2 | **root size** in file units: the root area covers `root_size * 500` m (Kokiri 1000, Kakariko 2000, Hyrule Field 4000) |
| 0x5c / 0x60 | rel | | the strings `ShareImageInfo`, `ShareMaterialInfo` |
| 0x74 | rel | | material offset table (0x34 entries of rel u32) |
| 0x78 | rel | | area offset table (0x38 entries) |
| 0x7c.. | rel[0x30] | | the image kind records |

### Image kinds (0x80 bytes each; "ShareImageInfo")

| +0 kind id | name / ext | +0x10 size | +0x14 border | +0x18 layers | +0x1c mips | GPU texture (C, drawlog) |
|---|---|---|---|---|---|---|
| 0x0000 | height / `hght` | 256 | 2 | 1 | 1 | 260x260 R32F |
| 0x0100 | normal / `norm` | 256 | 2 | 1 | 9 | 260x260 RG8, 9 mips: **no file**, made by `gen_normalmap` (section 4) |
| 0x2000 | material / `mate` | 256 | 2 | 2 | 1 | 260x260x2 RGBA8 (2D array) |
| 0x5100 | bake_ao / `bake_ao.extm` | 256 | 2 | 1 | 1 | 260x260 BC5 (RGTC2) |
| 0x5200 | bake_gi / `bake_gi.extm` | 256 | 2 | 6 | 1 | 260x260x6 BC6H float (2D array) |
| 0x5300 | custom / `custom.extm` | 256 | 2 | 1 | 1 | 260x260 RGBA8 |

`+0x20` is a format code of the terrain library (0x40, 0x23, 0x46, 0xc6, 0xc8, 0x46), +0x60 / +0x64 the name and
extension strings, +0x68 a hash, +0x6c (height, normal, material only) the class name (`HeightMapResource`, ...).
bake_ao and bake_gi exist twice per area: `<area>.adult.bake_*.extm` and `<area>.child.bake_*.extm`. The child files
match the Kokiri child capture byte for byte. Which one is used is I: GameBancParam `TerrainSceneCategoryForBake`
(two hash values seen: child maps 3784557986, HyruleField_Adult 3748694268).

### Materials (0x40 bytes each; "ShareMaterialInfo")

`+0x00` u32 index (= the texture array layer), `+0x10/+0x14` f32 u/v scale (metres to texture repeats: 0.25, 0.125,
0.18, ...), `+0x20/+0x24` f32 (1, 1), `+0x30..+0x38` an RGB colour (an average albedo; I). The draws' `gsys_user0`
carries `(u_scale, v_scale, index, 4097.0)` per material (section 5).

### Areas

| Offset | Type | Meaning |
|---|---|---|
| +0x00 / +0x04 | f32 | centre x / z in file units (world = x 500) |
| +0x08 | f32 | size in file units (the root's is `root_size`; each level halves) |
| +0x20 | u32 | number of tile files of this area |
| +0x40 | u32 | 1 |
| +0x60 | rel | the name string |
| +0x64 | u32 | 4 (? the child count) |
| +0x68 | rel[n] | per file: a record, `+0` the kind id, `+0x20 / +0x24` f32 min / max (height: the tile's normalized height range, e.g. 0..0.18440528; it equals the texture's max) |

**Names** (C, from the positions): `1000000000` is the root. Every other area is `<c><L><8 hex digits>`:
- `c` = 1 + log2(root_size / 2): Kokiri 1, Kakariko 2, Hyrule Field 3;
- `L` = the level (1..6);
- the hex number is the **Morton index** of the area in the level's 2^L x 2^L grid: x in the even bits, z in the odd
  bits, counted from the (-x, -z) corner. Example: `130000000F` = level 3, index 15 → (x 3, z 3) → centre
  (-62.5, -62.5) m, size 125 m.

An area lists only the kinds it has files for. In Kokiri, 32 areas have `hght` files, 102 have `mate`, 341 have bake
files and 23 have `custom`. A drawn tile takes each kind from **the deepest area containing it that has that kind**.
The tile's block says which area and where (section 5). The selection rule is I; it matches every draw checked.

The scene is centred on the world origin. The tile positions in the draws are the areas' world positions, with no
offset (C: Kokiri). Deku Tree is different: its floors are Static banc actors `InsideTheDekuTree_01..05` with a
Translate. Their tiles are in romfs `TerrainArc/InsideTheDekuTree_0N/`; each actor's scene file is in its own actor
pack, `Pack/Actor/InsideTheDekuTree_0N.pack.zs` member `TerrainArc/InsideTheDekuTree_0N.tscb` (C: read by the zoo in
slice 21; every one has W = 125 m, max level 3, 21 areas). The packs also hold a `Terrain/` copy that differs in 8
bytes; the zoo reads `TerrainArc/`. The root area is centred on the actor's x / z and the actor's y is added to the
heights (`gsys_user0` +0x14). `InsideTheDekuTree_B01.tscb` in the romfs is not used by these actors (correction:
earlier versions of this page said it was shared). Deku's bake files come as plain, `.child.`, `.reverse.` and
`.dream.`; the `.child.` ones of `InsideTheDekuTree_03` are all zero, so the plain ones are the ones drawn (I). `KokiriForest_01_sub.tscb` (114 areas)
is not drawn in the Kokiri capture.

## 3. Tile files (TARB) (C: byte-exact against the capture's textures)

```
TARB file:  "TARB", u32 1, u16 1, u16 0x14 (header size), u32 unpacked size, u32 packed size, zstd frame
            (the game's dictionaries: tools/dump/zs.py)
unpacked:   0x00 u8 1, u8 4, u8 2 (border), u8 layers; 0x04 4 bytes per-channel codes (hght 0b 00 00 00,
            mate 06 06 06 06, bake_gi 09 09 09 09); 0x08 u32 flags (0x81 = has a CPU copy, else 0x01);
            0x0c u32 0x100 (size); 0x14 u32 format code (bake: 0xc6000080 / 0xc8000080); 0x18 "01014f7a";
            0x1c {rel u32, u32 size}  the CPU copy (height and custom only: 270400 bytes; layout not decoded)
            0x2c {rel u32, u32 size}  the GPU copy: what the game copies into the texture storage
```

The GPU copy is level 0 of the texture in Tegra **block-linear** layout: rows of 64-byte x 8-row GOBs, GOBs stacked
`bh` high in a block, blocks in row-major order. Layers follow each other at the layer size.

| Kind | Bytes / texel or block | GOB block height | GPU part size |
|---|---|---|---|
| hght (R32F) | 4 | 16 | 417,792 |
| mate (RGBA8 x2) | 4 | 16 | 2 x 417,792 |
| custom (RGBA8) | 4 | 16 | 417,792 |
| bake_ao (BC5, 65x65 blocks) | 16 | 8 | 139,264 |
| bake_gi (BC6H x6) | 16 | 8 | 6 x 139,264 |

The GOB-internal order that matches the captures byte for byte is
`((x%64)/32)*256 + ((y%8)/4)*128 + ((x%32)/16)*64 + ((y%4)/2)*32 + (y%2)*16 + x%16` (x in bytes; `tera.py gob()`).
It is the Switch 2's order for every block-linear surface: runtime/nvn_layout.c and ounce/tex (`bl_offset`, the
prepared texture store) use it too. `tools/dump/bntx.py`'s `gob_offset` had the Switch 1 order until slice 15; fixed,
it matches the prepared store byte for byte (3000 BC/plain textures at mip 0, 1500 each at mips 1 and 3).

Verified byte-exact (tile file → `texdump` image): Kokiri height x5, material x7, custom x2, child bake_ao x3,
child bake_gi x3; Hyrule Field height x3, Kakariko height x3. The texture is "written R" in the drawlog, i.e. only by
the tile copy (`games/oot/patches/assets.c`, terrain_tile_load +0x544).

Contents:
- **height**: `h / max_height` as f32 (Kokiri 0.12-0.18 → 98-147 m). Corner texel (0,0) is at the area's
  (-x, -z) corner minus 2 texels.
- **material**: layer 0 = up to 4 material indices per texel, 7 bits each (127 = none). Layer 1 = their weights
  (u8; the four sum to about 255). Example texel: (11, 127, 127, 127) / (255, 0, 0, 0).
- bake_ao / bake_gi / custom: inputs of the lighting; section 6.

## 4. The normal map (C: the IR of `tera_common.sharcb` `gen_normalmap`)

No normal file exists. The game draws `gen_normalmap` variation 0 (`SOURCE_TYPE_2D`; VS `b82e1e8f2efb9d5b`, FS
`4a0bcdc7f43821ff`; archive `Lib/Terrain/tera_resource...sarc.zs` → `tera_common.sharcb`) into the 260x260 RG8
texture (9 mips) when the tile loads. That is not in the dumped frame: the program does not appear in the drawlog.

```
h00 = texelFetch-like sample at (0,0), h10 at offset (1,0), h01 at (0,1), h11 at (1,1)      // cTexHeight, LOD 0
nx  = (h00 - h10) + (h01 - h11)
ny  = (h00 - h01) + (h10 - h11)
k   = 2 * cTextureInfo.z                                     // c3[0x48]
out.rg = normalize(nx, ny, k).xy * 0.5 + 0.5;  out.ba = 0
```

**The constant and the edges.** These are fitted against the 5 captured normal maps of sample_kokiri_day, each against
its own height tile. The pairs, taken from the draws' bindings, are height image #1850/1915/1927/1879/1887 with normal
#1903/1954/1955/1905/1906.
- `k = 1/1040` (`cTextureInfo.z = 1/2080`; I for the meaning). With that k, every texel of mip 0 is within 1 of the
  capture, and 77-86 % are exact.
- The best k per tile is 0.000962-0.000963, the same for tiles of area levels 3-5. So k does not depend on the area's
  size; the FS rescales instead (section 5).
- The heights are the stored `h / max_height` values (0..1), not metres.
- The samples **clamp to the edge**: column and row 259 use h10 = h00 (or h01 = h00). Wrapping gives no match.

**Mips (C, ±1):** mip L is one bilinear sample of mip L-1 at each texel's centre, clamped. For even sizes that is the
2x2 average. For mip 3 (65 → 32 texels) it is the bilinear sample at `(i + 0.5) * 65/32 - 0.5`; a 2x2 box does not
match there. The mips are made from the normals, not from the height.

The terrain FS decodes it as `n.xy = rg * 2.007874 - 1` and `n.z = sqrt(1 - x² - y²)`. The zoo can compute the same
from the height.

## 5. The draws (C: sample_kokiri_day drawlog and blocks)

### Programs (archive `TerrainGround`, `work/graphics/manifest/reflect/TerrainGround__*.json`)

| Program | Model / index | Options that differ | Pass (Kokiri) | Draws |
|---|---|---|---|---|
| `490bfe23af80e3a7` | terrain_zonly 2 | assign zonly | depth prepass (dw 1, colour mask 0) | 4 (the LOD0 tiles) |
| `63a1a81067e91eec` | terrain_ground 54 | assign zonly, LOD 0, normal | depth prepass | 18 |
| `1aea2d8205bb6a0e`, `3b09769bed11c369` | terrain_ground 19/43/67/7, 20/44/68/8 (same stages) | assign zonly, hiatus y / x | depth prepass | 3 + 1 |
| `c03eaa16b910a708` | terrain_ground 48 | LOD 0, normal, `gsys_gbuffer_after_fx`, `o_enable_softedge_blend_official`, bake fetched in the VS | colour pass, **blend SRC_ALPHA / ONE_MINUS_SRC_ALPHA**, dw 0 | 4 |
| `f4abe021f98f0e43` | terrain_ground 24 | LOD 1, normal | colour pass, no blend, dw 0, occlusion-gated | 14 |
| `413ef39aea7f63f6`, `d8fb2215aaaa28fe` | terrain_ground 62, 61 | LOD 2, hiatus x / y | colour pass, gated | 1 + 3 |
| `cec7da99961f1a24`, `762c68217f8c08d3`, `fa65efbac9dc2302`, `1a60ea2f86f67e33`, `b8e7ff79b6b34bc3` | terrain_ground 51, 27, 63, 65, 64 | assign cubemap; LOD 0 / 1 / 2 normal, LOD 2 hiatus x / y | env cube faces (128x128) | 5 / 31 / 6 / 6 / 7 |

- Shared options: dynamic depth shadow, shadow prepass, projection shadow, static depth shadow, fog, bake texture,
  probe, point light, wet, normal map.
- `tera_render_hiatus_x/_y` draws have 190 indices. They are seam strips (section "Mesh").
- Normal tiles have **2814 indices** (32-cell grid) or **702** (16-cell grid). The mesh is in the next subsection.
- Terrain is **not drawn into the sun-shadow cascades** in this capture (no terrain program on a 1600² target).
- Other programs in the frame bind the terrain height (Model `e3be1a04bd43272f`, `7a8738f3a0e24533`,
  `0171304c649eeef2`). These are models that sample the ground (I); they are not terrain.

### Mesh (C: byte-exact against `work/oot/runs/terrain_mesh_kokiri`, the bytes the draws read)

The capture is sample_kokiri_day's overlay, run again with `debug.blockdump` writing the draws' indices ('I') and
vertices ('V'); see section 8. The generator is `tools/dump/terrain_mesh.py` (`grid_vertices`, `grid_indices`,
`hiatus`). It reproduces all four meshes byte for byte.

The draw:
- **Topology:** triangle strip (NVN primitive 5).
- **Indices:** u16 (index type 1), with **primitive restart at 0xffff**. Two restarts join consecutive strips.
- **Base instance:** log2 of the grid's cell count (5 for the 32 grid and the hiatus strips, 4 for the 16 grid). This
  is the row of `gsys_user0` 0x11a0 that the VS reads (section "The vertex shader").
- **Vertex:** one attribute, a0 RG32F at stride 8: the unit-square position (u, v) = (x/N, z/N).

All the terrain meshes share one CPU-written buffer pair; `base_vertex` picks the mesh (Kokiri: 5864 for the 32 grid,
5575 for the 16 grid, 12629 / 12563 for the hiatus strips).

**Grid N (32 or 16): (N+1)² vertices (1089 / 289), 2814 / 702 indices.**
- **Vertex order:** column bands. Band 0 holds columns x = 0..6 (7 columns). Each later band holds the next 6 columns
  (7..12, 13..18, ...), and the last band takes what is left. Within a band, rows z = 0..N, row-major (x fastest).
- **Index order:** the cells come in bands of 6 columns, b0 = 0, 6, 12, ..., with b1 = min(b0 + 6, N). For each band,
  and for each cell row z = 0..N-1 in turn, one strip is
  `(b0,z), (b0,z+1), (b0+1,z), (b0+1,z+1), ..., (b1,z), (b1,z+1)`, each vertex given by its index in the vertex order.
  The strips are separated by `0xffff, 0xffff`.
  - N = 32: 6 bands (5 x 6 cells + 1 x 2 cells), 192 strips. 2048 triangles cover the square once.
  - Read with the strip's alternating order, every triangle has the same winding: clockwise seen from +y (negative
    cross product in (x, z)).

**Hiatus strips: 66 vertices, 190 indices (32 separate quads).**
- Program `1aea2d8205bb6a0e` / `d8fb2215aaaa28fe` (option `hiatus_y`):
  - vertices `(i/32, 0), (i/32, 1)` for i = 0..32;
  - quad i is `2i+2, 2i, 2i+3, 2i+1`.
- Program `3b09769bed11c369` / `413ef39aea7f63f6` (option `hiatus_x`):
  - vertices `(0, i/32), (1, i/32)`;
  - quad i is `2i, 2i+2, 2i+1, 2i+3`.
- Each quad is followed by `0xffff, 0xffff`, except the last.
- Their `gsys_user1` differs from a tile's:
  - `+0x00/+0x04` is (length, 1) or (1, length);
  - `+0x08/+0x0c` is the seam's start corner;
  - `+0x58/+0x5c` holds two small integers, (2, 5), (3, 5), (2, 1) or (1, 0); not decoded.
  - So a seam runs along one tile edge, 1 unit wide (I). How the hiatus VS uses the second coordinate is not read.

### Bindings (program 48; names from the reflection)

| Stage | Handle | Name | Texture |
|---|---|---|---|
| VS | c2+0x20 | tera_height | the tile height, R32F 260² |
| VS | c2+0x28 | tera_bake_gi | the tile bake_gi, BC6H 260²x6 |
| FS | c2+0x20 | `_a0` | **MaterialAlb** (romfs `Tex/MaterialAlb.bntx.zs`), 1365²x90 ASTC 8x8 sRGB, 11 mips |
| FS | c2+0x28 | `_n0` | **MaterialCmb** (`Tex/MaterialCmb.bntx.zs`), 1365²x90 ASTC 8x8 |
| FS | c2+0x30 | `_array1` | MaterialCmb again (layers from the material block c5 0x118 / 0x11c) |
| FS | c2+0x38 | tera_normal | RG8 260², 9 mips |
| FS | c2+0x40 | tera_material | RGBA8 260²x2 |
| FS | c2+0x48 | tera_bake_ao | BC5 260² (clamp) |
| FS | c2+0x50 | tera_custom | RGBA8 260² (clamp) |
| FS | 0x58..0xa8 | depth, gbuffer albedo / material id, normal modify, projection 0/1 (`ShadowClouds`, `<map>_shadow_leaves`), cube map, shadow prepass | system textures, as for models |

Tile samplers (drawlog): min 5 / mag 1, anisotropy 2, LOD bias -0.5. NVN wrap 1 (repeat) for the height, material,
normal and MaterialAlb/Cmb; wrap 7 (clamp to edge) for ao and custom. bake_gi uses 1/1/7.

Uniform blocks: c3 `gsys_context` (camera), c5 `gsys_material` (the terrain's material block: 976 B; its source is
open), c6 `gsys_environment`, FS c7 `gsys_scene_material`, VS c7 / FS c8 **`gsys_user0`** (the scene block, one per
frame), VS c8 / FS c9 **`gsys_user1`** (one per tile, 320 B). Storage: FS `gsys_view_proj_data`, `gsys_env_obj_data`;
VS `gsys_user1` storage = the 0xc0-byte record at 0x120681f00 (read at +0x30..+0x6f: SH-like vectors; the same
record the ambient doc covers).

### `gsys_user0` (5024 B; C values, Kokiri)

| Offset | Value | Meaning |
|---|---|---|
| 0x00 | (1000, 800, 100, 0) | world size (root_size x 500), max height, 100 (FS normal xy scale; I), 0 |
| 0x10 | (0, 0, 0, 0) | `.y` (+0x14) is added to the height after `* max height` (0 here) |
| 0x20 | (-33.885, 122.543, -69.238, 0) | camera position |
| 0x30 | (260, 1/260, 0, 0) | tile texture size |
| 0x50..0x90 | (0, 100000, 0, 1), (0.01, 100, 40, -4000), (19.004, 0.0042, 0.5042, 0.9916), (1, 50, 0, 0) | not decoded |
| 0xa0 + 16 i | (u_scale, v_scale, i, 4097.0) | material i of the tscb (90 rows) |
| 0x10a0 + 16 L | (start, end, 1/(end-start), start/(end-start)) | **LOD morph range of level L** (L0 1125-4500, L1 926.5-1125, then halving: L6 28.95-35.16) |
| 0x11a0 + 16 k | (2^k, 2^(k-1), 2^-k, 2^(1-k)) | grid snap table, indexed by the draw's BaseInstance |

### `gsys_user1` per tile (320 B; C values, Kokiri)

| Offset | Example | Meaning |
|---|---|---|
| 0x00 | (15.625, 15.625, -46.875, -78.125) | tile size x, z (m); origin x, z (the tile's -x/-z corner, world) |
| 0x10 | (6, 0, 0.1612, 4.667) | level; 0; the level's morph row (1/(end-start), start/(end-start)) |
| 0x20 | (32, 16, 1/32, 1/16) | grid cells n, n/2, 1/n, 2/n (16, 8, ... for the 702-index mesh) |
| 0x30 | 4 x 122.543 | the four corner heights of the morph distance. Captured as the camera's y, so the distance is horizontal (I) |
| 0x40 | (1/260, 0, 0.037, -0.185) | half-texel term for the height fetch; `+0x48/+0x4c` a distance fade `sat(d * a + b)` that scales env 0x224 times SH0 in the VS (the bake against the probe; C from the IR). Kokiri 1/27, -5/27 (5→32 m); sample_dekutree 1/55, -5/55 (5→60 m). Its source is not found |
| 0x50 | (0.064, 0.064, 3, 5) | 1/size, and -origin/size: world xz → tile-local 0..1 |
| 0x60 + 16 k | (scale, area size m, u0, v0) | for k = height, normal, material, bake_ao, bake_gi, custom: texture uv = local * scale + (u0, v0) |

Kind UV example (C): tile (-46.875, -78.125) 15.625 m inside area `130000000F` (min corner (-125, -125), 125 m):
scale = 15.625/125 x 256/260 = 0.12308, u0 = (2 + 0.625 x 256)/260 = 0.62308. Bake kinds take the level-4 area
(62.5 m, scale 0.24615).

### The vertex shader (C: IR of `e96efcf1e36c274a`)

```
uv     = a0.xy                                     // RG32F, stride 8: the unit grid 0..1 (a2 aliases it)
P0     = (uv.x * size.x + origin.x, ?, uv.y * size.z + origin.z)
d      = |(P0.x, bilerp(corner heights, uv), P0.z) - camera|
m      = saturate(d * user1[0x18] - user1[0x1c]) * user0[0x11a8 + 16*BaseInstance]
uv'    = uv - frac(uv * user0[0x11a4 + 16*BaseInstance]) * m        // CDLOD morph to the coarser grid
x, z   = uv' * size + origin
y      = tex(tera_height, uv' * hscale + hoff + user1[0x40] / 2).x * user0[0x04] + user0[0x14]
world  = (x, y, z);  clip = c3.proj * c3.view * world
bake GI: 6 layers of tera_bake_gi at the bake_gi kind's uv, combined with the storage record's SH vectors (0.2820948 /
         0.4886025 = SH L0/L1 constants) into Generic0..4
```

### The fragment shader (program 48, C for the structure from the IR; the details I)

- The tile-local uv comes from the world position (Generic8). The normal, material, bake_ao and custom uvs come from
  the user1 kind rows.
- **Material blend:** `textureGather` the material tile's two layers at the 2x2 texels around the uv. The bilinear
  weights are `frac(uv * 260 - 0.498)`. That gives 8 (index, weight) candidates. Equal indices are merged and the
  **top 3** are kept by weight (a min/max network), then normalized (divided by max(sum, 0.002)).
- For each of the 3, MaterialAlb and MaterialCmb are sampled at array layer `user0[0xa0 + 16 i].z` with explicit
  gradients. The uv is world xz times the material's (u_scale, v_scale) (I for the exact uv).
- The normal is the tile normal (RG8, z rebuilt, x/y scaled by user0[0x8] and z by the kind's area size) combined with
  the materials' normals (I).
- The rest is the common gsys lighting (shadow prepass, bake ao/gi, probes, fog), as in the Model FS.

### Holes (C: the IR of the zonly FSs and FS 24; the Deku Tree's material tiles; slice 24)

- **A material texel whose layer-0 R is >= 128 is a hole.** The height there is 0 (the actor's y), so drawn as is,
  a hole's edge is a vertical cliff ("curtain") from the floor to that height.
- The **zonly FSs** (terrain_zonly 2 `59847407de162004`, program 54 `76525ac5066e9677`) and **FS 24** discard
  there. They `textureGather` `tera_material` (c2+0x28, layer 0) at the uv, pick the nearest of the 4 by the
  quadrant of `frac(uv * 260 - 0.5)`, and discard when it is > 0.5018608 (~128/255).
- **FS 48 (LOD 0) has no discard.** Its holes are cut by the prepass alone: the colour draw tests EQUAL against the
  prepass depth without writing (C, slice 28: the render job's state, see below).
- Deku Tree: InsideTheDekuTree_03's map has the floor at R < 128 and the room's outside and the central pool at
  R >= 128. The curtains in the zoo before slice 24 were InsideTheDekuTree_04's L3 tiles at z = -16.875.
- **terrain_zonly 2's VS is not program 48's position** (C, IR of `d1d1a84311b024bb`):
  - the height is lowered by 0.05;
  - clip z gets `-0.005 * view z` (pushed further);
  - a vertex nearer than 4.5 m (view z > -4.5) gets clip z + 100000 (past the far plane).
  Program 54's VS (`4e0e6f527e808105`) computes the same position as 48's.
- **The LOD-0 tile's prepass draws both terrain_zonly 2 and program 54** (C, slice 28 capture `s28_dekutree` with the
  depth func in the drawlog: 17 zonly 2 and 17 program 54 draws in the prepass, LESS, dw 1; 17 program 48 draws in the
  colour pass, **EQUAL, dw 0**). Program 54 lies in front of zonly 2, so the prepass depth on a LOD-0 tile is 54's,
  and 48 (same position) passes EQUAL on it. A hole is discarded by both prepass draws, so 48 fails there and what is
  behind shows.
- The funcs are the render job's (render_job_record `0x80084de0`, the depth block `0x80086054`-`0x800860f8`): no
  colour target (the ctx +0x70 colour word 0) gives LESS (`0x800860c8`, `0x800871a4`); a drawable flagged by the pass
  key's equal mask gives EQUAL with no write (`0x8008703c`). Not traced: the CPU code that records both prepass draws
  for one tile.
- The game drew only near tiles in sample_dekutree: 18 LOD 0 tiles from _03/_04/_05, none from _01/_02, no LOD 1.

## 6. LOD and tile selection (a model that reproduces 4 captures; the CPU code is not read)

**Ranges (C, the `user0` 0x10a0 values in all four captures):**
- The render quadtree is regular. Its root is the scene's square: side `W = root_size * world_scale`, centred on the
  origin. Level L has nodes of side `W / 2^L`.
- **The leaves are 15.625 m.** The max level is `log2(W / 15.625)`: Kokiri 6, Kakariko 7, Hyrule Field 8. It is not
  the area quadtree's depth; height areas stop at level 4 in Kokiri.
- Range end: `end_L = 2.25 * W / 2^L` for L ≥ 1, and `end_0 = 4 * end_1` (Kokiri 4500, 1125, 562.5, ...; Hyrule
  Field 18000, 4500, ...).
- Morph start: `start_L = end_L * 14/17` for L ≥ 1, and `start_0 = end_1` (correction: not `end_0 * 14/17`). The row is
  `(start, end, 1/(end - start), start/(end - start))`, so the last two words are `17/(3 end)` and `14/3`.
- The source of 2.25 and 14/17 is not found. Neither constant is in the image as a float; it may be a parameter or an
  `fmov`.

**Selection (I; checked on terrain_mesh_kokiri, sample_hyrulefield_child, sample_hyrulefield_adult,
sample_kakariko_child):** it is CDLOD's, with the node's box `[x0, x0+s] x [lo, hi] x [z0, z0+s]`. `lo..hi` is the
height range (`* max_height`) of the deepest tscb area with a height file containing the node.

```
select(node, L):                                   # returns "handled"
  if no height area contains node: return true     # (no terrain there; I)
  if dist(camera, box) > end_L: return false       # the parent draws this quarter
  if box outside the frustum: return true
  if L == max or dist(camera, box) > end_{L+1}:
      draw node whole: 32 grid, size s, level L; return true
  for each child quarter c:
      if not select(c, L + 1):
          draw c with the 16 grid at level L (size s/2: the parent's cell size)
  return true
```

- The distance is to the box. Horizontal and 3D give the same sets in all four captures; the camera was inside the
  boxes' height ranges.
- **Every non-seam tile the game drew is predicted:** position, size, level, and 32 vs 16 grid. Kokiri 18 of 18;
  Hyrule Field child and adult all; Kakariko all of the main scene.
- The model also predicts 19-30 tiles per frame that the game did not draw. They pass the box/frustum test (some are
  mid-screen, 200-300 m out, behind the forest walls). Some other cull removes them: occlusion (the frame-start
  256x144 occlusion pass has 58 query draws) or a test not modelled (I). For the zoo they only cost time, because
  depth hides them.
- **The LOD program** (`o_terrain_shader_lod`):
  - LOD 0 (`c03eaa16b910a708`: blended soft edge, VS bake) for max-level tiles whose **centre** is within about
    28.95 m horizontally. That is the leaf level's morph start (I). Observed: LOD 0 at ≤ 27.5 m, LOD 1 at ≥ 29.5 m in
    all four captures. The distance to the box does not separate them: Kokiri LOD 1 at 19.5 m, Hyrule Field LOD 0 at
    18.5 m.
  - LOD 1 (`f4abe021f98f0e43`) for every other tile.
  - LOD 2 only for the hiatus programs.
  - The depth prepass draws the same tiles: `490bfe23af80e3a7` for the LOD-0 ones, `63a1a81067e91eec` for the others.
- **Hiatus placement** is not modelled. Seams were drawn along edges between equal levels as well as unequal ones
  (Kokiri: below the LOD-0 tiles at z = -62.5).
- The per-kind texture comes from the deepest area with a file of that kind (section 2).
- Tool: `tools/dump/terrain_select.py <run> <tscb> [3d|2d] [max level] [--near]`. It runs the model against a
  capture: it lists the tiles only one side has, and the LOD-program check.

**Kakariko has a second terrain:** at least 12 tiles at an offset origin (-32.409, 0.321), level 1 = 62.5 m (a root
of 125 m). They are not in `KakarikoVillage_01.tscb`. The folder `TerrainArc/KakarikoVillage_02/` has 132 tile files
(root area `0100000000`) but no .tscb. It is probably placed by an actor with a shared scene file, as in the Deku Tree
(section 2).

## 7. Recipe for the zoo

1. Read `TerrainSceneName` from the GameBancParam chain; load `TerrainArc/<name>.tscb` with `tera.py Tscb`.
2. For each needed area kind, load the tile file, unpack the TARB, take the GPU part, deswizzle it with the GOB order
   above (or upload the block-linear bytes as the console texture, which is what the game does). Make the 260²
   textures: height R32F, material RGBA8 x2, bake_ao BC5, bake_gi BC6H x6, custom RGBA8. Pick child or adult bake
   files.
3. Make the normal map with section 4: k = 1/1040, edges clamped, mips by bilinear halving (or run `gen_normalmap`).
4. Build the meshes of section 5 "Mesh": `terrain_mesh.py` `grid_vertices` / `grid_indices` (N = 32, 16) and `hiatus`.
   Draw them as u16 triangle strips with primitive restart, and set the base instance to log2 N.
5. Choose tiles with section 6's `select` from the root, and the LOD program by the centre distance. The model draws
   a superset of the game's tiles (the game also culls some by occlusion).
6. Fill `gsys_user0` (the material rows from the tscb, the LOD tables, max height, camera) and `gsys_user1` per tile
   (sections 5) and draw:
   - the depth prepass (LESS, write) with program 54 (LOD 1+), or terrain_zonly 2 and program 54 (LOD 0);
   - holes: the zonly / 24 FSs discard; the colour draws test EQUAL against the prepass depth (section 5 "Holes");
   - the colour pass with 48 (near, blended) / 24 (others);
   - bind `MaterialAlb` / `MaterialCmb` from the texture store.
7. The material block c5 (976 B) of the terrain is not yet known: take it from the capture
   (`blk.py <run> c03eaa16b910a708`, u5) for now. It is the same in sample_dekutree, sample_kokiri_day,
   sample_hyrulefield_child and sample_kakariko_child; the words that differ from the archive's `gsys_material`
   defaults are in `zoo/render/terrain.cpp` (`kMaterialLod0` / `kMaterialLod1`).

The zoo does this in slice 21 (`zoo/render/terrain.cpp`, docs/graphics/zoo.md "Slice 21"). It makes the normal map
on the CPU, does not draw the hiatus seams, and has no frustum test.

## 8. Open, and captures that would settle them

- Settled in slice 15: the mesh bytes (section 5 "Mesh"), gen_normalmap's constant and mips (section 4), and the
  ranges, selection and LOD-program rule as a model (section 6).
  - How the mesh capture was made: `debug.blockdump` now also writes each indexed draw's indices ('I', slot = the index
    type; draws up to 64 KB of indices). It also writes the vertex range they reach ('V', slot = the stream; up to
    256 KB). `debug.drawlog` logs `drawlog draw: prim .. itype .. ibuf .. first .. count .. base_vertex ..
    base_instance .. instances` per direct draw (renderer/vk_draw.cpp, draw_emit).
  - Run: `ounce run oot --headless --exclusive --seconds 40 --name terrain_mesh_kokiri --set
    fs.overlay=$PWD/work/overlay/sample_kokiri_day --set debug.blockdump=1500 --set debug.drawlog=1500`.
- Still open:
  - the culling that removes the model's extra tiles: occlusion (I) or another test;
  - the hiatus seams' placement, their user1 `+0x58/+0x5c` words, and their VS;
  - the CPU code of the selection (the tera library around f_80a320e0; `terrain_streams_create` sets up a stream of
    format 0x16 (RG32F) at stride 8 and one of format 0x12 at stride 4; where the CPU writes the meshes is not found). The source of 2.25 and 14/17.
  - The meaning of `cTextureInfo.z = 1/2080`.
- The CPU copy part of height/custom tiles (270,400 bytes, not linear texels).
- `gsys_user0` 0x50-0x9f, the terrain material block c5, `TerrainSceneCategoryForBake`'s hash → adult/child,
  `KokiriForest_01_sub`, and what `InsideTheDekuTree_B01.tscb` is for (the Deku actors use their packs' files).
- FS48's alpha is `saturate((linear scene depth from gsys_depth_buffer - fragment distance) / c5[0x368])` with
  c5[0x368] = 0.05: a soft edge against what the prepass drew. The game's `gsys_depth_buffer` there is a copy of the
  depth (#3173/#3014 → #3018) (C from the IR; the copy from the drawlog).
- `gsys_user0` +0x10 .x / .z (captured as twice the actor's x / z) are not read by programs 48, 24, 54 or zonly 2.
- The CPU code that records the LOD-0 tile's two prepass draws (terrain_zonly 2 and program 54; section 5 "Holes").
