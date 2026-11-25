# The camera block (`gsys_context`) and the other per-view blocks

The zoo has no game code, so it must fill every scene-level block itself. This page gives the member layout of the
camera/context block `gsys_context`. It also covers the shape block (`gsys_shape`, c4) and the small per-view block
(`gsys_scene_material`, c7). For each field it says who writes it, what the shaders do with it, and what a blank scene
should put there. The same layouts are in [`tools/dump/block_layouts.json`](../../tools/dump/block_layouts.json),
which C++ can be generated from. The environment block is on [its own page](blocks-environment.md).

Each field is marked:

- **C** (confirmed): the writer's disassembly and a shader's use agree.
- **W**: the writer's disassembly is read, but the meaning is not checked in a shader.
- **I** (inferred): from the name, the defaults or one side only.

No bytes were captured. The renderer of this branch has no UBO byte census any more (the one in
uniform-buffers.md §0 was on `agent/ubo`), and the patches may not be touched.

## How the layout was recovered

The engine builds each of these blocks as an `agl::UniformBlock` with a member list:

- `ubo_object_init(block, n)` makes the list.
- `ubo_object_add_member(block, type, count, bytes, align)` (`f_80c56e10`) appends one member and lays it out.
  - Each member is aligned to its type's alignment, or to `align` for type 0x14, raw bytes.
  - An array is laid out std140, with a stride of 4 words.
  - The block's end is rounded up to 0x40.
- Writers then find a member through the block's table: entry *i* is 12 bytes `{u32 count, u32 offset, u16 words,
  u8 .., u8 type}`, so member *i*'s offset is the word at `table + 4 + 12*i`.

So the code that lays the block out (`ubo_context_layout_init` `f_80c57410`, called by `ubo_view_block_templates_init`
`f_80c56160`) gives every member's offset and size exactly. A writer's `ldr wN, [table, #4+12*i]` names the member
it writes. Running the same layout arithmetic (`tools/dump/block_layouts.json`) gives an end of 0x34f0 = 13,552, the
size the archive declares. Rounded to 0x40 that is 0x3500 = 13,568, the size the game binds. **C**

The type codes come from the per-type table `g_83f49260`, which holds {words, align} per type. The names are
inferred from use:

| Code | Type |
|---|---|
| 1 | int |
| 2 | uint |
| 3 | float |
| 4 | float2 |
| 5 | int2 |
| 6 | uint2 |
| 7 | float3 (align 16) |
| 8 | float4 |
| 0x14 | raw bytes |

## Where the block lives

- **The views.** A pipeline object (the `x0` of `ubo_model_scene_view_write`) holds its views at `[+0x18]`, with the
  count at `[+0x10]`. Each view is 0x480 bytes, made by `f_80c5b2b0`.
- **The block in a view.** The view's camera block is the UniformBlock at `view+0x3e0`:
  - `+0x3f0` is the member table;
  - `+0x3f8` is the CPU address of the current copy;
  - `+0x42a` holds the copy index in its high nibble. There are two copies, 0x3500 apart.
- **What the view holds.** These are view fields the writers read:
  - `+0x00` view 3x4;
  - `+0x30` inverse view 3x4;
  - `+0x68` a 4x4;
  - `+0xa8` 8 frustum corners (float3);
  - `+0x108` 6 frustum planes (float4);
  - `+0x168`, `+0x1a8`, `+0x1e8` three 4x4 (projection at `+0x1a8`);
  - `+0x228` near, `+0x22c` far, `+0x230` fovy, `+0x234` aspect, `+0x23c` tan(fovy/2) (I);
  - `+0x248` 8 bytes;
  - `+0x2c8` flags (bit 1: reversed depth range, I);
  - `+0x2c9` depth mode;
  - `+0x2d8` the light cluster;
  - `+0x2e0` the depth grid;
  - `+0x2ec` a float, 2.0 by default;
  - `+0x468` a mask;
  - `+0x470` u64.
- **The defaults.** `f_80c5b2b0` sets: near 1, far 1000, fovy pi/4, aspect 16/9, identity 4x4s.

### Writers, in frame order

1. `ubo_model_scene_view_write` (`f_80364ee0`, once a frame per view, with the copy index) does three things:
   - it flips the copy;
   - it zeroes `+0x180..+0x430`;
   - it writes the defaults of m14, m16, m19 and m21.
2. `ubo_view_camera_write` (`f_806dc520`) writes m0, m1, m18, m21, m22, m23 and m24, and copies m4 = last frame's m0.
   - For the views after the first, it copies m3, m5..m13, m15, m19 and m25 from view 0.
   - `w1` bit 0 means a cut: m4 = this frame's m0, through `ubo_block_member_copy`.
3. `ubo_view_pool_write` (`f_80354ac0`) does the same for a view given an explicit view and projection: the cube and
   shadow captures. It writes m0 and m18.
4. Other writers:
   - `ubo_target_size_write` (`f_8360e0a0`) writes m2 for every view. `f_8035d6a0` writes m2 for the views it
     rebuilds, then calls `ubo_view_pool_write`.
   - `job_scheduler` (+0x2e6c) writes m3 and m15.
   - `ubo_shadow_cascade_write` (`f_80425950`) writes m7, m8, m9, m11 and m25.
   - `ubo_projection_tex_write` (`f_80426710`) writes m5 and m6.
   - `ubo_cube_decode_write` (`f_836206d0`) writes m12.
   - `f_8007b3c0` writes m19.
   - `f_8049a790` writes m25.

## Layout (13,552 bytes declared, 13,568 bound)

### Reads by stage

The "Reads" column counts the Model/model programs whose stage reads the range at a constant offset (`offs.py` scan of
every stage in the seed):

- FS: 9,042 fragment stages.
- VS: 2,902 vertex stages.
- task: the meshlet task stages.

| m | Offset | Size | Type | Writer | Contents | Reads |
|---|---|---|---|---|---|---|
| 0 | 0x000 | 0xe0 | raw | camera_write, view_pool_write | the matrices, below | VS 0x0-0xe0 all; FS 0x0-0x30, 0xa0-0xe0 |
| 1 | 0x0e0 | 0x40 | raw | camera_write | depth and projection scalars, below | FS 0xec-0x11c |
| 2 | 0x120 | 0x20 | raw | `f_8360e0a0`, `f_8035d6a0` | target size: +0x00 `{w, h}` and +0x08 `{1/w, 1/h}` of the viewport in render pixels (the viewport times the render/output ratio); +0x10 `{W, H}` and +0x18 `{1/W, 1/H}` of the output (`[r+0x3e88]-[r+0x3e80]`, `[r+0x3e8c]-[r+0x3e84]`). `f_8035d6a0` writes the same pair twice. The FS takes UV = FragCoord.xy * (+0x08) **C**. Bytes: (1920, 1080), then the 1280x720 output **C**; a half-resolution view has 960x540 | FS 0x128,0x12c (8,808) |
| 3 | 0x140 | 0x10 | float4 | `job_scheduler` | from `[r+0x3bdc]/[r+0x3bd8]` ...; **not** size ratios: (0.527, 0.421, 0.007, 0.635) in the Sage Room, (0.513, 0.419, 0.007, 0.563) in Kokiri at full resolution, the same in every view of a frame. Meaning unknown | FS, VS 0x140-0x14c |
| 4 | 0x150 | 0xe0 | raw | camera_write memcpy (0x806dc6d8) | **last frame's m0**: the other copy's m0. On a cut, this frame's m0 **C** (bytes: = m0 with a still camera) | none in Model FS/VS (TAA and velocity passes) |
| 5 | 0x230 | 0x60 | float4[6] | `f_80426710` | two projective **view-space → texture** 3x4 matrices, rows `{u, v, w}`: rows 0-2 for `gsys_projection0`, rows 3-5 for `gsys_projection1`; the shader samples `.x` at `(u/w, v/w)` **C** | FS 8,504 |
| 6 | 0x290 | 0x10 | float4 | `f_80426710` | projection shadow weights: `shadow = sat((-z - c6[976]) * c6[980]) * m6.x * (1 - proj0.x) + m6.y * (1 - proj1.x)` **C**; bytes (0, 1, 0, 0) in both scenes | FS 0x290-0x298 |
| 7 | 0x2a0 | 0x100 | float4[16] | `f_80425950` | 4 sun-shadow cascade matrices: `cascade[i] * inverse(view)` (view space → light clip) **W**; bytes: = m25 +0x00 **C** (the form is not checked) | none in Model FS (the deferred/shadow passes) |
| 8 | 0x3a0 | 0x10 | float4 | `f_80425950` | cascade split distances (far of cascades 1-4, minus a bias `[+0x374]`): 9.5, 32.075, 160, FLT_MAX (3 cascades used); = m25 +0x110 **C** | none in Model FS |
| 9 | 0x3b0 | 0x08 | float2 | `f_80425950` | `{1/cascade_w, 1/cascade_h}`: 0.000625 for the 1600² cascade (= m25 +0x108) **C** | none in Model FS |
| 10 | 0x3b8 | 0x08 | float2 | `f_80425950` | `[+0xe24], [+0xe28]` (shadow fade, I): (0, 0) Sage Room, (80, 0) Kokiri | none |
| 11 | 0x3c0 | 0x40 | float4[4] | `f_80425950` | 64 bytes copied from `[+0xda0]` (per-cascade parameters) **W**; bytes: zero but 1.0 in the last word | none |
| 12 | 0x400 | 0x10 | float4 | `f_836206d0`, `f_80c5b2b0` | cube-map decode: `{scale, exp_scale, 1, 1}`, 1024 and 4 by default. FS: `cube_rgb * exp2(x * m12.y) * m12.x` **C** (form), I (meaning). **Bytes: (1, 1, 1, 1) in both scenes**, not the default | FS 7,504 |
| 13 | 0x410 | 0x10 | float4 | none found | not read by Model stages | none |
| 14 | 0x420 | 0x08 | int2 | `f_80364ee0` | `{view flags byte [pipe+8], view index}`: main view (0, 0), others (0, 1/5/6/7/248) **C** | task |
| 15 | 0x428 | 0x08 | uint2 | `job_scheduler` | `{[[g_84e9fc78]+0xc], 0}`: a frame counter, 1499 at present 1500 **C** | task |
| 16 | 0x430 | 0x10 | float4 | `f_80364ee0` | one-hot channel select by `[pipe+8] & 3`: (1, 0, 0, 0) in every view **C** (value) | none |
| 17 | 0x440 | 0x340 | float4[52] | none found | zeroed each frame by `f_80364ee0` (it clears 0x180-0x430 of the pipeline object, not this) | none |
| 18 | 0x780 | 0x40 | raw | camera_write, view_pool_write | +0 u32 flags `((m & 0xa) ? 0x40 : 0) \| ((m & 5) != 0) \| ((m >> 4) & 0x3e)`, where `m = [pipe+0x5e0] & view[0x468]`; +4 f32 `view[0x2ec]` (2.0); +8 u64 0 **W**; bytes: 0x14 in the main view, 5 or 4 in others; 2.0; 0 **C** (values) | task |
| 19 | 0x7c0 | 0x160 | raw | `f_80364ee0` default, `f_8007b3c0` | 16 zero bytes, a 3x4 identity at +0x10 **C**; then 18 x float4: the default (0,0,0,1) in Kokiri's main view and the Sage Room's shadow views; in the **Sage Room's main view only**, a debug colour table (R, G, B, RG, RB, GB at 1.0, the same six at 0.498, R, G, B at 0.247, then (0,0,0,1) x2 and 0). Data written per view (I: by `f_8007b3c0`); a zoo uses the default ([palette-chain.md](palette-chain.md)) |
| 20 | 0x920 | 0x20 | raw | none found, but written | `{1/w, 1/h', u32 1, u32 1, 1, h'/h, 0, 1}` with h' = 1088 (1080 rounded up to 32 or 64) (bytes; I) | none |
| 21 | 0x940 | 0x90 | raw | camera_write (from `[view+0x2d8]+0x390`), default `f_80364ee0` | **light cluster grid**, below | FS 6,540 |
| 22 | 0x9d0 | 0x240 | raw | camera_write | frustum and depth, below | task (culling) |
| 23 | 0xc10 | 0x2420 | raw | camera_write: from `[view+0x2e0]` (the occlusion depth grid, `depth_grid_camera_write`) or a default `{u32 1, u32 1, f32 1, f32 1, 0...}`; header `{u32 w, u32 h, 1/w, 1/h}`, 32x18 in both scenes **C** | occlusion grid | task |
| 24 | 0x3030 | 0x10 | raw | camera_write | `{u64 view[0x470], 0}` **W**; bytes: 0 | none |
| 25 | 0x3040 | 0x4b0 | raw | `f_80425950` (memcpy of 0x4b0), `f_8049a790` | **shadow block**, below | FS 0x3040-0x31b0 |

### m0: the matrices (0x000, 0xe0 bytes)

All matrices are row-major. Each row is a float4, and a point transforms as `dot(row, (p, 1))`. **C** for every row,
from both writers and the vertex shader:

- **Position.** `view = m0.view * world`, then `clip = proj * view`.
- **Normal.** `view-space normal = m0.view(3x3) * normal`.

| Offset | Contents |
|---|---|
| 0x00 | view 3x4 (world → view) |
| 0x30 | view-projection 4x4 = `proj * view` |
| 0x70 | projection 4x4 (as at `view+0x1a8`: the jittered projection when TAA jitters it, I) |
| 0xb0 | inverse view 3x4 (view → world), inverted by the writer from the view 3x3 + translation |

### m1: depth and projection scalars (0x0e0)

The table uses n = near `[0x228]`, f = far `[0x22c]`, a = aspect `[0x234]`, t = `[0x23c]`, tan(fovy/2) (I). The
fragment shader rebuilds view rays from `+0x30` and `+0x34`, and its formulas agree with the projection matrix. **C**
for every field from the bytes (Sage Room and Kokiri: n 0.1, f 25000, a 16/9, fovy 50°). +0x28 is -1 (the `g_84e9f6c0` == 0 branch);
+0x38 is in radians.

| Offset | Value |
|---|---|
| +0x00 | n |
| +0x04 | f |
| +0x08 | n/f |
| +0x0c | 1 - n/f |
| +0x10 | 1/(f-n) (1 if f = n) |
| +0x14 | n/(f-n) |
| +0x18 | a |
| +0x1c | 1/a |
| +0x20 | f-n |
| +0x24 | 1/(1-n/f) |
| +0x28 | -1 when `g_84e9f6c0` == 0, else 1/(f-n) |
| +0x2c | 1/(a*t) |
| +0x30 | a*t (tan of half the horizontal fov) |
| +0x34 | t |
| +0x38 | fovy `[0x230]` |
| +0x3c | 1/t |

### m21: light cluster grid (0x940, 0x90 bytes)

This is the light cluster's own 0x90 bytes, copied from `[view+0x2d8]+0x390`. Without a cluster, the defaults are:

| Offset | Default |
|---|---|
| +0x00 | u32 1, 1 |
| +0x08 | 0, 0 |
| +0x10 | 0 |
| +0x14 | 1 |
| +0x18 | 1 |
| +0x1c..+0x34 | 0 |
| +0x38 | 0.1 |
| +0x40 | 1.0, 1.0 |
| +0x48 | u32 1, 1 |
| +0x50 | 10000.0, 1.0 |
| +0x58 | 1000.0, 1.0 |

The fragment shader uses it to index the storage buffer at the program's first storage location (`gsys_view_proj_data` in the Model programs, c0 +0x510). **C** for the indexing form, I for the
names:

```
tile = (min(z, [+0x18]-1) * [+0x04] + min(y, [+0x00]-1)) * [+0x14] + min(x, [+0x14]-1)
word = tile * [+0x0c] + [+0x08]
```

- `+0x2c` and `+0x30` scale the depth slice.
- The count read from the tile is clamped by the environment's `+0x710`.

**Neutral:** keep the defaults (a 1x1x1 grid) and bind that storage buffer as zeros, and set env 0x710 = 0. No local light is then touched.

### m22: frustum and depth (0x9d0, 0x240 bytes)

The model stages do not read it; the meshlet task stage reads it for culling. **C** for every row below from the bytes
(both scenes), except +0x1a0 (I).

| Offset | Contents |
|---|---|
| +0x000 | n, f |
| +0x008 | a |
| +0x00c | 1-n/f |
| +0x010 | 8 bytes `view[0x248]` (0) |
| +0x018 | f-n |
| +0x01c | n/(f-n) |
| +0x020 | (f-n)/f |
| +0x024 | (f-n)/n |
| +0x028 | 1/(f-n) |
| +0x02c | 1/(1-n/f) |
| +0x030 | a*t |
| +0x034 | t |
| +0x038 | fovy |
| +0x03c | 1.0 |
| +0x040 | **the view 3x4** (= m0 +0x00), not frustum planes |
| +0x070 | **the inverse view 3x4** (= m0 +0xb0) |
| +0x0a0 | projection 4x4 (`view+0x1a8`) |
| +0x0e0 | **the inverse projection** (`view+0x1e8`) |
| +0x120 | the 8 frustum corners in **view space** (near then far, float3 + 0 pad, from `view+0xa8`) |
| +0x1a0 | the 4x4 at `view+0x68`: 4 unit normals, w ~2e-4: the side planes (I) |
| +0x1e0 | -2a*t |
| +0x1e4 | 2t |
| +0x1e8 | a*t*(1 - P[0][2]) |
| +0x1ec | t*(1 - P[1][2]) |
| +0x1f0 | 0.5625 |
| +0x1f4 | 1/(a*t) |
| +0x1f8 | 1/t |
| +0x1fc | ±1 (-1 with reversed depth); 1 captured |
| +0x200 | f (n if reversed) |
| +0x204 | -(f-n) (f-n if reversed) |
| +0x208 | n (f if reversed) |
| +0x20c | f/(f-n) (-n/(f-n) if reversed) |
| +0x210, +0x214 | 1/0/-1 by the depth mode `[0x2c9]` and reversal; -1, 1 captured |
| +0x220 | n*f |

So `view_z = [+0x220] / ([+0x200] + d*[+0x204])` linearises a depth.

### m25: shadow block (0x3040, 0x4b0 bytes)

A stack image written whole by `f_80425950`. **W** for the parts below; the rest is not decoded.

- +0x000: the 4 cascade matrices again (4 x 0x40).
- +0x100: `{cascade_w, cascade_h, 1/w, 1/h}` (from `[x24+0x408]`, `[+0x428]`): 1600 **C**.
- +0x110: the 4 split distances (= m8) **C**.
- +0x118 onwards: per-item records of `[pipe+0xed8]` items (static depth shadow / projection shadows) (I).

The fragment shader reads 0x3040-0x31b0, for the static shadow and cascade sampling.

## Neutral values for a blank scene

| Members | Value |
|---|---|
| m0, m1, m2, m4, m22 | from the zoo's camera: m4 = m0 (no motion) |
| m3 | (1, 1, 1, 1) |
| m5 | rows `(0,0,0,0.5), (0,0,0,0.5), (0,0,0,1)`, with a 1x1 white `gsys_projection0/1`: the factor is 1 |
| m6 | `(0, 0, 0, 0)`: m6.x and m6.y weight the two projection shadows, so 0 turns them off **C** |
| m7 | an identity-like projection that puts every point inside the cascade |
| m8 | splits far beyond the scene |
| m12 | (1, 1, 1, 1) as captured in both scenes (the code default is (1024, 4, 1, 1)), with a cube map that decodes to the wanted ambient (or black) |
| m14 | (0, 0) |
| m15 | (frame, 0) |
| m16 | (1, 0, 0, 0) |
| m18 | (0, 2.0, 0, 0) |
| m19 | the default |
| m21 | the default and a zero tile buffer |
| m23 | the default header `{1, 1, 1.0, 1.0}` and zeros |
| m24, m25 | zeros, with the shadow textures bound as fully lit (see the environment page) |
| everything else | 0 |

## The shape block (`gsys_shape`, c4, 256 bytes)

Laid out by `f_80c56160` (its first 15 members, at `+0x90`):

| Offset | Type | Contents |
|---|---|---|
| 0x00 | float4[3] | world 3x4 (object → world) **C** (VS) |
| 0x30 | int | |
| 0x34 | float | |
| 0x38 | int | |
| 0x3c | uint | |
| 0x40 | float3 | world offset: the fragment shader adds `view3x3 * c4[0x40]` to the view position, so `world = Generic3 + this`. **C** from the bytes: each zoo prop's world translation + this = its placed position (x -16.5 + 2.2i, y 100, z 3 + 2.2k); the offsets are multiples of 10 (a cell origin): (0, 100, 0) for Link, (±10/0, 100, 0/10/20) for props |
| 0x4c | uint | |
| 0x50 | float3 | |
| 0x5c | uint | |
| 0x60..0x6c | 4 float | `0x60` = `1.0` (`0x64..0x6c` = `0`) **C** (bytes) |
| 0x70 | float4 | |
| 0x80 | float4[8] | `0x84`, `0x88`: `gsys_user2` (32 B record) indices — when bits 31..30 == `10b` (`0x80000000`), record index is `(w & 0xfffff) + gsys_material_id`, holding bindless texture handles at `+16..+28` **C**; `0x90`: `(1, 1, 1, 1)` (`0x9c` also acts as a VS UV scale) **C**; `0xa0..0xbc`: shape bounding box **C**; `0xd0`: placement position/data **C**; `0xf0`: `(1, 1, 1, 1)` colour multiplier on lit colour **C** |

**Neutral:** the world matrix, `0x60 = 1.0`, `0x90 = (1, 1, 1, 1)`, `0xf0 = (1, 1, 1, 1)` (leaving `0xf0` zero blacks out lit colour), and zeros elsewhere. A per-instance word at `0x84`/`0x88` with bits 31..30 != `10b` makes the shader skip the `gsys_user2` storage lookups (`select((w & 0xc0000000) == 0x80000000, ...)`).

## The skeleton palette (`gsys_skeleton`, VS c6 or c7) and skinning

The archive declares 48 B (one 3x4). The game binds the whole palette: up to 280 entries, 13,440 B in the pool slot.
The block binds as `smooth + rigid` entries of the shape's skeleton.

### Entry layout

Each entry is a 3x4 row-major matrix (three float4 rows, 48 B). The vertex shader reads entry *k* at `c6 + k*48`.
**C** from the vertex shaders `025595e36d04893e` (smooth) and `8a55b05fa43cab67` (rigid).

### The vertex shader

- **Smooth skinning** (attributes `_i0` = Generic6, uint4, and `_w0` = Generic4, 4 weights):
  `p' = Σ_k w_k · (Pal[i_k] · (p, 1))`.
  Programs with `_i1`/`_w1` (attr bits 6575, 14511) take 8 influences the same way.
- **Rigid skinning** (`_i0` only): `p' = Pal[i_0.x] · (p, 1)`.
- **Then** `view = view3x3 · (p' + shape[0x40]) + view.t`.

The skinned path **does not read the shape block's world matrix** (c4 0x00-0x2c); it reads only the shape's world
offset (c4 0x40). So the palette carries the model's world transform, relative to that offset. **C**

### The writer: `ubo_shape_block_write` (`f_81500200`)

Despite its label, this function writes the palette. With `skel` = the bfres skeleton resource `[obj]`, and
`bone_world[]` the model's bone world matrices at `[obj+0x20]` (64 B each, column-major 4x4):

| Entries | Formula |
|---|---|
| i < `skel+0x3a` (the smooth count) | `Pal[i] = bone_world[mtx_to_bone[i]] × inv_model[i]`, where `inv_model` is `skel+0x20` (3x4 each, 0x30 apart) |
| smooth ≤ i < smooth + `skel+0x3c` (the rigid count) | `Pal[i] = bone_world[mtx_to_bone[i]]`, transposed to 3x4 rows, with no inverse |

`mtx_to_bone` is `skel+0x18`, s16 entries. The result goes to the copy given by `w1` (`[obj+0x38] + w1*0x48`, then
`f_800a8df0`), and `f_800a9510` / `f_80021a00` flush it. **C** (disassembly)

### Bind pose for the zoo

`bone_world = model_world × bone_bind_model_space`, and `inv_model` is the inverse of the bind pose. So:

- each **smooth** entry = `model_world` (as 3x4);
- each **rigid** entry = `model_world × bone_bind_model_space[mtx_to_bone[i]]`.

Set the shape's world offset (c4 0x40) to 0. These are the BFRES FSKL fields (MatrixToBoneList, InverseModelMatrices,
smooth and rigid counts), the same fields `tools/dump/bfres.py` reads.

### Shapes with no skin weights

Shapes with no skin weights use the shape block's world matrix (c4 0x00). For a shape bound to a bone, that is
`model_world × bone_world` (I).

## The per-view small block (`gsys_scene_material`, c7, 240 bytes)

The archive names every member (`work/graphics/manifest/reflect/Model__model.json`).

The ones the lighting uses:

| Offset | Name |
|---|---|
| 0 | `p_dynamic_cloud_ratio` |
| 4 | `p_dynamic_depth_shadow_scale` |
| 8 | `p_dynamic_depth_shadow_off` |
| 24 | `p_dynamic_exposure` |
| 32 | `p_dynamic_diffuse_ambient_intensity` |
| 36 | `p_dynamic_specular_ambient_intensity` |

The rest are the `p_dynamic_vis_*` debug-visualisation switches (48-208) and `p_dynamic_debug0..3` (224-236).

**Neutral:**

- cloud ratio 0;
- shadow scale 1, offset 0;
- exposure 1;
- both ambient intensities 1;
- `vis_non_mask_color_scale` (128) 1;
- every `vis_*` enable 0.

Writers: `f_814f2c80`, `f_80680730`, `f_80075d40` (not read here).

## Gaps

- m3: not size ratios (see the table); m6.y = 1 with a dummy projection1; m10, m11, m13, m17 (zero), m20, m24 (zero)
  and most of m25: meaning not established.
- m19: who writes the debug colour table into the Sage Room's main view (not Kokiri's), and why.
- m4 vs m0: both captures had a still camera, so "last frame's m0" is not checked by bytes.
- m7's form (`cascade[i] * inverse(view)`): needs the light's matrices.
- Which of the three view 4x4s (`+0x168`, `+0x1a8`, `+0x1e8`) is jittered: none was jittered in the captures (TAA off or
  zero jitter).

## Checked against captured bytes (`debug.blockdump=1500`)

Two frames were dumped at present 1500 by the bridge's `debug.blockdump` switch: the Sage Room zoo (`zoo_static`
overlay, run `work/oot/runs/blocks_sage`) and Kokiri (`kokiri_outdoor` golden overlay, run `blocks_kokiri`). Each
binding is a line of `blockdump.tsv` (program, stage, slot, address, size, offset in `blockdump.bin`). The main view's
camera block is the 0x3500-byte c3 bound by the most draws (857 in the Sage Room). The Sage Room values are in
`tools/dump/block_layouts.json` → `reference_sage_room` (checked word for word against the dump).

Consistency checks that hold in both scenes:

- the view 3x3 is orthonormal (|RRᵀ - I| < 2e-7, det 1);
- m0 +0x30 = proj · view (relative error < 3e-8); m0 +0xb0 is the inverse of the view (< 7e-6);
- m22 +0xe0 · proj = I (< 2e-7); m22 +0x40/+0x70/+0xa0 equal m0's view, inverse view and projection exactly;
- m1 and m22's scalars equal the formulas of n, f, a and t = tan(25°) to float precision;
- the projection is OpenGL style: row 2 is `(0, 0, -(f+n)/(f-n), -2fn/(f-n))`, row 3 `(0, 0, -1, 0)`: depth -1..1, not
  reversed;
- m21 equals the documented defaults word for word (no light cluster in either scene);
- m5 rows 0-2 are the ShadowClouds projection, rows 3-5 `(1,0,0,0), (0,1,0,0), (0,0,1,0)`.

The per-member results are in the layout table above (C now means "the bytes agree" where they say so).

**Shape and skeleton (C):**

- **The world offset.** Shape +0x40 plus the 3x4's translation gives each prop's placed position (see the table).
  318 of 331 distinct shape blocks have a rotation-and-uniform-scale 3x4.
- **The skinned shape (Link).** Its world matrix is the identity and its offset (0, 100, 0); the one skeleton palette
  (bound at VS c6 or c7, 0x3480 B) has all 280 entries non-zero, each a rotation with scale 0.96-1.004 and
  translations under 1.3, so the palette is relative to the offset.
- **Other shape words:**
  - `+0x60`: float4 `(1, 0, 0, 0)` in 316 blocks; `+0x90`: `(1, 1, 1, 1)` in 316; `+0xf0`: `(1, 1, 1, 1)` (multiplies lit colour);
  - `+0x80`: u32 `(0, 0x2000000, 0x2000000, 0)` in 300; 11 have `+0x84` / `+0x88` with bits 31..30 == `10b` (`0x80004206`), indexing 32 B records `(w & 0xfffff) + gsys_material_id` in `gsys_user2` (bindless handles at `+16..+28`);
  - `+0xa0..+0xbc`: bounding box; `+0xd0`: placement.

**c7 (`gsys_scene_material`):**

| Field | Sage Room | Kokiri |
|---|---|---|
| cloud ratio | 1 | 1 |
| shadow scale, offset | 1, 0 | 1, 0 |
| **`p_dynamic_exposure`** (24) | **0.2778** | 0.4492 |
| diffuse and specular ambient intensities | 1, 1 | 3.772, 3.772 |
| the `vis_*` debug values | color scale 0.5, mask colour (1, 0, 0, 0.8), dot pitch 256 / 2.0, invalid colour (1, 1, 0, 1), range (0, 0, 1, 1) | the same |

`p_dynamic_exposure` is not the exposure of the environment block or the exposure record (0.125 / 2^-8): its relation to
them is not known.

## Conventions: handedness, depth, winding

From both captures (the camera block bytes and the drawlog's raster state); **C** unless marked:

- **World:** right-handed and Y up. The view 3x3 (c3 +0x00) and the inverse view (c3 +0xb0) have determinant +1. The
  main light's elevation goes into +Y ([sun-direction.md](sun-direction.md)).
- **View space** looks down -Z. Projection row 3 (c3 +0xa0) is (0, 0, -1, 0), so w = -z_view.
- **Depth** runs 0..1 with the far plane at infinity, not reversed. Row 2 (c3 +0x90) is (0, 0, -1, -0.2), so
  z_ndc = 1 + 0.2 / z_view: 0 at the near plane (0.2) and 1 at infinity. Row 0 (+0x70) is 1.2063 and row 1 (+0x80)
  is 2.1445 (1/tan(fovy/2), fovy 50°, aspect 16/9). The same in both scenes.
- **Winding:** NVN polygon state front = CCW (1) in every draw of both captures. Cull is back (2) in most draws, none
  (0) in 44 / 181, front (1) in 1 / 10.
- **Viewport:** the bridge's Vulkan viewport is y-flipped (`vp 0,1080 1920x-1080`). That is the translation of NVN's
  lower-left origin, so CCW is counted in NVN's y-up window space (I: the bridge's flip preserves NVN's winding).
