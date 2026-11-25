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

## What a zoo needs to draw the Kokiri sky

- The two programs above (non-archive: the agl shader binaries, no reflection; the slots are as listed).
- A fullscreen triangle.
- The 256x32x16 RGBA16F skybin LUT for the scene: the same data `sky_lut_copy` uploads (games/oot/patches/sky_lut.c).
- The atmosphere block, from the palette (0x10, 0x20, 0x30 as above) and the constants captured at 0x00 and
  0x40..0xef.
- The view block, from the camera (inverse projection, inverse view) and the palette (fog colour, fog end, SfParam).
- Run the LUT pass into a 256x256 RGBA16F target, then the sky pass with depth test off.

## Not done

- The writer of the atmosphere and view blocks. They are not written by `sysbind_system`. The LUT sets come from
  `texdata_model_procedural` / `sky_lut_scene_load`.
- The unknown words above. The sky program's IR has not been read: these programs have no archive reflection, so
  decompiling them needs the agl `.sharcb` path.
- The sky pass's target and its order against the opaque jobs.
- Stars (`pass_stars 80663980`, stage 0x10, frame-passes.md M37b): they record only when `[[scene+0xc38]+0x700] == 1`
  (0x80663980). Neither s30 capture records a star draw (no call chain through `pass_stars`), and all four zoo samples
  are noon or indoor, so the zoo has nothing to draw yet; a night capture is needed to check them (slice 31).
- The sun occlusion (frame-passes.md M18, M37c; blocks-sky-exposure.md): `effect_sun_occlusion_cs` takes the minimum of
  1000 × cReducedBuffer.a over 8x8 texels at the sun's screen point. Its result goes to the CPU only (reader U).
