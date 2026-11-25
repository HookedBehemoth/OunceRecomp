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
| Sky into the cube capture (first face, 128x128) | `92d275bc43ace7ba` | the cube face | the same | the second view block (identity rotation) and LUT set 2 |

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
| 0xd0 | (1, 1, 0.4, 0) | x = 1 in the main view; in the cube face x = env 0x388 (0.26513, the exposure ratio) |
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
| 7 | the sky into the cube face | `sky_draw` from `f_80279e10` (+0xa8) < `pass_env_cubemap_face` | the cube capture (W6) | `[ca0]`'s set, the cube's view | the face (128²) | the probe cube |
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
- The source of `static_rayleigh_scattering_coeff`, `static_mie_scattering_coeff` and `ground_color` (an agl parameter
  file, U); the palette names of values 0x6b..0x71; the view block's per-word formulas (`sky_draw`).
- The skybin: `res/Master_Field.skybin` in `Env/GameScene.Nin_Ounce_NVN2.genvb.zs` (a zstd SARC with the romfs
  dictionary), three block-linear parts (games/oot/patches/sky_lut.c). The zoo does not read it yet.
- Stars (`pass_stars 80663980`, stage 0x10, frame-passes.md M37b): they record only when `[[scene+0xc38]+0x700] == 1`
  (0x80663980). Neither s30 capture records a star draw (no call chain through `pass_stars`), and all four zoo samples
  are noon or indoor, so the zoo has nothing to draw yet; a night capture is needed to check them (slice 31).
- The sun occlusion (frame-passes.md M18, M37c; blocks-sky-exposure.md): `effect_sun_occlusion_cs` takes the minimum of
  1000 × cReducedBuffer.a over 8x8 texels at the sun's screen point. Its result goes to the CPU only (reader U).
