# Terrain: TerrainArc scenes, tiles and the terrain draws

The outdoor maps' ground (Kokiri Forest, Hyrule Field, Kakariko, ...) and some dungeon floors (Deku Tree) are not
models: they are a **terrain scene** (`TerrainArc/<scene>.tscb`) drawn as height-mapped grid tiles from a quadtree,
with the programs of `Shader/TerrainGround...bfsha`. This page specifies the files, the textures the game makes from
them, the draws and their blocks, so that the zoo can draw the terrain from the game's files with the game's programs.

Evidence marks: **C** = confirmed (byte-exact against a capture, or read in code/IR); **I** = inferred.
Captures used: `work/oot/runs/sample_kokiri_day` (main), `sample_hyrulefield_child`, `sample_kakariko_child`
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
Translate. Their tiles are in `TerrainArc/InsideTheDekuTree_0N/`, and only `InsideTheDekuTree_B01.tscb` exists (I:
one scene file shared, placed per actor; not checked against the Deku draws). `KokiriForest_01_sub.tscb` (114 areas)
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
k   = 2 * cTextureInfo.z                                     // c3[0x48]; value not captured (I: texel size / max height)
out.rg = normalize(nx, ny, k).xy * 0.5 + 0.5;  out.ba = 0
```

The terrain FS decodes it as `n.xy = rg * 2.007874 - 1` and `n.z = sqrt(1 - x² - y²)`. The mips come from
`gen_mipmap_*` (I). The zoo can compute the same from the height.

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
- `tera_render_hiatus_x/_y` draws have 190 indices. They are the seam strips between tiles of different levels (I).
- Normal tiles have **2814 indices** (32-cell grid) or **702** (16-cell grid). Index type, topology and the vertex
  and index bytes were not captured (open).
- Terrain is **not drawn into the sun-shadow cascades** in this capture (no terrain program on a 1600² target).
- Other programs in the frame bind the terrain height (Model `e3be1a04bd43272f`, `7a8738f3a0e24533`,
  `0171304c649eeef2`). These are models that sample the ground (I); they are not terrain.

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
| 0x40 | (1/260, 0, 0.037, -0.185) | half-texel term for the height fetch; `+0x48/+0x4c` a distance fade: `sat(d * 0.037 - 0.185)` = 5→32 m (LOD 0's soft edge; I) |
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

## 6. LOD and tile selection (observed; the CPU code is not read)

- In the Kokiri frame (camera at (-33.9, 122.5, -69.2)), the colour pass draws level-6 tiles (15.625 m) around the
  camera: LOD-0 program for the 4 nearest, LOD-1 for the others. Further out it draws level-5 (31.25 m) and level-4
  (62.5 m) tiles, plus hiatus strips where the levels meet.
- The levels and morph ranges follow `user0` 0x10a0.
- The per-kind texture comes from the deepest area with a file of that kind (section 2). The height and material
  tiles used were levels 3-5. The bake tiles were level 4.
- Which LOD program a tile uses (`o_terrain_shader_lod` 0/1/2) and the culling/selection thresholds are open. The
  source of the morph ranges (GameBancParam `EnableLODSetting`?) is open.

## 7. Recipe for the zoo

1. Read `TerrainSceneName` from the GameBancParam chain; load `TerrainArc/<name>.tscb` with `tera.py Tscb`.
2. For each needed area kind, load the tile file, unpack the TARB, take the GPU part, deswizzle it with the GOB order
   above (or upload the block-linear bytes as the console texture, which is what the game does). Make the 260²
   textures: height R32F, material RGBA8 x2, bake_ao BC5, bake_gi BC6H x6, custom RGBA8. Pick child or adult bake
   files.
3. Make the normal map with section 4 (or `gen_normalmap`).
4. Build the unit grid mesh, 32 and 16 cells; the exact index order is open, any 2-triangle-per-cell list works for a
   first pass.
5. Choose tiles: a CDLOD quadtree over the areas with the morph ranges of `user0` 0x10a0 (or use the captured tile
   list for sample comparison).
6. Fill `gsys_user0` (the material rows from the tscb, the LOD tables, max height, camera) and `gsys_user1` per tile
   (sections 5) and draw:
   - the depth prepass with program 54 (zonly) or terrain_zonly 2;
   - the colour pass with 48 (near, blended) / 24 (others);
   - bind `MaterialAlb` / `MaterialCmb` from the texture store.
7. The material block c5 (976 B) of the terrain is not yet known: take it from the capture
   (`blk.py <run> c03eaa16b910a708`, u5) for now.

## 8. Open, and captures that would settle them

- **Vertex and index buffers** of a terrain draw (2814 / 702 / 190 indices, the vertex count, the topology). Capture:
  add the draw's index range and vertex buffer bytes to `debug.blockdump` for programs `c03eaa16b910a708` /
  `f4abe021f98f0e43` (or log the topology and index type in the drawlog), then re-run `sample_kokiri_day`.
- `gen_normalmap`'s `cTextureInfo` values and the mip generation. Capture: a drawlog window over a tile load (walk
  into a new area during the capture), so the gen passes are in it.
- The CPU tile selection, the LOD-program choice and the hiatus placement (code: the tera library around
  f_80a320e0, which names the tile extensions).
- The CPU copy part of height/custom tiles (270,400 bytes, not linear texels).
- `gsys_user0` 0x50-0x9f, the terrain material block c5, `TerrainSceneCategoryForBake`'s hash → adult/child,
  `KokiriForest_01_sub` and the Deku actors' use of `InsideTheDekuTree_B01.tscb`.
