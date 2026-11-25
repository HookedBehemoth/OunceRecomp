# The ambient probe: env cube, sky SH, the ambient record and its env words

This page gives what the Model shaders' ambient terms read and how the game makes each input, so the zoo can compute
them from game files and its own passes instead of captures. Marks are as in [blocks-camera.md](blocks-camera.md):
**C** confirmed (shader IR, the game's code, or captured bytes reproduced), **I** inferred.

The parts:

1. **The ambient record** (`gsys_user1`, 0xc0 bytes): its sky SH comes from `sky_analyze`, its cube mean from
   `cube_map_probe_analyze`.
2. **The env cube**: one 128x128 face captured a frame at the camera's look-at point, then copied into the probe cube's
   mips by `texture_cube_map` draws (`gsys_cube_map`, 8 mips).
3. **The env words**: 0x220/0x224 (palette bounce scales), 0x440/0x444 (the SH ambient switch), 0x460..0x46c (a palette
   colour) and 0x610 (the cube's mip count - 1).

What the Deku Tree needs first: env 0x440 = 0x444 = 1 and 0x220/0x224 from the palette. With these the Model FS takes
its diffuse ambient from the SH branch (bake lightmap ⊗ sky SH + baked light), not from the cube. The zoo sets them to 0
today, so its room is black ([zoo.md](zoo.md) slice 17). The Deku Tree's sky SH is zero (its sky LUT is black), and the
capture's record says the same. The cube then only feeds specular.

Sources: the captures `texdump2_sage`, `blocks2_sage`, `sample_{dekutree,kokiri_day,hyrulefield_child,
kakariko_child,hyrulefield_adult}` (present 1500); `work/handover/tools/ambient_record.py <run>` recomputes the
record's GPU words from each run's own inputs.

## 1. The ambient record (`gsys_user1`)

It is the exposure object's `+0xc0` storage buffer (`exposure_light_buffers_create`). It has two copies, used in turn
(0x120671f00 / 0x120681f00). The Model programs read it as storage L2 (`gsys_user1`, 192 bytes bound). Other readers:
the cube-capture draws, `volume_fog` 879 (`SceneShadingAnalyzeInfo`) and `light_probe_interpolator`.

| Offset | Contents | Writer |
|---|---|---|
| +0x00 | 4 luminance sums (0 in every capture) | the GPU luminance passes (palette-chain.md) |
| +0x10, +0x20 | exposure, the same float4 twice: `scene+0xdb0 × exposure object +0x3a8` | CPU, `exposure_light_readback` **C** |
| +0x30 | sky SH L0 (rgb, w 0) | `sky_analyze` **C** |
| +0x40 | sky SH L1, the **y** (up) term | `sky_analyze` **C** |
| +0x50 | sky SH L1, the z term | `sky_analyze` **C** |
| +0x60 | sky SH L1, the x term | `sky_analyze` **C** |
| +0x70 | 0 | - |
| +0x80 | the probe cube's mean colour, rgb | `cube_map_probe_analyze` **C** (code) |
| +0x8c | its luminance `0.2989 r + 0.5866 g + 0.1144 b` | `cube_map_probe_analyze` **C** |
| +0x90..+0xbc | 0 | - |

**Each frame:**

1. `exposure_light_readback` (CPU) writes +0x10/+0x20 and zeroes +0x30..+0x8f (`memset(+0x30, 0, 0x60)`).
2. The two compute programs then atomically add into the zeroed words. They run on the async compute list at the
   frame's start (`lr 0x80665580` / the main list `0x8007b0c8`), before any Model draw.

The zoo can do the same: zero the record, then run both dispatches (they add, they do not store), or compute them on
the CPU with the formulas below.

### 1a. `sky_analyze` (AglShader.sharcb, compute `499dbfd0721d2858`) → +0x30..+0x6c

- **Dispatch:** `exposure_record_pass` (`f_80291ab0`), 1x1x1, one 32x32 group (1024 samples).
- **Bindings:** c3 = the exposure object's light block (`+0x150`, 64 bytes, below); s0 = the record; the texture at c0+0x30
  is the main view's sky LUT. That is LUT set 1's 256x256 RGBA16F output (Sage `#458`, Deku `#459`; the LUT pass is in
  [sky.md](sky.md)), linear, clamp to edge.
- **Per invocation i** (i = 32·y + x):
  - `z = 1 - (2i + 1)/1024`, `r = sqrt(1 - z²)`, `φ = 2π·frac(0.618034·i)`, `d = (r cos φ, r sin φ, z)` (a Fibonacci
    sphere; d.y is up).
  - `t = sat(0.5·dot(d, L.xyz) + 0.5)` with L = c3 +0x00 (the direction to the sun).
  - `s = LUT(u = 1 - acos(t)·2/π, v = 0.5·d.y·c3[0x0c] + 0.5)`.
  - `c = s.rgb · s.a · c3[0x10]`.
  - The fog blend: `f = sqrt(sat(4·c3[0x2c])) · (sat(d.y·c3[0x0c])^c3[0x24] · (c3[0x28] - c3[0x2c]) + c3[0x2c])`,
    then `c = lerp(c, c3[0x30].rgb, f)`.
- **The adds** (each × 4π/1024):
  - +0x30.rgb += 0.282095·c;
  - +0x40.rgb += 0.488603·d.y·c;
  - +0x50.rgb += 0.488603·d.z·c;
  - +0x60.rgb += 0.488603·d.x·c.
- **Check:** reproduced in all six captures to ≤ 5e-5 absolute (Sage +0x30 = (0.055814, 0.182653, 0.488379) against the
  captured (0.055818, 0.182661, 0.488387)) **C**. The Deku Tree's LUT is zero, so its SH is zero (the capture's bytes say
  so too).

**The light block** (exposure object +0x150, 64 bytes), written by `exposure_light_readback` (0x80357a38..0x80357a64)
from the env-param object P = `[scene+0xc98]`:

| Offset | Contents | Sage | Kokiri day |
|---|---|---|---|
| +0x00 | `-normalize(P+0x6c0)`: the direction to the main light (= -env m5) **C** | (-0, 1, -1.6e-7) | (-0.284, 0.775, 0.565) |
| +0x0c | P+0xaf0 | 1 | 1 |
| +0x10 | exposure object +0x37c: component 1 of the palette vector value 0x35 (`f_803e2380`; = SkyLightAdhocScale in both captures, I) | 2 | 1 |
| +0x14..+0x1c | 0 | | |
| +0x20 | `k > 0 ? max(P+0x960, 0) : 0`; P+0x960 = max(palette value 0x4f, 0) (= AfParam_attenuationForGrd, I) | 1.6 | 0 |
| +0x24 | `k > 0 ? P+0x980 : 1`; P+0x980 = max(value 0x50, 0.5) (= AfParam_attenuationForSky, I) | 2 | 1 |
| +0x28 | `k > 0 ? max(P+0x9a0, 0) : 1`; P+0x9a0 = 0.3 (a constant, `scene_env_wm_apply` 0x803dbe6c) | 0.3 | 1 |
| +0x2c | `k = scene+0xdac × P+0x9cc` (2^-EV' × FogColor.a) | 0.0875 | 0 |
| +0x30 | P+0x9c0..+0x9c8: FogColor.rgb (**C**, the bytes match the palette) | (0, 0.023, 0.052) | (0, 0, 0) |
| +0x3c | 1 | | |

`scene_env_wm_apply` writes P+0x960/0x980/0x9a0/0x9c0/0x9cc (0x803dbe50..0x803dbe80). The palette indices (0x4f, 0x50,
0x35) are named by value only (I).

### 1b. `cube_map_probe_analyze` (AglShader.sharcb, compute `ab7699ee7f536755`) → +0x80..+0x8c

- **Dispatch:** `env_cube_exposure_pass` (`f_802952b0`, from `pass_env_cube_compute`), 4x4x6 groups of 16x16.
- **Bindings:** s0 (and s3) = the record; c3 = the main camera block (only m12 +0x400/+0x404 are read); c4 = 16 bytes
  `(n = 64, n = 64, lod = 1, -)`; the texture at c0+0x40 = the probe cube (`gsys_cube_map`, Sage `#467`, others `#469`),
  sampler 258 (trilinear, clamp). s2 = ProbeReference is bound but not read.
- **Per invocation:** face = group z. `(u, v) = (i/(n-1) - 0.5, j/(n-1) - 0.5)` with `i = 16·group.x + local.x`. This
  is an n x n grid that spans each face edge to edge. The value is the cube sample at LOD c4[8] (1) along that face
  direction, times `|a|^m12.y · m12.x / (n·n·6)`. Here `a` is the sample's alpha (1 for this R11G11B10F cube) and m12 is
  (1, 1) in every capture.
- **The adds:** a subgroup sum, then an atomic add of R, G, B and `0.2989 R + 0.5866 G + 0.1144 B` into +0x80, +0x84,
  +0x88, +0x8c **C** (IR). So +0x80 is the cube's mean colour and +0x8c its mean luminance.
- **Check, not closed:** the captured +0x8c equals the luminance of the captured +0x80.rgb (C). But the mean of the
  texdumped cube (taken at the end of the scene pass) is 1.04 to 1.31 times the record. That is about 1.25 in the
  outdoor and Sage captures, more in blue than in red, and 1.04 in the Deku Tree. The cause is not found (I: the cube
  the dispatch reads at the frame's start is an older state). The capture that would settle it is in "Open" below.

## 2. The env cube

### 2.0 The chain, traced (slice 36)

Three steps on the worker list (frame-passes W6, W7), then the analyze on the main list (M7c). Addresses are labels in
games/oot/labels.txt; **C** = read in the listing (and seen in s30_kokiri_keys / s32_kokiri_fog where a capture can
show it), **I** = inferred.

| # | step | recorder | condition | what | capture |
|---|---|---|---|---|---|
| 1 | **capture one face** into the raw cube | `layer_decals_static_shadow+0xe4` → `pass_env_cube_capture_gate 80288be0` → `pass_env_cube_capture 80288d10` → `pass_env_cube_capture_face 80288e50` | view `+0x54dc` bit 2; the manager `[x0+0x1f0]` (= `[scene+0x30f0]`, the object whose `+0xb30` is the level count of env 0x610) set; `[[x0+8]+0x540] == 1`; per entry (`+0xef0`, count `+0xee8`, stride 0x1c0) `+0x160` set; faces `[+0x1b8]` up to `min([+0x1b9], 6)` (the writer of +0x1b8 / +0x1b9 is **not found**) **C** | the 128² face of the raw cube (R11G11B10F, 8 mips; s32 `#637`) at the face `[entry+0x18c]` | s30 / s32 kokiri: one face a frame **C** |
| 1a | — face camera | `pass_env_cube_camera 8025e740` | | rotation = `g_84ea18c0[face]` (0x24-byte 3x3, built at init by `pass_env_cube_face_table 80ec4220`: sead LookAtCameras at the origin, face 0..5 = +X up +Y, −X up +Y, +Y up +Z, −Y up −Z, **−Z** up +Y, **+Z** up +Y, `g_83f49338`); eye = entry +0x178 (its writer not read; the captures put it at the look-at point, 2a); fovy π/2 (`0x3fc90fdb`), aspect 1, near / far entry +0x184 / +0x188; target layer = face (`pass_env_cubemap_face`: +0x3ac = face, +0x3b0 = mip) **C** | the capture's face matrices (2a) match faces 0, 1, 2 **C** |
| 1b | — clears | `pass_env_cubemap_face` (+0x8025e8ec), `pass_clear_helper` (+0x80288f94) | | depth to 1 only; the colour is **not cleared** **C** | s32 `clear mask 0x100` twice **C** |
| 1c | — listener phase 0 | `[mgr+0x1140]` vfunc 0, flag word `3` | | may clear the flag bits that gate 1d / 1f | |
| 1d | — the cube-map draws | `pass_key_draw(mgr+0x258, cmd, key mgr+0x48)` (+0x80289030) | flag bit 0 | the job draws of the cube lists (`cull_cpu_shapes` 0x8009bb80, the cube-map path 0x8009fa08..0x8009fcfc: materials with `gsys_cube_map` or `gsys_cube_map_only`, material +0x160 bits 4 / 5, entry bits 2 / 3), with their **cubemap** slot programs; the terrain's own cube programs (`804383bc`) | kokiri 135, deku 108 draws, one camera block **C** |
| 1e | — listener phase 1 | `[mgr+0x1140]` vfunc 0 (+0x80289058) → `f_80279e10` → `sky_draw` (the cube sky `[scene+0xca0]`'s set, the cube's view block), then the vfx (`9664d94c`, out of scope) | | the sky drawn **after** the scene with depth test on, write off | `92d275bc` bt 80279ebc < 8028905c **C** |
| 1f | — the second key | `pass_key_draw(…, key mgr+0x148)` (+0x802891a0) | flag bit 1 | | no draws in either capture |
| 1g | — listener phase 2 | (+0x802891c4) → `8027a258` | | the baked lights `bake_light_resource` (2a item 3) | kokiri 6, deku 156 **C** |
| 1h | — face end | `pass_env_cube_face_end 802b7f70` | | `entry+0x18c += 1`; at 6 with `+0x198` bit 0 → step 2 | |
| 2 | **the raw cube's mips** | `pass_cubemap_filter_caller 8086e790` (from 1h, or from `pass_env_cube_capture` when `+0x1b9 > 6`) → `[entry+0x1b0]` vfuncs → `pass_cubemap_filter_mips 807d2fa0` → `pass_cubemap_filter 807d3000`; with no filter object: `pass_cubemap_gaussian_caller 80275b40` (agl_common `cubemap_gaussian`) | after the sixth face | agl_common **`cubemap_mipmap`** (the program table `[[g_84caa4a8]+0x10]` index 183 = 0x5b8/8; the table's name pointers at 0x84c23e38 + 16·i: 46 `texture_cube_map`, 182 `cubemap_filter_ggx`, 183 `cubemap_mipmap`), option USE_CUBEARRAY "0"; for mip m = 1 .. levels−1: all six layers as MRT (mask 0x3f), ubo A (0x130 bytes, below), ubo B (0x10 bytes) = (float)(m − 1) **C** | not in s30 / s32 (one face a frame; the filter runs only on a sixth face) |
| 3 | **copy into the probe cube** | `pass_vegetation_compute` (+0x138) → `pass_env_cubemap 8025fee0` | object +0x40 bit 0 set, bit 7 clear; the raw ring `[[obj+8]+0x228]` has ≥ 2 entries | agl_common `texture_cube_map` (table index 46; 47 for a cube array) into `gsys_cube_map` (`#469`, Sage `#467`), every mip, `[+0x3a]` faces from `[+0x39]` mod 6, blend CONSTANT_ALPHA with `[+0x18]` (0.2); **while `[+0x18] ≥ 1`: all six faces, no blend, and `[+0x18] = max([+0x18] − 1, [+0x1c])`** (0x80260068) **C** | 2 faces x 8 mips, bc a 0.2 **C** |
| 4 | **the analyze** | `pass_env_cube_compute 80295060` → `env_cube_exposure_pass 802952b0` | | `cube_map_probe_analyze` (ab7699ee) 4x4x6 over the probe cube at LOD 1 → gsys_user1 +0x80..+0x8c (1b) | **C** |

**Ubo A of `cubemap_mipmap`** (0x130 bytes, constants `g_83e414a0` (0,1,0), `g_83e40ba0` (0,0,1), `g_83e405c0` (−1,0,0),
`g_83e409c0` (0,−1,0), `g_83e40760` (1,0,0), `g_83e404c0` (0,0,−1), w 0): six 0x30-byte face bases
- +0x00: (0,1,0), (0,0,1), (−1,0,0); +0x30: (0,−1,0), (0,0,1), (1,0,0); +0x60: (1,0,0), (0,1,0), (0,0,−1);
- +0x90: (1,0,0), (0,−1,0), (0,0,1); +0xc0: (1,0,0), (0,0,1), (0,1,0); +0xf0: (−1,0,0), (0,0,1), (0,−1,0);
- +0x120: (float) the first layer (0 for a single cube: `pass_cubemap_filter_mips` passes 0 when the texture has 6 layers).

**The filter object** is made by `texdata_model_procedural` (+0x11c, `pass_cubemap_filter_init 80ddaa10`, vtable
`g_84c1b298`) and stored at `[scene+0x30f0]+0xef8`, which also clears `[scene+0x30f0]+0xcb8` bit 0 **C**. That the cube
entry's `+0x1b0` is this object is **I** (the copy into the entry was not read), so step 2 takes `cubemap_mipmap` (I) and
`cubemap_gaussian` only when no object exists.

**What the zoo's still frame takes from this** (its frame is the game's first after a load):
- the six faces in the order 0..5 (the steady state of one face a frame), each with the game's face camera;
- step 2 once all six are in (the same condition as the game's);
- step 3 with `[+0x18] ≥ 1`: six faces, unblended (the first fill). Its initial value is not read; a value below 1 only
  blends towards the same raw cube, so a still converges to the same result;
- step 4 unchanged.

**Slice 37 (code):** the cube lists are culled per cube camera in `cull_cpu_shapes` (0x8009fb3c..0x8009fc74: cameras
`[scene+0x30f0]+0xf20`, count `+0xf18`; the instance sphere within the camera's near / far `+0x1c8` / `+0x1cc` (Kokiri
45, Deku 100) and 4 planes, then entry bits 2|3). scene+0xe74 (the cube sky's s2) = SkyCubeMapCoef x env 0x388;
scene+0xdbc = max(CubeMapFogDensityScale, 0.001). Bindings: `cubemap_mipmap` VS c3 = ubo A, FS c3 = ubo B;
`texture_cube_map` c3 +0x20 diag(2,2,2,1), +0x60 face, +0x100 mip.

**The cube cull (slice 38, C unless marked).** `cull_cpu_shapes` builds the cube lists only for an instance whose
`[[item+0x38]+0x24]` bit 5 is set (0x8009fa08; set when one of its material entries has bit 2 or 3, `model_shape_flags_from_material` 0x80518380),
when `[scene+0x30f0]` exists, `[[scene+0x2f08]+0x540] == 1` and the camera count `mgr+0xf18` ≥ 1. Then, per cube camera i
(`[mgr+0xf20]`, one a face rendered this frame):
- the instance sphere `[item+0x60]` = (x, y, z, r) goes into the camera's view (`+0x108`); depth = -z;
- culled when `near - r > depth` (`+0x1c8`, 0x8009fc18) or `far < depth - r` (`+0x1cc`, 0x8009fc2c);
- culled when the largest of the four side planes (`+0x8`, (n, d) each) gives `n·p - d ≥ r` (0x8009fc50);
- otherwise bit i of the instance's camera mask is set, and each shape whose material entry has `& 0xc` (0x8009fcfc)
  goes into the cube list at LOD `min(mgr+0xf1c, [item+0x17] - 1)` (0x8009fc84..0x8009fcbc; that +0x17 is the LOD
  count is **I**). `mgr+0xf1c = mgr+0xa = 16`, so the last LOD.

The cameras come from `env_cube_frame_setup` (f_8035d6a0; f_8035c940 ← job_calc_runner). Per face it sets the face's
look-at camera (eye = the unit's `+0x278`, 0x8035dbb0, directions g_84ea18c0) and the projection through
`view_camera_set` (f_8035a410 → sead_persp_proj_inline_b: fovy π/2, aspect 1; near / far stored at 0x8035ab9c /
0x8035aba0, the planes at 0x8035b064..0x8035b1f4). Near = `mgr+0x10` when > 0, else the unit's; far likewise with
`mgr+0x14` (0x8035d988..0x8035da4c):
- `mgr+0x10 = 0.1`, `+0x14 = 100`, `+0xa = 16`, `+0xb = 1` (texdata_model_procedural 0x80ddabdc);
- `env_cube_cull_far_set` (f_80ea2d60) then sets `mgr+0x14 = 45` when the graphics mode byte `[g_84e5e258]+0x2e5` is 0,
  else 100. gfx_system_update (0x831dff00) copies that byte from +0x2e4, which f_803ed930 (0x803edad8) writes from
  the env object's vfunc +0x180.
- The mode's file source is **I**: GameBancParam `RenderingMode` (enum, `gamebancparam_rendering_mode_parse` f_80f5d470:
  the hash's index in g_83f38bb0). Kokiri, Sage and Hyrule Field have index 0; the Deku Tree has 1. That agrees with
  the captures (the cube sky view blocks' +0x70: Kokiri 45, Deku 100) and with env 0x454 (0x80498604:
  mode 0 → 0.2, else 0.5).
- The units' own near / far (`cubemap_unit_pool_init` f_80911e10, agl CubeMapMgrParam Common: 0.1 / 10000) are the
  face draw's projection (2a). They are not the cull's.
- The cube sky (f_80279e10 → sky_draw) reads this camera's `+0x1c8` / `+0x1cc`, so its view block has 0.1 / 45
  (Kokiri), not 0.1 / 10000.

The terrain is not in `cull_cpu_shapes`. Its tiles go through its own job, and that job's cull is not read: the game
draws 55 terrain tiles in a Kokiri face and 88 in a Deku face.

**The face draws' system textures** (slice 38). `env_cube_frame_setup` refreshes the cube context's system texture
objects from `mgr+0x1148 + 8i` when non-null (0x8035d804..0x8035d8a0). Only slot 16 (`gsys_ssao`) is found set:
White2D (agl primitive 7) at 0x800750f0 (f_80074b60), 0x80077290, 0x8007c67c, 0x8034e378, 0x803511c8 and 0x8035293c.
No writer of slot 5 (`mgr+0x1170`, `gsys_shadow_prepass`) was found. The searches tried were:
- every store at offsets 0x1148..0x11ff;
- the candidates 0x806974d8 (pass_copy_color_buffer) and 0x8048c120 (a texture object), both unrelated.

The capture agrees (s32_kokiri_fog, every model face draw): the only non-material textures are 4x4 agl primitives
(image #6 with sampler 258, #11 with 259), the terrain's material array and the 260² bake textures. No screen-sized
mask and no cascade are bound.

**The cube sky's depth state:** test on, write off, EQUAL (the captures' dt 1 dw 0 dop 2, s32_kokiri_fog and
s30_dekutree_keys; dop is the Vulkan op, since the terrain prepass logs 1 = LESS). It draws after the scene. The state
block in sky_draw is not read. The copy's sampler (`texture_cube_map`) is 258 in the capture.

**Open (slice 36):** the writer of entry +0x1b8 / +0x1b9 (the face range a frame) and of the eye (+0x178); the initial
`[+0x18]` / `[+0x1c]` of `pass_env_cubemap`'s object; that `[entry+0x1b0]` is the `cubemap_mipmap` object;
`pass_env_cube_camera`'s face-0 branch (B11..B32: `f_8353fd20`, `f_8353c990(…, 6 layers)`, `f_8353ed30`; it runs only
when +0x18c is 0, I: the cycle start); the bake-light list (2a item 3); the cube sky `[ca0]` bake (sky.md row 4 already
traces it; the zoo does not make it).

### 2a. The capture (pass-manifest 4b)

- **Target:** a 128x128x6 R11G11B10F cube with 8 mips (the raw capture: Sage texture id 904, Deku id 905 = `#637`). It
  has its own 128² D32F depth (`pass_cubemap_depth_alloc`, "render_cubemap_depth").
- **One face a frame.** Every capture's frame draws into one face. Its camera block (c3) is a separate 0x3500 block
  (Sage 0x120690000, Deku 0x1206a0000):
  - **The view: eye = the camera's look-at point**, `camera eye + focus · forward`, the same focus that the sun-shadow
    splits use ([shadows.md](shadows.md)). It is the main camera's position in all six captures: the y matches to the
    last digit, and xz is near env 0x230 (Deku 3.585 ahead of the eye, Sage 3.5, Kokiri 3.83) **C** (bytes).
  - The basis is axis-aligned: forward = -row 2. Deku's face looks along -X (right (0,0,-1), up +Y), Kokiri's along
    +X, and Kakariko's along +Y (right +X, up +Z).
  - **Projection:** 90° (m1 +0x118 = π/2), aspect 1, near 0.1, far 10000; GL form `P[2][2] = -1.00002`,
    `P[2][3] = -0.2` **C**. m2 = (128, 128, 1/128, 1/128); m12 = (1, 1, 1, 1); m18 +0 = 0x44.
  - **The layout of the result** is the standard cube layout (+X, -X, +Y, -Y, +Z, -Z; texel row 0 at the top as the
    sampler addresses it). Two checks on the dumped probe cubes: in the Sage Room, layer 2 is the dark ceiling and layer
    3 the bright water floor; in Kokiri and Hyrule Field, the side layers have the sky in their top rows. So the zoo
    renders each face with its usual Vulkan cube-face views and checks the result by sampling, not by copying the
    game's matrices (I).
- **The environment block** of the capture draws is a byte-identical copy of the main view's env block (3 captures,
  0 words differ) **C**. So lights, exposure and fog are in the main view's space. They also bind the same ambient
  record.
- **What draws into a face, in order** (Deku Tree, rt 5):
  1. **The sky:** `sky_postfx_sky` (`92d275bc43ace7ba`, or `968d9ab28005bb23` in the Sage Room) with LUT set 2 and the
     cube's sky view block (identity rotation; [sky.md](sky.md) "Sky into the cube capture"). No blend, depth off.
  2. **The scene:** the job draws of the shapes' **cubemap** slot programs (program-selection.md slot 7).
     - Deku Tree: 108 draws, 7 distinct vertex buffers. Mostly terrain (`cec7da99…` 57, `762c6821…` 31, `1a60ea2f…`
       7, `b8e7ff79…` 4, MaterialAlb arrays), then a few models: Wood_SwitchShutter, Rock_Deku_Stopper,
       Wood_Deku_UmeCliff_Near and two SpiderWebs.
     - Sage Room: 53 draws of the room's own models (Stone_TBoxPedestal 33, the Rock_SageRoom_* parts,
       Obj_BrokenRock, SageRoom_Tenkyu).
     - Which instances qualify is open: not every main-pass model is drawn (the Deku Fence is not).
  3. **The baked lights:** `bake_light_resource` (AglShader.sharcb).
     - Variants: LIGHT_TYPE 0/2 = `1db60f10018f042b` (VS `df1d3abb…`, FS `bacb8fc3…`: flat `cColor`); 1 =
       `b3478a1409526492` (FS `8060a5de…`: spot, `cDir` +0x40, `cOuterCosAngle` +0x4c, discards outside the cone).
     - Each draw is a 240-index light shape: a sphere of radius 0.1 or 0.06 from `cWorldMatrix` (ObjectUBO +0x00).
       Its colour is `cColor` (+0x30, e.g. (36.0, 26.5, 13.4, 1)).
     - Blend SRC_ALPHA / ONE_MINUS_SRC_ALPHA, depth test on, no depth write.
     - Deku 156 draws, Sage 1-2. Their source (the bake's light list, I) is open.

### 2b. The copy into the probe cube (pass-manifest 4)

- **Program:** agl_common `texture_cube_map` (`1edafd4859845f24`: VS `01de0c1cc9aae946`, FS `a9b8dadc667bafde`).
  - **VS:** it makes the face's direction from the corner index and the face number c3[0x60]. Its position is
    `c3[0x20..0x5c] · dir`.
  - **FS:** it samples the source cube along the interpolated direction, with implicit LOD (sampler 258, trilinear),
    and outputs it unchanged (NaN → 0).
- **The draws:** `pass_env_cubemap` (`f_8025fee0`) → `pass_env_cubemap_face` (`f_802631a0`, which sets the target face
  and mip).
  - It renders mips 0..7, from 128 down to 1.
  - Each mip covers `[x28+0x3a]` faces, starting at face `[x28+0x39]` and taken mod 6. The captures show 2 faces a frame:
    16 draws, 128,128,64,64,…,1,1.
  - Target: the probe cube (`gsys_cube_map`, Sage `#467`, others `#469`).
  - **Blend** CONSTANT_ALPHA / ONE_MINUS_CONSTANT_ALPHA with blend constant a = 0.2: `probe = 0.8·probe + 0.2·raw`, a
    temporal average.
  - The weight is `[x28+0x18]`. When it is 1 or more, the pass instead writes all 6 faces unblended and lowers it by 1
    (0x80260068) (I: the first fill after a cut).
- **The source's mips:** the implicit LOD reads raw mip k for target mip k. No draw in the captured frames writes the
  raw cube's mips 1..7: they are made by `cubemap_mipmap` only on the frame that captures the sixth face (2.0 step 2,
  slice 36).
  - The dumped probe cubes behave like box mip chains: every mip's mean is within 1-4 % of the 2x2 box of the mip above.
  - The detail differs by 2-22 %: the temporal blend, and faces of different ages.

**For the zoo (a still):**

1. Render the 6 faces at the look-at point into a 128² R11G11B10F (or RGBA16F) cube.
2. Build its mip chain with a 2x2 box filter.
3. Use it as `gsys_cube_map` directly. This is the steady state of the 0.2 blend for a static scene.

## 3. The env words

The procedural struct is copied into env m9 by `scene_env_procedural_update` (`f_80494700`). Its items are 0x8d0
bytes (x28 = item), so env offset = item offset + 0x1f0. `scene` is `[[g_84c9e740]+0x1e8]`.

| env | Contents | Written at | Source | Captures |
|---|---|---|---|---|
| 0x220 | scales the bake's own SH term (`× c6[0x220]`) | 0x804982c4 ← scene+0xddc | `scene_env_value_get(0xc)` (`scene_env_wm_apply` 0x803dab68) = **DirectionalLightBounceScale** (I: Kokiri Noon's 0.75 is the only top-level 0.75) | Sage 1, Deku 1, Kokiri 0.75, Kakariko 1.5 |
| 0x224 | scales the sky SH: `user1 +0x30 × 0.2820948 × c6[0x224]` | 0x804982cc ← scene+0xde0 | `scene_env_value_get(0xd)` (0x803dab7c) = **SkyLightBounceScale** (I) | 1, 1, 1, 1.5 |
| 0x228 | | ← scene+0xed0 | palette colour 0x78's w (0 when scene+0xe36 bit 2 is clear) | 0 |
| 0x440 | the SH ambient switch: the SH result × c6[0x440], the diffuse cube × (1 - c6[0x440]) × c7 +0x20, the specular cube × lerp(1, min(lum(SH) / user1 +0x8c, 1), c6[0x440]) | 0x8049815c | the flags at scene+0xfa8 +0x1f8..: Volume3 → 0, else Volume1 → 1, else (scene+0x1178 bit 5) → 1, else 0. Also sets scene+0x14f0 | **1 in all six** |
| 0x444 | `lerp(1, x, c6[0x444])` on a fog/fade factor in the Model FS | 0x80498180 | Volume0 && !Volume2 ? 1 : 0 | **1 in all six** |
| 0x448, 0x44c | 0x80498188/0x8049818c: 0x44c = 0; 0x448 = scene+0x14f8 | | | 0, 0 |
| 0x450, 0x454 | ← scene+0x1534; 0.5 or `g_83e60998` by `[[g_84c9e740]]+0x2e5` | 0x804985f8 | | (1, 0.2); Deku (1, 0.5) |
| 0x460..0x46c | the SH colour (the rock FS: SH × c6[0x440] × c6[0x460/0x464/0x468]) | 0x80498628 ← scene+0xed4..0xee0 | palette colour value 0x79 (`f_803e2380`, 0x803dc044; I: CubeMapAmbientColor, (1,1,1,1) in the palettes read). In another branch, a colour temperature → rgb (0x803de514) | (1, 1, 1, 1) |
| 0x5f0..0x5fc | ← `f_831fad80(scene+0xc50)` (its +0x1258, +0x125c, +0x11a8, +0x1170) | 0x8049810c | | Sage (1, 200, 1, 1), Kokiri (1, 500, …), HF (1, 1200, 1, 0.9) |
| 0x610 | `textureLod(gsys_cube_map, R, roughness × c6[0x610])` | 0x80498704 | `(float)(level count of the cube - 1)` (`[[x22+0x30f0]+0xb30] - 1`) | 7 |

**The Volume flags.** `f_80b021e0` (a virtual; vtable slot at 0x84bf0ba0) reads eight bools into its object's
+0x1f8..+0x1ff from a hash map at `[[obj+0x30]+0xb0]` (count +0xbc). The keys are murmur3_32 (seed 0) of "Volume0" ..
"Volume7" (0x77668456, 0xa111530f, 0x4e000d81, 0x552950d7, 0x8472bd33, 0xe3ca3043, 0x21a31b6a, 0x40048493) **C** (the
hashes). That this object is the one at scene+0xfa8 is I (the procedural update reads `[sp+0x98] = scene+0xfa8`). What
fills the map is not read. **The zoo sets 0x440 = 0x444 = 1** (every capture, indoor and outdoor).

**In the Model FS** (fence FS `91f5b9d77f262725`, rock FS `d6c27ce7433e3f36`, read with irssa.py):

- the sky SH (user1 +0x30..+0x6c) is combined with the per-texel bake SH (gsys_user2 records → the d1 textures;
  zoo.md slice 13) as an SH product (the L1 cross terms, × 0.2820948);
- the bake's own light SH is added × env 0x384 (2^-EV');
- 0x220/0x224 weight the bake term and the sky L0 as in the table;
- the luminance of the evaluated ambient over user1 +0x8c scales the specular cube when 0x440 = 1.

These programs never read the probe calc block (no LoadGlobal) (C). That block is `light_probe_interpolator`'s and
`volume_fog`'s (below).

## 4. ProbeReference (volume fog 879, light_probe_interpolator)

`ProbeReference` is a separate system: the baked light probes (`probe_bake_load`: "BakeProbe", bkprb/bkprcb; the
150 MB probe calc block).

- It is bound at compute s2 of almost every async dispatch, always the same 0x40-byte buffer (0x823c0580).
- It holds five 64-bit GPU pointers, Sage `0x16ccb0000, +0x40, +0x80, 0x16ccb0e80, 0x16e774e80`.
- `light_probe_interpolator` (`4b03b3040d7cf076`, 8x1x1) and 879 read it with LoadGlobal. ab7699ee binds it but does
  not read it.
- It is not the env cube or the sky SH: the Model ambient above never reads it.
- (slice 27) Decoded: light-probes.md. Its five buffers come from the bkprb / bkprcb / bkprmb files (C, byte for
  byte). The same table (with the other C copy) is the models' and the moss's `gsys_user5`.

## Open

- (slice 26) The Deku Tree's sky SH is zero in the game too. sample_dekutree's user1 (0x120681f00, 0xc0 bytes) has
  +0x30..+0x7f = 0, +0x10..+0x2f = 0.1358, and +0x80 = (0.0171, 0.0129, 0.0027, 0.0130) (C). So the Deku Tree's
  diffuse ambient and its lit areas come from the probe SH and/or local lights, not from user1 (I). The moss mesh
  reads the probe SH through `gsys_user5`: 61 LoadGlobal128 from a ProbeReference sibling at 0x823c0540+0x40, which
  points at 0x16ccb0000, 0x16ccb0040, 0x16ccb0140, 0x16ccb0200 and 0x16d61e200. That data (probe_bake_load
  bkprb / bkprcb) is not in the blockdump (C). A capture that dumps those five buffers would let a decoder of the
  bkprb files be checked. (slice 27: done, probe_dekutree; light-probes.md 3.)

- The +0x80 gap (section 1b). Capture to settle it: in a run like sample_dekutree, texdump the image a **compute**
  dispatch samples (`renderer/vk_draw.cpp texdump_draw` takes only scene-colour draws: add dispatches, here
  ab7699ee's c0+0x40). Or record the ambient record's bytes after the frame's GPU work (a copy at present, not at
  replay).
- (slice 36: the raw cube's mips 1..7 are `cubemap_mipmap`'s, 2.0 step 2.) Which instances the cubemap pass draws:
  the cube lists of `cull_cpu_shapes` 0x8009bb80, the cube-map path 0x8009fa08..0x8009fcfc (material `gsys_cube_map` / `_only`); the per-face cull: 2.0 "The cube cull"
  (slice 38). Still open: the instance sphere's writer (`[item+0x60]`) and the terrain job's cull.
- The bake_light_resource list: where its positions and colours come from.
- What fills the Volume0..7 map; the palette names of values 0xc, 0xd, 0x35, 0x4f, 0x50, 0x79 (named by value only).
