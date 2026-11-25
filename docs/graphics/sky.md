# The sky pass, and what c12/c15 are

Captures: `work/oot/runs/blocks_sage` and `blocks_kokiri`, present 1500, read from the drawlog and the block dump
(`work/handover/tools/drawprog.py <run> <prog>` prints a program's blocks and textures). Machine-readable form:
`tools/dump/block_layouts.json` → `sky`.

Marks: **C** confirmed (bytes or code), **I** inferred, **?** unknown.

## c12 and c15 are the context and environment blocks

They were listed as "the sky blocks". They are not sky blocks. `sysbind_system` (`f_80101ec0`) binds the
system blocks for the non-archive programs (agl, vfx3, sky, post) through `sysbind_ubo_block` (`f_80101060`, formerly
labelled `sky_inscatter_ubo_write`). That helper binds a UniformBlock's current copy to every stage at the location
bytes of its third argument, where c = 3 + location:

| Call | Location word | Slot | Block |
|---|---|---|---|
| 0x80101f2c | 0xfb040404 | c7 | the per-view small block |
| 0x80102020 | 0xfb090909 | **c12** | `view+0x3e0`: the view's **gsys_context** (camera) block |
| 0x80102054 | 0xfb0c0c0c | **c15** | `[ctx+0x598]`: the view's **gsys_environment** block (its first-bind flag `+0xc0` is set here too) |

**C** (code and bytes). In both captures every c12 is the GPU address the model draws bind as c3 (0x124c93500 at full
resolution, 0x124ca3500 for the half-resolution view). Every c15 is the model draws' c6 (0x124c84300). The median read
sizes agree with this: FS c12 reads 2,432 B and FS c3 2,432; FS c15 reads 1,680 and FS c6 1,680
(uniform-buffers.md). So c12/c15 use the layouts in [blocks-camera.md](blocks-camera.md) and
[blocks-environment.md](blocks-environment.md). Nothing new needs filling.

`"SkyInscatter"` is the name `sysbind_system` passes to `f_80104e60` (0x80102f5c) with location 12. That is
probably a named **texture** bind (I: `f_80104e60` is not read), from `[[scene+0xc98]+0x528]+8`. Its siblings are 流体密度, 流体速度, 水面速度 and 室内マスク.

The programs that read c12/c15 in these captures are vfx3 effect programs (c13 emitter, c14 resource) in the
transparent and half-resolution passes (for example `3c7a05d5c007ca62`, `cdf1f603960f0af9`, `93dc0d4607313a39` in
both scenes). The sky programs below do not bind c12/c15.

## The sky

### Passes

| Pass | Program (codes) | Target | Draw | Inputs |
|---|---|---|---|---|
| Sky LUT, twice (passes 1, 2) | `37178ba042499af8` (`c3db4c36cc185af4` / `5638f0cfa2897d74`) | 256x256 RGBA16F, one per LUT set | fullscreen triangle: 3 indices, attribute a0 RGBA16F, stride 16; depth test off, cull back | c3 0xc0 B LUT dimensions; c4 the atmosphere block; texture a 256x32x16 RGBA16F 3D LUT (CPU-uploaded: the skybin, `sky_lut_copy`), trilinear, clamp to edge |
| Sky (Kokiri pass 0x16, 1920x1080 format 122) | `92d275bc43ace7ba` (`47f298834098c29d` / `fd5ed85c82643039`) | the HDR colour (I) | fullscreen triangle as above; **depth test off, depth write off, blend off**, cull back | VS c4 and FS c3: the sky view block; FS c4: the atmosphere block; texture: the LUT pass's 256x256 RGBA16F output, trilinear, clamp to edge |
| Sky into the cube capture (one face a frame, 128x128) | `92d275bc43ace7ba` | the cube face | as above, but **depth test on** (dt 1, dw 0: after the face's scene draws; slice 36) | the second view block (the face camera's rotation and eye, an inverse projection of fovy pi/2 with near 0.1 and far 45 (Kokiri) / 100 (Deku): slice 37, sample blockdumps) and LUT set 2 |

- **The Sage Room** runs both LUT passes but **draws no sky**: an interior. A zoo needs no sky for it.
- **Kokiri** draws the sky once at full resolution (and into the cube).
- Which target pass 0x16 renders into, and where it falls against the opaque jobs, is **not** read. With depth test
  off and no blend, it either runs before the opaque geometry or writes a separate buffer that a composite reads.
  Drawing it first with depth test off is right in the first case (I).
- The fullscreen triangle's vertex buffer (3 x 16 B) is not dumped. Its positions are presumably clip-space corners
  (I).

### The atmosphere block (FS c4 of both programs, 0x100 bytes)

Captured in Kokiri. Set 1 is 0x124c21800 (main view), set 2 is 0x124c21b00 (cube, second LUT).

| Offset | Value (Kokiri night) | Meaning |
|---|---|---|
| 0x00 | (0.00411, 0.011275, 0.028364, 0.0018) | scattering coefficients, the same in both sets (I) |
| 0x10 | (0.85, 0.1, 12, 0) | SkyRParam_mie_symmetrical, SkyRParam_rayleigh_amplifier, SkyRParam_mie_amplifier **C** (palette values) |
| 0x20 | (-0.28363, 0.7745, 0.56542, w) | **-m5**, towards the light **C**; w = SkySunColorIntensity × 2^-EV' = 640 × 0.0147335 = 9.4294 in set 1 **C**, 1 in set 2 |
| 0x30 | (4.0075, 7.5436, 9.4294, 0.0019388) | SkySunColor.rgb (0.425, 0.8, 1) × 640 × 2^-EV' **C** (float32 exact); w ? |
| 0x40 | (60, 878.16, 1/2048, 2.4922) | 60 = SfParam_attenuation (I); the rest ? |
| 0x50 | (0.1, 25000, 25000, 0.04) | ? |
| 0x60 | (0, 0, 0, 1) | ? |
| 0x80..0xef | (1, 1, 1, 0) per row | ? |

### The sky view block (VS c4 / FS c3 of the sky program, 0x100 bytes)

0x62997c00 (main view) and 0x62998100 (cube face).

| Offset | Value | Meaning |
|---|---|---|
| 0x00 | rows (0.829,0,0,0) (0,0.466,0,0) (0,0,0,-1) (0,0,-5,5) | the **inverse projection**: 0.466 = tan(fovy/2) (the camera's P11 is 2.1445 = 1/0.466), 0.829 = 0.466 × 16/9 (I) |
| 0x40 | 3x4 | the **inverse view** (camera to world) = camera block c3 +0xb0 (det +1, translation (-130.26, 116.33, -38.36) = env 0x210) **C** |
| 0x70 | (6.667e-5, 0, 0, 1.6667) | 1/15000, ?, ?, 25000/15000 (?) |
| 0x80 | (60, 1.75, 0.85, 0) | SfParam_attenuation, SfParam_horizontal, SkyRParam_mie_symmetrical (I: the values match) |
| 0x90 | (0.0066667, 0, 0, 166.67) | 1/FogEnd (FogEnd 150) (I), ?, ?, 25000/150 (?) |
| 0xa0 | (0, 0, 1, 0) | ? |
| 0xb0 | (0.0627, 0.0941, 0.0863, 1) | FogColor.rgb, 1 **C** (palette) |
| 0xc0 | (10.605, 1, 10000, 9999) | ? (the cube's set has 100 for x) |
| 0xd0 | (1, 1, 0.4, 0) | x = sky_draw's s2: 1 in the main view; in the cube face scene+0xe74 = SkyCubeMapCoef x env 0x388 (`scene_env_wm_apply` 0x803dbf3c; Kokiri day 0.5, slice 37) |
| 0xe0 | (1, 1, -1, 0) | ? |

### LUT pass c3 (0xc0 bytes)

(256, 64, 1/256, 1/64), (64, 64, 1/64, 1/64), (256, 256, 1/256, 1/256), (64, 64, ...), (32, 1/32, 1/31, 1/15) twice,
(8, 1/8, 1/7, 1/3), (16, 1/16, 1/15, 1/7), (6360, 6420, 0, 0): the LUT and target dimensions with their reciprocals.
The same in both captures and both sets.

## The chain, traced (slice 33)

The sky is the agl sky object ("aglsky", `sky_lut_set_construct 80cfc060`, vtable `g_84c1f598`). The scene holds two:
`[scene+0xc98]` (the main view's; it is also the "env-param object P" of ambient-probe.md) and `[scene+0xca0]` (the
cube capture's). Each has per-view **sets** at `[sky+0x528]` (count `+0x520`, stride 0xb78), set by
`sky_lut_set_setup 80dde4f0`. The capture's "LUT set 1 / 2" are set `w22` of `[c98]` and of `[ca0]`.

| # | step | recorder | condition | inputs | output | readers |
|---|---|---|---|---|---|---|
| 1 | sky params from the palette (CPU) | `scene_env_wm_apply 803da7d0` (0x803dba08..0x803dbf14) | `[scene+0xc98]` set | palette values (getter indices below) | `[c98]` +0x678/+0x698/+0x6b8, +0x6c0 (= env m5), +0x6f0..+0x718, +0x760..+0x85c, +0x860, +0x880..+0x9cc, +0xab0..+0xaf0 | 2, 4 |
| 2 | the second sky's copy (CPU) | `scene_env_procedural_update 80494700` B6-B10 | | `[c98]`'s params (normalised direction, colours, the clamped amplifiers) | `[ca0]` params | 3 for `[ca0]` |
| 3 | atmosphere block (CPU) | `sky_atmosphere_update 80499fc0` → `sky_atmosphere_block_write 8049a0c0`, from `scene_env_procedural_update` +0x32c (`[ca0]`) and +0x4b8 (`[c98]`) | the set's byte +0 == 1 | the sky params, the view matrix `[x25+0x18] + byte[x20+0x4e0]·0x480`, near / far `[x23+0x228]` / `+0x22c` | set+0x480 (0xf0 bytes, 2 copies), set+0xb70, +0xb74 | 4, 6 |
| 3a | dims block (CPU) | `sky_dims_block_write 808462f0` (from `sky_atmosphere_update` when `[sky+0xbc2]` bit 1; at setup) | | the LUT sizes, `radius_ground`, `radius_atmosphere` | sky+0xb18 (0x90 bytes) | 4, 6 |
| 4 | **in-scatter LUT bake** | `pass_vegetation_compute 802910a0` (+0x61c `[c98]`, +0x63c `[ca0]`) → `sky_bake_on_demand_gate 80291850`, `pass_sky_lut 802a1ab0` | in `pass_vegetation_compute`: `[c98]+0xbc0` bit 2 and w25 bit 3 clear; in `pass_sky_lut`: bc0 bits 0-2 set, bit 16 clear, bit 5 or 6 set, set byte +0 == 1 | program `sky_bake_inscatter` (`37178ba0`): c3 sky+0xb18, c4 set+0x480, slot 4 the skybin's 256x32x16 RGBA16F (sky+0x330) | the set's 256x256 RGBA16F (`set+0x8`, target `set+0x510`); bits 0x13 / 0x19 add set+0x100 / +0x1f8 (off in the captures) | 5, 6, 7, 8 |
| 5 | **sky SH** (`sky_analyze`) | `exposure_record_pass 80291ab0` from `pass_vegetation_compute` +0x6c4 | after step 4 in the same function (B55, every frame in both captures) | c3 the exposure object's light block (+0x150), texture `[c98]` set w22 + 8 | the ambient record (gsys_user1) +0x30..+0x6c, atomic adds (ambient-probe.md 1a) | the Model FS (env 0x224), `exposure_pass_sum_b` |
| 6 | **the sky draw** (`sky_postfx_sky`, `92d275bc`) | `sky_draw 802a5e20` from `pass_scene_pipeline+0x25b8` (stage 0xc, right after `pass_depth_buffer` and `draw_viewport`) | the call site: `[c98]+0xbc0` bits 2 and 5; `sky_draw`: bc0 & 0x1ffff & 0xffff0007 == 7, bit 5, the set's bytes +0, +1 == 1 | c3 sky+0xb18 (LUT pass) / the view block (sky draw: 0xec bytes, `ubo_ring_16mb` at 0x802a63d0), c4 set+0x480; slots 2/3/4 sky+0x238 / +0x428 / +0x330 (the skybin parts), 5/6/7 the set's +0x8 / +0x100 / +0x1f8 | the **HDR colour** (s32: #3571, cleared (0,0,0,0) by `8028f638` earlier; depth #3752 bound, test and write off): the background the opaque colour pass (key 0x15, M31) then draws over | the fog composite, the half colour, the tonemap (as the HDR colour) |
| 7 | the sky into the cube face | `sky_draw` from `f_80279e10` (+0xa8), the cube capture's listener phase 1 (`pass_env_cube_capture_face` +0x80289058, after the face's cube-map job draws; ambient-probe.md 2.0 step 1e) | the cube capture (W6) | `[ca0]`'s set, the cube's view block | the face (128²), depth test on (cleared 1.0 at the face start), write off, colour not cleared | the raw cube, then the probe cube (W7) |
| 8 | the LUT as a system texture | `pass_vegetation_compute` 0x802916f8: `view+0xe0 = [c98].set[0] + 8` | `[c98]+0xbc0` bit 2 and `view+0xa` bit 1 clear | | `sysbind_system`'s "SkyInscatter" | s30 kokiri readers of #458: the Model FS (kind 2 job draws, slots c2+0x90 / +0xa8 / +0xc8 by shader), the vfx (c2+0x80), the fog composite `1c3387c4` (c2+0x48, cSkyInScatter), `9664d94c` (cube) |

Captures (s30 / s32 kokiri, drawlog with call chains): `37178ba0` x2 (bt 802a1e58 < 802916c0 / 802916e0), `499dbfd0`
(bt 80291768), `92d275bc` at 806628dc into #3571 (s32 `tg c0 #3571 tg d #3752`), `92d275bc` at 80279ebc into the 128²
face. **C** for every row.

### The atmosphere block (set+0x480, 0xf0 bytes): `sky_atmosphere_block_write`

O is the sky object, P(x) its parameter at value offset x (the "sky" parameter list of `sky_lut_set_construct`: value =
param + 0x18), and the arguments are y (the eye's height: `sky_atmosphere_update` inverts the 3x4 view matrix),
n = near, f = far. Rg = P(0xa70) `radius_ground` (6360), Rt = P(0xa90) `radius_atmosphere` (6420).

- h = (y + P(0xab0) `altitude_offset`) / ((Rt − Rg)·1000); r = sqrt(Rg² + h²(Rt² − Rg²)) (float32);
  e = h > 0 ? (h ≥ 1 ? −0.001 : 0) : 0.001 (`g_83e60430`, `g_83e6140c`); r' = r + e; s = sqrt(r'² − Rg²);
  H = sqrt(Rt² − Rg²).
- set+0xb70 = Rg + (y + altitude_offset)/1000; set+0xb74 = −sqrt(sat(1 − (Rg / that)²)).

| Offset | Value | Kokiri night (sky.md table above) |
|---|---|---|
| 0x00 | `static_rayleigh_scattering_coeff` xyz (P 0x5f0), `static_mie_scattering_coeff` (P 0x638) | (0.00411, 0.011275, 0.028364, 0.0018) |
| 0x10 | `dynamic_mie_symmetrical_prop` (0x698), `dynamic_rayleigh_amplifier` (0x678), `dynamic_mie_amplifier` (0x6b8), (not written) | (0.85, 0.1, 12, 0) |
| 0x20 | −normalize(P 0x6c0) (0 below 9.09e-13), `dynamic_color_intensity` (0x718) | (−0.284, 0.775, 0.565, 9.4294) |
| 0x30 | `dynamic_color`.rgb (0x6f0) × 0x718, h | (4.0075, 7.5436, 9.4294, 0.0019388) |
| 0x40 | Rt − r', s + H, r' − Rg, s | (60, 878.16, 1/2048, 2.4922) (r' − Rg is one float32 ulp of 6360) |
| 0x50 | n, f, f − n, 1/((f − n)·0.001) | (0.1, 25000, 25000, 0.04) |
| 0x60 | `ground_color` rgb (0xa48), 1 − sat(`ground_color`.a) | (0, 0, 0, 1) |
| 0x70 | `scatter_fog_near` (0x860), int set byte +3, int `dynamic_modify_sun_color` (byte 0x740), (not written) | (0, ...) |
| 0x80..0xef | `arbitrary_color_0`, `_6`, `_12`, `_zenith_a` .. `_d` (0x760, 0x788, 0x7b0, 0x7d8, 0x800, 0x828, 0x850) | (1, 1, 1, 0) each |

Every Kokiri word follows from the formula with y = 116.33 (the eye, env 0x210), n = 0.1, f = 25000 **C** (bytes and
code). The squares are the code's fused multiply-adds (`fmadd` with −Rg², float32 after the add): r'² − Rg² must be
fused, or s comes out 2.828 instead of 2.4922 (checked in float32: h 0.0019388, Rt − r' 59.9995, s + H 878.163,
r' − Rg 1/2048, s 2.49218). The block's last value written is 0xec; 0x1c, 0x7c are not written.

**Where the parameters come from:**

- Per frame, `scene_env_wm_apply` (palette getter `f_803e2380` / `scene_env_value_get`): +0x6c0 the main light (env m5,
  palette-chain.md); +0x6f0..+0x718 from value 0x3b (`dynamic_color` and its intensity; = SkySunColor and
  SkySunColorIntensity × 2^-EV' by value, I); +0x760..+0x85c from values 0x6b..0x71 (the seven arbitrary colours;
  palette names U); +0x678 / +0x698 / +0x6b8 from values 0x3c..0x3e (= SkyRParam_rayleigh_amplifier, _mie_symmetrical,
  _mie_amplifier by value, I); +0x860 (`scatter_fog_near`, = SfParam_near, I), +0xab0, +0x880..+0x9cc, +0xad0, +0xaf0.
- `static_rayleigh_scattering_coeff`, `static_mie_scattering_coeff` and `ground_color`: **U**. The constructor's
  defaults are 0.004 for the mie coefficient and (0.2, 0.2, 0.2, 0) for the ground colour; the capture has 0.0018 and
  (0, 0, 0, 0), and no store in `scene_env_wm_apply` or `scene_env_procedural_update` touches them, so an agl parameter
  file applied to the "aglsky" list sets them. Which file (and when) is not traced. `radius_*` keep their defaults.

### The sky draw's view block (0xec bytes)

Written on the stack by `sky_draw` (0x802a6138..0x802a63d0) from the camera arguments (x3 = camera +0x1a8, x4 =
camera +0x108), the near / far, and the sky params +0x718, +0x880..+0x9cc, +0x9e8..+0xa28, +0xad0, +0xaf0,
`g_83e61234`, `g_83e60bb4`, `g_84ca5858`. The words of sky.md's table above (inverse projection, inverse view, fog
colour, ...) are its output; the per-word formulas are **not read yet** (the next step for the sky draw).

### What is not the sky

- **M7e `f_802adf20`** (now `pass_fluid_sim`) is the fluid object's simulation: `[scene+0xb68]` is the object
  `pass_fog_water` passes to `pass_fluid_depth` ("Fluid 2dVolume New Depth"), and the gate is its +0x30 == 1 and +8
  bit 3. Its seven dispatches work on 512x512 RGBA16F / RG16F grids.
- **M6 `pass_sky_a` / `pass_sky_b`** contain no sky object, program or texture (two memcpys, a render-target set);
  the name was a guess of engine-frame.md. The 512² draw there is vfx (slice 30).

## The files (slice 34)

**The SkyParam** (C, code and files). The env set binds its EnvSetParam's `Sky` path to the binding at entry +0x388
(`f_80a705e0` +0x2738 calls `f_80a75350`; the entries are 0x630 bytes, `f_80a6cc20`). The binding's apply,
`sky_param_list_apply` (`f_80f04250`), copies all 48 fields of the reflected `agl__SkyParam` into the sky object's
"sky" parameter list (made in `sky_lut_set_construct 0x80cfc060`). It matches each field by the crc32 of its snake_case
name: `version` 0xbf1cd3c3, `ground_color` 0xfcbdae14, `flg` 0xa985bed0, `sun_color` 0x4db24624, and the rest. Its
modes are: 0 copies everything; 1 compares, writes and notifies (vtable +0x48); 2 applies one hash.

- `gsys/EnvSetParam/MainField` and `Dungeon` both name `Work/agl/SkyParam/MainField.agl__SkyParam.gyml`, which is the
  romfs file `agl/SkyParam/MainField.agl__SkyParam.bgyml`. KokiriForest, HyruleField_Child and the others inherit it
  through `$parent`. `NoSky` is named by ActorCapture, IconCapture, Title, UI and Viewer.
- MainField's values that the capture checks:
  - `StaticRayleighScatteringCoeff` (0.00411, 0.011275, 0.028364) and `StaticMieScatteringCoeff` 0.0018 equal the
    atmosphere block (+0x5f0, +0x638);
  - `DynamicModifySunColor` true equals the bake c3 +0x78 = 1 (the constructor's default is 0).
- Other MainField values: `Flg` 100, `RadiusGround` 6360, `RadiusAtmosphere` 6420, `GroundColor` (0.5, 0.4, 0.3, 1).
- **`ground_color` is open (U).**
  - The capture's block +0x60 is (0, 0, 0, 1), while the file says (0.5, 0.4, 0.3, 1) and the constructor default is
    (0.2, 0.2, 0.2, 0).
  - `sky_atmosphere_block_write` reads +0xa48..+0xa54 raw. No other writer turned up: `scene_env_wm_apply` and the
    procedural update don't write it, the hash 0xfcbdae14 appears only in the apply, the string only in the
    constructor, and the romfs has `GroundColor` only in the hemisphere and sky files.
  - The LUT bake's FS does not read it (reflection: no cGroundColor).

**The skybin** (C, files and code).

- `Env/GameScene.Nin_Ounce_NVN2.genvb.zs` is a zstd SARC. It holds:
  - `gamescene.bgenv`, an AAMP v2 "genv" file. Its part list maps each EnvSetParam `Name` (Master_Field, KokiriForest,
    SacredForestMeadow, HyruleField_Child, HyruleField_Adult, DeathMountainTrail_Adult, ZoraRiver, KakarikoVillage,
    Dungeon) to the param `file` = `res/master_field.skybin`.
  - The skybins themselves: `res/Master_Field.skybin` and `res/master_field.skybin`, byte-identical.
- A skybin is 1212416 bytes with no header. It holds three RGBA16F textures' block-linear storage, one after the
  other:
  - 256x64 (131072 bytes), the object's +0x238;
  - 256x32x16 3D (1048576 bytes), +0x330, the bake's cTexInscatter;
  - 64x64 (32768 bytes), +0x428.

  `sky_lut_scene_load 0x80845d80` and `sky_lut_copy` memcpy them (games/oot/patches/sky_lut.c).
- The textures come from `sky_lut_textures_create` (`f_8093b0d0`; `f_8093b340`, `f_809e9140`) through
  nvnTextureBuilder with no packaged layout, so the driver's automatic layout applies (runtime/nvn_layout.c):
  - the 2D parts get block height 8 GOBs (tileH 3);
  - the 3D part gets tileH 0 and tileD 4. The s30 log line "256x32x16 format 0x29 ... block height 0" confirms it.
- Plausibility (not a fit): each part deswizzled with these blocks has the smallest mean neighbour step of the
  candidate blocks. For example, 3D x/y/z steps are 0.034 / 0.022 / 0.029 with tileD 4, against 0.046 / 0.032 / 0.043
  with tileD 3.

**The palette values the sky reads** (C, code). `scene_env_wm_apply` 0x803dbac4..0x803dbbd4 calls `f_803e2380` (the
palette colour getter's wrapper) for 0x3b and 0x6b..0x71:

- 0x3b is `env_palette_color_get` (`f_803e3ca0`, vtable +0x48):
  - normally `SkySunColor` (+0x204 rgb) and `SkySunColorIntensity` (+0x214);
  - `BgDifColor` (+0x60) and `BgDifIntensity` (+0x70) when `SkySunColorNoUse` (+0x248) is set.
  - It is stored at sky +0x6f0..+0x6f8, with +0x6fc = 1.0. **+0x718 = the intensity × wm +0x6bc (2^-EV')**
    (0x803dbaf0, 0x803dbafc).
- 0x6b..0x71 are `SkyArbitraryColorHour0`, `Hour6`, `Hour12`, `ZenithA`, `ZenithB`, `ZenithC` and `ZenithD`. They are
  stored as float4 at +0x760, +0x788, +0x7b0, +0x7d8, +0x800, +0x828 and +0x850.
- 0x3c..0x3e are `env_palette_value_get` (`f_80478a60`, vtable +0x38, switch cases 60..62): `SkyRParam_rayleigh_amplifier`
  (+0x200), `SkyRParam_mie_symmetrical` (+0x1fc) and `SkyRParam_mie_amplifier` (+0x1f8).

**The zoo** (zoo/render/sky.{h,cpp}): `load_sky_param` and `load_skybin` read and deswizzle these files. Since slice 35,
`sky_frame` / `sky_dims_block` / `sky_atmosphere_block` / `sky_view_block` build the blocks, and the renderer bakes the LUT,
runs `sky_analyze` and draws the sky (zoo.md "Slice 35").

## The view block (`sky_draw` 0x802a6130..0x802a63cc), slice 35

Base sp+0x7c; P = the projection (x3, cam +0x1a8), V = the view 3x4 (x4, cam +0x108), n / f = s0 / s1, sky fields by
offset. Every word is reproduced bit for bit against sample_kokiri_day's block (C).

| Offset | Contents |
|---|---|
| 0x00 | `math_mtx44_inverse(P)` (0x802a5b60, float32 cofactors) |
| 0x40 | the 3x4 inverse of V by cofactors (0x802a613c..0x802a6230, with fused multiply-adds); +0x5c = its y translation + 0xab0 |
| 0x70 | 1/(0x8a0 − 0x880), 0x880 × that, 0x880/(f − n), (f − n)/(0x8a0 − 0x880) |
| 0x80 | 0x8e0, 0x900, 0x8c0, 0 |
| 0x90 | 1/(0x940 − 0x920), 0x920 × that, 0x920/(f − n), (f − n)/(0x940 − 0x920) |
| 0xa0 | 0x9cc > 0 ? (0x960, 0x980, 0x9a0) : (0, 0, 1); 0x9cc |
| 0xb0 | 0x9c0, 0x9c4, 0x9c8, 1 |
| 0xc0 | 0x9e8 / fmaxnm(0x718, 0.001); 0xa08; k = 0xa28 / (fmaxnm(0xa08, 0.001) × 1e-4); fma(fmaxnm(0xa08, 0.001), −1e-4, 1) × k |
| 0xd0 | s2 (1), set +0x478 (1), 0.4, 0xad0, 0xaf0 |
| 0xe4 | d = [[g_84ca5858]] (the depth mode; 0 minus_w): a = d < 2 ? 1 : 0, b = d == 0 ? −1 : 0; with s = P[0x38] < −0.5 ? P[0x2c] : P[0x28], (b, a) when s > 0, else (a, b) |

Palette sources (`scene_env_wm_apply`): 0x880..0x900 = values 0x43..0x47 (SfParam_near, _far, _density (0 with wm
+0xcf8 bit 0), _attenuation, _horizontal; ≥ 0 but near / far); 0x920 / 0x940 = `[scene+0x9f0]` +0x118 / +0x138 = values
0x4d / 0x4e (`env_palette_value_get` cases 77 / 78: FogStart +0x128, FogEnd +0x124; blend paths not read); 0x960 = max(0,
v4f), 0x980 = max(0.5, v50), 0x9a0 = 0.3; 0x9c0..0x9cc = `[scene+0x9f0]` +0x178.. (FogColor, I).

## What a zoo needs to draw the Kokiri sky

- The two programs above (non-archive: the agl shader binaries, no reflection; the slots are as listed).
- A fullscreen triangle.
- The 256x32x16 RGBA16F skybin LUT for the scene: the same data `sky_lut_copy` uploads (games/oot/patches/sky_lut.c).
- The atmosphere block, from the palette (0x10, 0x20, 0x30 as above) and the constants captured at 0x00 and
  0x40..0xef.
- The view block, from the camera (inverse projection, inverse view) and the palette (fog colour, fog end, SfParam).
- Run the LUT pass into a 256x256 RGBA16F target, then the sky pass with depth test off.

## Not done

- (slice 33: the atmosphere block's writer and every word are traced above; the sky pass's target is the HDR colour
  at stage 0xc, before the opaque colour.)
- (slice 34: the SkyParam file, the skybin and the palette indices are found, "The files" below.)
- `ground_color`: the file says (0.5, 0.4, 0.3, 1), but the capture's atmosphere block +0x60 holds (0, 0, 0, 1) (U, "The
  files"). The bake does not read it; only the sky draw's FS does (cGroundColor, c4 +0x60).
- (slice 35: the view block is read word by word (below) and the zoo bakes and draws; the LUT is bit-exact against
  Kokiri #459 and Sage #458.)
- `[sky+0xbc0]` bits 0-2: their writer is not found (the constructor stores 0x1130060; texdata_model_procedural sets bit 2
  for the cube sky only). The Sage Room's capture bakes but records no sky draw, though the traced gates pass.
- SkyArbitraryColorHour6 / Hour12, absent from Kokiri's palette chain: the game reads the root struct's value (the
  capture's atmosphere +0x90 / +0xa0 hold (1, 1, 1, 0)); the ResEnvPalette constructor that sets it is not found.
- wm +0xb5c (atmosphere +0x70): 0 from `scene_env_wm_update`'s init store (0x803ce96c); its clock blend (0x803cfc28,
  f_83445180) is not read.
- Stars (`pass_stars 80663980`, stage 0x10, frame-passes.md M37b): they record only when `[[scene+0xc38]+0x700] == 1`
  (0x80663980). Neither s30 capture records a star draw (no call chain through `pass_stars`), and all four zoo samples
  are noon or indoor, so the zoo has nothing to draw yet; a night capture is needed to check them (slice 31).
- The sun occlusion (frame-passes.md M18, M37c; blocks-sky-exposure.md): `effect_sun_occlusion_cs` takes the minimum of
  1000 × cReducedBuffer.a over 8x8 texels at the sun's screen point. Its result goes to the CPU only (reader U).
