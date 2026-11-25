# From the HDR target to the presented picture: tonemap, AA, exposure

The zoo presents the raw HDR target. This page gives what the game does after the opaque and translucent passes, so
the zoo can make the same displayable picture with a fixed exposure. Marks are as in [blocks-camera.md](blocks-camera.md):

- **C**: confirmed from the decompiled shader IR, or from the writer's disassembly;
- **I**: inferred.

The sources are:

- the Kokiri manifest frame (`work/oot/runs/manifest/pstats.csv`, in GPU order);
- the translator's IR of each program;
- `exposure_light_readback` (`f_80357060`).

## The chain on one frame (GPU order, 1920x1080)

| Step | Program (VS / FS or CS) | Target | What it does |
|---|---|---|---|
| scene | opaque, deferred composite, translucent | HDR colour RGBA16F (NVN format 122) | the Model shaders write linear radiance **not** multiplied by exposure (the opaque FS ends with no exposure factor) **C** |
| bloom | detect `3d60e929c75e0155`, blur x3 per level `0ec6887a…`, `90fcf91a…`, `3fd7fda7…` (480x270 → 30x16), upsample `327d63b5…` (30x16 → 240x135) | RGBA16F | `pass_bloom_detect` (`f_8026a9e0`) |
| **tonemap / compose** | `e3e07e0e75b0b6ca`: VS `7429ff0f03692b43`, FS `73320e720a317817` | RGBA16F 1920x1080 | the formula below **C** |
| SMAA | CS `26fe0c70ab9fc547` (edges, 1 thread a 2x2 quad), `685adb41edc19de7` (indirect), `e7a39928abb96f60` (blend and output) | | `pass_smaa_*` (ndsr::smaa) |
| UI | MergeShader `68fd29ea…`, `3e4e0083…` | the same RGBA16F | layers #103/#107 |
| present | `3a53763824305ec8`: FS `8a0f095aef5b62f2` = a plain `texture(t0, uv)` copy | window, NVN format 43 (RGBA8 sRGB, I) | `f_80285b00`. No gamma in the shader, so the sRGB encode is the window format's |

## The tonemap and compose (FS `73320e720a317817`) **C**

This is the program `hdr_compose` of `AglShader.sharcb` (ApplicationPackage), variation 1920: BLOOM_COMPOSE 2,
TONEMAPPING 1, GAMMA 0, LOCAL_EXPOSURE 0 ([sharcb.md](sharcb.md)). Its c3 block is `HdrComposeParam`:

| Member | Offset |
|---|---|
| `cColorTransformRow0` | +0x00 |
| `cColorTransformRow1` | +0x10 |
| `cColorTransformRow2` | +0x20 |
| `cBaseParam` (p = .y, k = .z) | +0x30 |

The samplers are `cHDRImage` (location 0) and `cBloom` (location 1). Other variations add LocalExposure, GAMMA,
inverse tone mapping and the navigation and game-over filters.

The inputs:

- `t0` (c2+0x20) is the HDR scene;
- `t1` (c2+0x28) is the bloom;
- c3 is 60 bytes:

| c3 offset | Contents |
|---|---|
| 0x00-0x2c | a 3x4 colour matrix, rows (dot with `(scene.rgb, 1)`): colour correction and white balance |
| 0x34 | `p`, the bloom exponent |
| 0x38 | `k`, the scale applied before the tone curve |

The shader computes, per channel:

```
c   = min(max(dot(M[row], (scene.rgb, 1)), 0), 10000)
b   = exp2(log2(abs(bloom.rgb)) * p)            // bloom^p
x   = (c + b) * k
out.rgb = saturate(x * (2.51 x + 0.03) / (x * (2.43 x + 0.59) + 0.14))   // ACES (Narkowicz) fit
out.a   = scene.a
```

The output is linear 0..1. SMAA and the UI run on it, then the present copies it into the sRGB window.

## The fixed-exposure pin for the zoo

The zoo runs the same program with its own c3:

- **M:** the identity rows `(1,0,0,0), (0,1,0,0), (0,0,1,0)`, or the palette's white balance (WhiteBalanceTemperature
  6000 and Tint 0 for SageRoom: near identity, I).
- **Bloom:** a 1x1 black `t1` with `p = 1`, which gives `b = exp2(-inf) = 0`.
- **k:** the exposure. The game's light intensities are large (SageRoom BgDifIntensity 18, `dir_main` 41.3), so k must
  be small. The palette's `ExposureValue` 3.0 suggests `k = 2^-EV = 0.125` (I: k's writer is not found). Start there
  and adjust by eye. SMAA can be skipped.
- **Present:** into an sRGB swapchain format, or apply the sRGB encode when the swapchain is UNORM.

## The exposure record (storage, 0x90 bytes, "sb3" in about 40 programs)

`exposure_light_readback` (`f_80357060`) writes the current copy each frame (lines 0x803575a0-0x8035761c) **C**:

| Offset | Contents |
|---|---|
| +0x00 | 4 sums, zeroed; the GPU's luminance passes then add into them |
| +0x10, +0x20 | the same float4 twice: `adapt * G[0xdb0]`, where `adapt` is the object's float4 at +0x3a8 and `G = [[g_84c9e740]]+0x1e8` the scene environment object (the same object whose +0xc98 is `diag_env.c`'s parameter object) |
| +0x30-+0x90 | zeroed; then the GPU adds: `exposure_record_pass` (`sky_analyze`) the sky SH into +0x30..+0x6c, `env_cube_exposure_pass` (`cube_map_probe_analyze`) the env cube's mean into +0x80..+0x8c ([ambient-probe.md](ambient-probe.md)) |

`adapt` (+0x3a8) is **not** made from the averages (slice 31, C, code): `scene_env_wm_apply` (0x803dab2c-0x803dab58)
stores the palette colour value 0x52 (`f_803e2380`) as `(r·a, g·a, b·a, 1)`. The palette field name of colour 0x52 is
U. The averages feed EV' instead (below). `f_83485280` (labelled `exposure_compute`) is a 4-instruction store, not the
formula.

The zoo's tonemap does not read the record. Programs that do read it (the deferred composite, the luminance chain, the
env cube) get a constant record from the zoo: +0x10 and +0x20 = `(k, k, k, k)` (I), the rest zero.

## Captured (`debug.blockdump=1500`): settles the pin

| Value | Sage Room | Kokiri | Meaning |
|---|---|---|---|
| `HdrComposeParam.cBaseParam` (+0x30) | (0, **p = 1**, **k = 1**, 1) | the same | the tonemap does not apply exposure **C** |
| M rows 0-2 (+0x00..+0x2c, 4th column 0) | (0.98336, -0.02459, -0.00443), (0.00117, 1.00541, -0.00163), (0.00205, 0.00740, 1.08219) | (0.96336, -0.05532, -0.01008), (0.00262, 1.01318, -0.00373), (0.00468, 0.01689, 1.18894) | a per-scene colour (white-balance-like) matrix, not the identity **C**; its source is not found |
| +0x40, +0x50 | (3.5, 0.65, 0.75, 0.1), (1e-6, -1.192, -3.710, 1) | (3.5, 0.65, 0.75, 0.1), (0, -1.354, -3.924, 1) | not decoded (+0x54, +0x58 change by scene) |
| exposure | **0.125** (2^-3, ExposureValue 3) | 2^-8 | in the exposure record (`gsys_user1`, +0x10) and env 0x380 (env 0x384 is 2^-[0x38c]: 0.125 and 0.01473) |

The Model shaders apply the exposure, so the HDR target is already exposed.

The formats were misread above. The pstats/manifest format column is a **VkFormat** number:

- the HDR target (122) is `B10G11R11_UFLOAT`, not RGBA16F;
- the window (43) is `R8G8B8A8_SRGB` (C), so the sRGB encode is the swapchain's.

**The zoo's pin:**

- a fixed exposure E = 2^-EV: exposure record +0x10..+0x2c = env 0x380 = env 0x384 = E, env 0x388 = 1, env 0x38c = EV
  (the Sage Room's pattern; Kokiri's adapted exposure separates them, see the environment page);
- the tonemap's k = p = 1;
- M = white balance of the palette's WhiteBalanceTemperature/Tint ([palette-chain.md](palette-chain.md)), e.g. the
  Sage Room's 6000 K, tint 0;
- present into an sRGB swapchain.

## Gaps

- (Settled by the capture above: k = 1.) The writer of the tonemap's c3. What is known:
  - The program wrapper is set up by `f_80b678b0` (samplers cHDRImage, cBloom, cLocalExposureTexture, cDepth,
    cNavigationColor, cNavigationDepth; blocks Context 0, HdrComposeParam 1, LocalExposure 2).
  - Its parameter object is made in `texdata_model_procedural` (0x80, constructor `f_80dd9900`, vtable `g_84baa338`,
    held at scene+0xb98). Its `+0x08` is a **3x4 colour transform, set to identity at construction**; its program is
    at `+0x78`.
  - `pass_copy_color_buffer` updates its `+0x38..+0x68` every frame: from `[scene+0xb88]+0x11/+0x14/+0x1c`,
    `scene+0x1568..0x1580` and `scene+0x1570/0x1574`. Those last two are the likely p and k (I).
  - The upload itself is not found. agl sets uniforms 16 bytes at a time with `shader_uniform_block_bind`
    (UpdateUniformBuffer).
  - The matrix is written each frame by `f_831f25a0` from `scene_white_balance_update` (`f_80355d20`): UE4's white
    balance (Bradford to D65) of the palette's WhiteBalanceTemperature and WhiteBalanceTint, exact in both captures.
    See [palette-chain.md](palette-chain.md).
- (Settled in slice 31: +0x3a8 is the palette colour 0x52, not the averages; its field name is U.)
- Which programs read the record's +0x10, and how.
- The light-class type ids: not started. (c12/c15 are not sky blocks: they are the view's context and environment
  blocks, see [sky.md](sky.md).)

## The exposure measurement (slice 31, C unless marked)

Stage 8's dispatch (`f_80660190`, now `pass_sun_occlusion_clear`) is **not** exposure: it resets the sun occlusion word
(frame-passes.md M18, M37c). Exposure is measured at stage 0xc (M27b) and settled on the CPU.

**The GPU sums.** Each pass dispatches one group of 16x16 threads (s30 call sites `80661e74`, `80661ef4`, `80662098`,
in that order). Thread i samples the screen at `uv = (((i + 0.5)/16)·2 - 1)·scale + offset` (·0.5 + 0.5), writes a
16-byte record at buffer + 0x10 + 16·i, and atomically adds into the 16-byte header. The view depth is clamped to
`[-c.far, 0]` after `c.near` is added (c = the pass's param block; IR of each program).

| buffer (exposure object) | pass, program | per sample | header |
|---|---|---|---|
| C (+0x268) | `exposure_pass_sum_c`, `aba5e6af` | a 0/1 flag from three depth textures (c0+0x40/0x48/0x50) and the view depth | +0 += flag |
| B (+0x1d8) | `exposure_pass_sum_b`, `435a0138` | the baked light at the depth position: the probe grid's SH (storage s2, the ProbeReference pointers, trilinear) × env 0x380, the record's sky SH (+0x40..) and env 0x50..0x58 × env 0x220, both × env 0x388 | +0..+8 += rgb, +0xc += 0.2989 r + 0.5866 g + 0.1144 b |
| A (+0x30) | `exposure_pass_sum_a`, `59207944` | the sun shadow term at the depth position (cascade compare, c0+0x48, cascade data c3 +0x280..) | +0 += term |

The sample windows in sample_kokiri_day (blockdump, param blocks u1/u2): A and B scale (0.5, 0.8), offset (0, -0.15),
near 1, far 10; C scale (0.8, 0.8), far 12. `exposure_pass_sum_b` packs its block from the param struct
`P = [[exposure+0x390]+0x150]` (+0x88, +0x8c, +0x80, +0x84, `f_80295000` = +0x78, +0x90; each with the `$parent`
fallback through `f_831cde80`). P's file and field names are U, so the zoo cannot fill these blocks yet.

**The CPU** (`exposure_light_readback`, each frame, on the buffers' current copies, then it zeroes the headers):
- `A = 1 + exposure[+0x310] · (A.header[0] - 256)/256` (or `+0x380` when `+0x3a0` bit 3); avgA (+0x32c) = the mean of
  the last `P+0x98` values (`exposure_param_len_a`). The writer of +0x310 is U.
- `b = saturate((B.header[0xc]/256 - Min)/(Max - Min))` when Max (+0x30c) > Min (+0x308), else 0 (or `+0x388` when
  bit 5); avgB (+0x34c) = the mean of the last `P+0x7c` values of `1 - b`. Skipped while `+0x3a4` bit 0 or 1 is set.
- `C = C.header[0]/256` (or `+0x384`, bit 4); avgC (+0x36c) over `P+0x5c` frames. Its reader is U.
- It then writes the record (+0x10, +0x20 = `+0x3a8 × scene+0xdb0`, the rest zero for the GPU to add into) and the
  0x40 light block (+0x150).

**EV'** (`scene_env_value_adjusted`, index 0xd, read in full): when `scene+0xe20` bit 1 is set it copies EV and
palette values 1..4 into exposure +0x2f8, +0x300, +0x304, +0x308 (Min), +0x30c (Max), then
- `+0x3a0` bit 2 set: `s = +0x378`;
- else bit 1 clear: `s = EV`;
- else `s = EV + value(1)·avgA + value(2)·avgB`;

(NaN → 1), and returns `s + f_803e57d0(wm+0x448, 0x23)` (NaN → 1). Without bit 1 of `+0xe20`, `s = EV`.

**The loop.** B's samples carry env 0x388 = 2^-EV / 2^-EV', so B depends on EV': the game settles over frames. To run
it the zoo needs: P (window, depth range, lengths), +0x310, the palette names of value 1..4 (I), colour 0x52 and
`f_803e57d0` 0x23, A's cascade inputs, and several frames per sample. None of these is traced yet, so the zoo keeps
EV' = EV (slice 31: not changed).
