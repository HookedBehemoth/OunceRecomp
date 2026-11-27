# Palette, exposure and sun: stopgap sources and open questions

The zoo reproduces the palette chain for a still scene: palette and WorldParam loading, the white-balance matrix
(`scene_white_balance_update` 0x80355d20), the exposure words (`exposure_env_set` 0x803e16a0), c7
`p_dynamic_exposure`, the sun colour and intensity, the fixed main-light direction, and the tonemap. The code in
`hr/palette.{h,cpp}` and `hr/scene_inputs.{h,cpp}` cites the game functions. This page keeps the
sources behind the STOPGAP tags, the exposure measurement the zoo does not run, and open questions.

Marks: C = read in the code, or the formula reproduces the captured bytes; I = inferred; U = unknown.

## STOPGAP(ev-adapted): EV' = EV

The game adapts the exposure every frame from GPU light sums. The zoo has no adaptation pass. A sample supplies the
captured EV' (`[environment] exposure_value_adapted`, env 0x38c) as a captured state input; otherwise the zoo sets
EV' = EV.
This is exact when ExposureShadowCorrect and ExposureBakeLightCorrect are 0 (the Sage Room). Kokiri night needs
EV' = 6.084756 against EV = 8.

**The chain** (C unless marked):

1. `scene_env_wm_update` 0x803ce120 sets wm+0x6b4 = EV = palette value 0 (ExposureValue) and wm+0x6c0 =
   1 / max(exp2(EV), ε).
2. It sets wm+0x6b0 = EV' = `scene_env_value_adjusted` 0x803d94b0 (index 0xd), and wm+0x6bc = 2^−EV'.
3. `scene_env_value_adjusted`, when `scene+0xe20` bit 1 is set, copies EV and palette values 1..4 into exposure +0x2f8,
   +0x300, +0x304, +0x308 (Min), +0x30c (Max). Then:
   - if exposure +0x3a0 bit 2 is set: s = +0x378;
   - else if bit 1 is clear: s = EV;
   - else s = EV + value(1)·avgA + value(2)·avgB.

   NaN gives 1. It returns s + `f_803e57d0(wm+0x448, 0x23)` (0 in both captures). Without `scene+0xe20` bit 1, s = EV.
4. `exposure_light_readback` 0x80357060 keeps the averages each frame from the buffers' current copies, then zeroes the
   headers:
   - A = 1 + exposure[+0x310] · (A.header[0] − 256) / 256 (or +0x380 when +0x3a0 bit 3); avgA (+0x32c) = mean of the
     last P+0x98 values. For +0x310, see "Exposure +0x310" below.
   - b = saturate((B.header[0xc] / 256 − Min) / (Max − Min)) when Max > Min, else 0 (or +0x388 when bit 5); avgB
     (+0x34c) = mean of the last P+0x7c values of 1 − b. Skipped while +0x3a4 bit 0 or 1 is set.
   - C = C.header[0] / 256 (or +0x384, bit 4); avgC (+0x36c) over P+0x5c frames. Its reader is U.
   - P = `[[exposure+0x390]+0x150]`, the `game__gfx__SceneShadingAnalyzerParam` struct (see below).
5. Palette values 1..4 are I by name: ExposureShadowCorrect, ExposureBakeLightCorrect,
   ExposureBakeLightMinLuminance, ExposureBakeLightMaxLuminance (their roles fit, and the field visitor lists them in
   this order). Kokiri: avgB implied = (EV' − EV) / BakeLightCorrect = 1.915244 / 2.5 = 0.766.

**The GPU sums** (frame-passes.md M27b, missing in the zoo). Stage 0xc dispatches one 16×16 group per pass, at
0x80661e74, 0x80661ef4, 0x80662098 in that order. Thread i samples the screen at
uv = (((i + 0.5) / 16)·2 − 1)·scale + offset (then ·0.5 + 0.5), writes a 16-byte record at buffer + 0x10 + 16·i, and
atomically adds into the 16-byte header. The view depth is clamped to [−c.far, 0] after adding c.near (IR of each
program).

| Buffer (exposure object) | Pass, program | Per sample | Header |
|---|---|---|---|
| C (+0x268) | `exposure_pass_sum_c`, `aba5e6af` | a 0/1 flag from three depth textures (c0+0x40 / 0x48 / 0x50) and the view depth | +0 += flag |
| B (+0x1d8) | `exposure_pass_sum_b`, `435a0138` | the baked light at the depth position: the probe grid's SH (s2, the ProbeReference pointers, trilinear) × env 0x380, plus the record's sky SH (+0x40..) and env 0x50..0x58 × env 0x220, both × env 0x388 | +0..+8 += rgb; +0xc += 0.2989 r + 0.5866 g + 0.1144 b |
| A (+0x30) | `exposure_pass_sum_a`, `59207944` | the sun shadow term at the depth position (cascade compare, c0+0x48, cascade data c3 +0x280..) | +0 += term |

- Sample windows in `sample_kokiri_day` (param blocks u1 / u2): A and B scale (0.5, 0.8), offset (0, −0.15), near 1,
  far 10; C scale (0.8, 0.8), far 12.
- `exposure_pass_sum_b` packs its block from P (+0x88, +0x8c, +0x80, +0x84, `f_80295000` = +0x78, +0x90; each with the
  `$parent` fallback through `f_831cde80`).
- B's samples carry env 0x388 = 2^−EV / 2^−EV', so the game settles over several frames.

**P, the analyzer parameters (C).** The exposure object is `[scene+0xc00]` (0x3c0 bytes; constructor `f_80ecd320`,
from `texdata_model_procedural` 0x80ddaf48). P is `game__gfx__SceneShadingAnalyzerParam`, from
`System/GameGraphics/SceneShadingAnalyzerParam/Default.game__gfx__SceneShadingAnalyzerParam.bgyml`. Each getter takes
the file's value when its override byte is set, else the `$parent`'s (`f_831cde80`). The field names come from the
visitor `f_831cd130` (each getter is called right before its key):

| Field | Offset (override byte) | Default file | Used by |
|---|---|---|---|
| ShadowSamplingRangeScale | +0xa4 (+0xb0) | not set | sum A window scale |
| ShadowSamplingRangeOffset | +0x9c (+0xb1) | not set | sum A window offset |
| ShadowSamplingViewDepthOffset | +0xac (+0xb2) | not set | sum A near |
| ShadowDepthLimit | +0x94 (+0xb3) | 10 | sum A far |
| ShadowRatioSmoothingFrameNum | +0x98 (+0xb4) | 15 | avgA length |
| ProbeSamplingRangeScale | +0x88 (+0xb5) | not set | sum B window scale |
| ProbeSamplingRangeOffset | +0x80 (+0xb6) | not set | sum B window offset |
| ProbeSamplingViewDepthOffset | +0x90 (+0xb7) | not set | sum B near |
| ProbeDepthLimit | +0x78 (+0xb8) | 10 | sum B far |
| ProbeRatioSmoothingFrameNum | +0x7c (+0xb9) | 15 | avgB length |
| InnerMaskSamplingRangeScale | +0x68 (+0xba) | (0.8, 0.8) | sum C window scale |
| InnerMaskSamplingRangeOffset | +0x60 (+0xbb) | (0, −0.15) | sum C window offset |
| InnerMaskSamplingViewDepthOffst | +0x70 (+0xbc) | not set | sum C near |
| InnerMaskDepthLimit | +0x58 (+0xbd) | 12 | sum C far |
| InnerMaskRatioSmoothingFrameNum | +0x5c (+0xbe) | 15 | avgC length |
| LuminanceRatioSmoothingFrameNum | +0x74 (+0xbf) | 1 | U |
| CharaLightAutoExposureCurve | +0x38 (+0xc0) | Linear, MaxX 0.5, (1, 1) | U |

The B packing above (+0x88, +0x8c, +0x80, +0x84, +0x78, +0x90) matches the Probe rows. The fields that Default does
not set take the struct's defaults. Its constructor is not found (U). The `sample_kokiri_day` windows give them for
Shadow and Probe: scale (0.5, 0.8), offset (0, −0.15), near 1.

**Exposure +0x310 (C).** The constructor stores 1.0 (`f_80ecd320`, the 8-byte store of (1, 1) at +0x30c).
`scene_env_procedural_update` overwrites it every update (0x804988ec..0x80498908):
+0x310 = min(L+0x178, 1), with L = `[scene+0x9a8]`, the main light. A NaN passes through (`fcmp` / `fcsel gt`).
`scene_env_wm_apply` sets L+0x178 = wm+0x704 (0x803da950), plus a lightning flicker while wm+0xaf4 > 0:
wm+0x704 + wm+0xaf4·(wm+0xaf4·r·max(0, 6 − wm+0x704) + 12), where r is a random number in [0, 1). That wm+0x704 is the
palette's BgDifIntensity is I (the zoo's sun intensity; its writer is not traced).

**To replace the stopgap**, trace: the palette names of values 1..4,
`f_803e57d0` index 0x23, and A's cascade inputs. Then run the sums and the averages over several frames per sample.

## STOPGAP(exposure-tint): exposure object +0x3a8

The exposure record (`gsys_user1`) +0x10..+0x2c = `scene+0xdb0` × exposure +0x3a8, written by `exposure_light_readback`
(0x803575a0..0x8035761c). `scene_env_wm_apply` stores +0x3a8 (0x803dab2c..0x803dab58) from palette colour 0x52
(`f_803e2380`) as (r·a, g·a, b·a, 1) (C). Colour 0x52 is CubeMapAmbientColor (+0x9c; [the palette getters](seam/environment-and-lights.md#the-palette-getters)). Both captures hold (1, 1, 1, 1),
which the zoo uses.

## STOPGAP(tonemap-kp): HdrComposeParam.cBaseParam k and p

Both captures hold p = 1 and k = 1 at c3 +0x34 / +0x38; the zoo uses them. The writer is not found:

- The parameter object is made in `texdata_model_procedural` (0x80 bytes, ctor `f_80dd9900`, vtable `g_84baa338`, at
  scene+0xb98). Its +0x08 is the 3×4 colour transform (identity at construction, then the white balance from
  `f_831f25a0`); its program is at +0x78. The wrapper is set up by `f_80b678b0`.
- `pass_copy_color_buffer` updates +0x38..+0x68 every frame from `[scene+0xb88]` +0x11 / +0x14 / +0x1c,
  `scene+0x1568..+0x1580`, and `scene+0x1570` / `+0x1574` (I: p and k).
- The upload itself is not found (agl uploads 16 bytes at a time with `shader_uniform_block_bind`).
- c3 +0x40 / +0x50 are not decoded: (3.5, 0.65, 0.75, 0.1) and (1e-6, −1.192, −3.710, 1) in the Sage Room; +0x54 /
  +0x58 change by scene.

## STOPGAP(m19-default): camera block m19

m19 holds a debug colour table (RGB / RG / RB / GB at 1.0, again at 0.498, RGB at 0.247) only in the Sage Room's main
view. Kokiri's main view and the Sage Room's shadow views (5, 6, 7) hold the default (0, 0, 0, 1) × 18. I: the table
is written for some views by `f_8007b3c0` over `f_80364ee0`'s default. The zoo takes the Sage Room's captured words
0..15. To close it, read `f_80364ee0`'s default stores.

## STOPGAP(weather): palette selection

The zoo picks the palette from the WorldParam's `BasePalette_Bluesky` time table, or its `DefaultEnvPalette`. The
Cloudy table and the weather state are not read, so every scene gets a blue sky. U: the code that picks the table by
weather and blends palettes (wm +0x10 / +0x18 / +0x20 and the weight +0x28c read by `scene_env_value_get` 0x803da5b0).

## Recipe: the time-of-day sun (IsSolarMotion)

With IsSolarMotion set, `scene_env_wm_input_build` 0x803eb170 does not build the fixed light. The main light then
follows the clock. This recipe reproduces env 0x170 in verify_hyrulefield_child bit for bit:
(0.044533927, −0.672731876, −0.738545001), that is 0x3d366935, 0xbf2c3828, 0xbf3d1149. The check is a float32
emulation of the listed instructions with glibc's sinf, cosf, tanf and atanf.

Notation: fl(·) rounds to float32, fma(a, b, c) = fl(a·b + c) with one rounding, k = g_83e6038c = 0x3c8efa36
(π/180), and all arithmetic is float32 in the order given. C unless marked.

### 1. Inputs: `scene_env_wm_input_build` (solar branch, 0x803eb6f8..0x803eb980)

Each field is read through the WorldParam `$parent` chain. The memcpy at `scene_env_wm_update` 0x803ce174 then copies
input +0x1c..+0x70 to wm+0x86c.

| wm | Value | HF child |
|---|---|---|
| +0x894 | fl(SunRiseAzimuth · k) | 90° |
| +0x898 | fl(SunElevation · k) | 42.33° |
| +0x89c | fl(MoonElevation · k) | 42.33° |
| +0x8a0 | fl(MainLightMinElevation · k) | 20° |
| +0x8a4 | fl(SkyScatterLightMinElevation · k), the sky's travel clamp only | 3° |
| +0x8a8 | SunMotionModify | 0.75 |
| +0x8ac | MoonMotionModify | 0.5 |

The clock t, an integer in seconds, is input +0x14. It is the clock object `[env+0xd48]` word +0x28, or +0x58 when
its +9 bit 1 is set. While the clock's +0x74 is below 1, the value is a blend from +0x6c
(0x803eb388..0x803ebaac).

### 2. The day window: `f_803d32a0` (called from `scene_env_wm_update` +0x12c)

- rise = SunriseHoure·3600 + SunriseMin·60 and set = SunsetHoure·3600 + SunsetMin·60. Then rise −= (rise == set).
- wm+0xcd0 = rise mod 86400, and wm+0xcd4 = D = (set − rise) mod 86400. The mod is always in [0, 86400).
- The moon window uses the `WmGlobalParam` fields MoonRiseOffsetMin (+0x89c) and MoonSetOffsetMin (+0x8a0), both 0
  in Default:
  - wm+0xcd8 = (set + 60·MoonRiseOffsetMin) mod 86400;
  - wm+0xcdc = ((rise + 60·MoonSetOffsetMin) − (set + 60·MoonRiseOffsetMin)) mod 86400.
- HF child: rise 4:00 (SunriseHoure 4, SunriseMin default 0), set 19:40, so cd0 = 14400 and D = 56400.

### 3. The orbit: `f_803d32a0` 0x803d35e8..0x803d39f4

Two rotation steps, each with s = sinf(h) and c = cosf(h), applied to v = (vx, vy, vz):

- RX(h): (vx, fma(−B, vz, fl(A·vy)), fma(vz, A, fl(vy·B))), with A = fl(1 + −fl(s·fl(s+s))) and B = fl(s·fl(c+c)).
- RY(h): (fma(vz, B, fl(−C·vx)), vy, fma(vz, −C, fl(−B·vx))), with B = fl(s·fl(c+c)) and C = fma(fl(s+s), s, −1).

The game's sequences include terms multiplied by ±0. Leaving them out as above is bit-exact, including the sign of
zero, for random inputs. Let q = g_83e604c0 = π/4, Az = wm+0x894 and v0 = (0, 0, −1):

- **Axis** wm+0x38 = RY(fma(Az, −0.5, −q)) · RX(fma(wm+0x898, 0.5, q)) · v0. For HF it is
  (2.19e-7, 0.73928, −0.67340).
- **Moon axis** wm+0x44 is the same, with wm+0x89c.
- **Base** wm+0x50 = RY(fl(Az·−0.5)) · RX(0) · v0. For HF it is (1, 0, 1.34e-7).

### 4. The day fraction: `f_803cd500(wm+0xcd0 pair, t)`

d = (t − cd0) mod 86400.

- **Day** (d < D): f = clamp(fl((float)d / (float)D), 0, 1).
- **Night:**
  - N = 86400 − D, as (cd0 − (cd0 + D)) mod 86400;
  - g = clamp(fl((float)((t − cd0 − D) mod 86400) / (float)N), 0, 1);
  - r = fl((float)N / (float)D);
  - f = fma(r, g, 1) when g < 0.5, else fl(r·fl(g − 1)).

### 5. The direction: `scene_env_sun_dir_time` 0x803cd750

The function computes two outputs. Output a1 (wm+0xafc) uses x = fl(f·π). Output a2 (wm+0xb08) uses
x = fl(clamp(f, 0, 1)·π), with the clamp done before the multiply. π is g_83e610e4 = 0x40490fdb.

1. **Warp,** with m = wm+0x8a8:
   - if x < π/2 (0x3fc90fdb): θ = atanf(fl(tanf(x)·m));
   - if x > π/2 and |fl(x − π/2)| > 2⁻²³: θ = fl(π − atanf(fl(tanf(fl(π − x))·m)));
   - otherwise θ = x.
2. **Rotate** the base by θ about the axis. With h = fl(θ·−0.5), sn = sinf(h) and cs = cosf(h):
   - x = ax·sn, y = ay·sn, z = az·sn;
   - X2 = x+x, Y2 = y+y, W2 = cs+cs.

   Each product below is rounded:

   | Term | Value |
   |---|---|
   | xy | X2·y |
   | xz | z·X2 |
   | yz | Y2·z |
   | zw | z·W2 |
   | xw | x·W2 |
   | yw | y·W2 |
   | nx | −(x·X2) |
   | nz | (z·z)·−2 |
   | oy | fma(−Y2, y, 1) |

   | Matrix entry | Value |
   |---|---|
   | m00 | oy + nz |
   | m01 | xy − zw |
   | m02 | xz + yw |
   | m10 | zw + xy |
   | m11 | (nx + 1) + nz |
   | m12 | yz − xw |
   | m20 | xz − yw |
   | m21 | yz + xw |
   | m22 | oy + nx |

   With v the base:
   - out.x = fma(vz, m02, fma(m00, vx, fl(vy·m01)));
   - out.y = fma(vz, m12, fma(m11, vy, fl(m10·vx)));
   - out.z = fma(vz, m22, fma(vy, m21, fl(m20·vx))).

The function returns ((t mod 86400) − cd8) mod 86400 ≥ cdc, which is true outside the moon window.

### 6. The main light: `f_803ccfd0(wm, wm+0xb38, t)`, called at `scene_env_wm_update` 0x803cf770

1. **Source:** the sun's a2 output when ((t − cd8) mod 86400) ≥ cdc. Otherwise the moon (`f_803cd150`, not decoded).
2. **Clamp:** y = sinf(wm+0x8a0) when y < sinf(wm+0x8a0).
3. **Normalise:** l = sqrtf(fma(z, z, fma(y, y, fl(x·x)))). It returns 0 when l ≤ g_83e604ac. When l is infinite,
   it first scales by g_83e60ccc. Then inv = fl(1 / l).
4. **Result:** wm+0xb38 = (−fl(inv·x), −fl(inv·y), −fl(inv·z)). Env 0x170 is this vector: the bits match, so the
   copy chain through the light object `wm+0x6dc` (from 0x803cec60) does not change it (I).

The HF sample has t = 43200 (12:00:00), so f = fl(28800 / 56400) = 0x3f02b931. Only that second reproduces 0x170:
t ± 1 already differ in the fifth digit. The sample must carry the clock, `[env+0xd48]`+0x28, or else this fixed
value.

Not covered:
- the moon direction `f_803cd150`;
- the B332 override in `scene_env_wm_update` (0x803d02c8), taken when `f_803cde10(wm+0x448)` holds or wm+0xcf9 & 0x38:
  - it rebuilds b2c / b38 from atan2 angles, from DemoPalette values 1 / 3 or wm+0xd24 / +0xd28;
  - verify_hyrulefield_child does not take it, because the bits match without it;
- the smoothed wm+0x6c4 copy of a1.

## Open questions

- **DemoPalette direct sun**: with input +0x60 == 1, palette index 0x55 (IsDirectSun*) switches the direction to
  palette values 0x57 (azimuth) and 0x56 (elevation) (0x803ce880).
- **WorldParam field names.** MainLightAzimuth (+0xdc) and MainLightElevation (+0xe0) are I, from the bgyml key order
  and the values. The registration `f_803eed30` names these offsets (C): +0xe4 MainLightMinElevation, +0xf0
  MoonElevation, +0xf4 MoonMotionModify, +0x104 SkyScatterLightMinElevation, +0x114 SunElevation, +0x11c
  SunMotionModify, +0x120 SunRiseAzimuth, +0x124 / +0x128 SunriseHoure / SunriseMin, +0x12c / +0x130 SunsetHoure /
  SunsetMin, +0x16f IsSolarMotion. So +0x104 is not MainLightMinElevation.
- **The sun intensity site.** Sun intensity = BgDifIntensity × 2^−EV' matches both captures, but the multiplying site
  is not found. `math_color_temperature_to_rgb` 0x831fa050 (Planckian colour) is called at 0x803de514 with a constant
  temperature for another light; the sun's call site is not read.
- **The light object step** (`[obj+0x1e0][view]`, written by `ubo_env_block_write`) between `[scene+0xc98]+0x6c0` and
  env m5 is not read; the values are equal (I).
- **Exposure buffer A's quantity**, and which programs read the record's +0x10.
