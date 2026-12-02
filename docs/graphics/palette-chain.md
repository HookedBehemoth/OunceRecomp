# Palette, exposure and sun: what is not in libs

How values are read and the exposure is averaged is in [gsys: environment](../../libs/docs/gsys-environment.md). The
palette files and the sun are in `hr/palette.cpp`. This page keeps the parts that are still game or engine code, values
seen in captures and the `STOPGAP` sources. The palette's indices are in
[seam/environment-and-lights](seam/environment-and-lights.md#the-palette-getters).

Marks: C = read in the code, or the formula gives the captured bytes; I = inferred; U = unknown.

## STOPGAP(ev-adapted): EV' = EV

A sample carries EV' (`exposure_value_adapted`, env 0x38c); otherwise the zoo uses EV. That is exact when
ExposureShadowCorrect and ExposureBakeLightCorrect are 0 (the Sage Room). Kokiri night needs EV' = 6.084756 against EV = 8.

The chain is code: `SceneShadingAnalyzer::Update` and `EnvWorldParams::GetExposure`. Missing for the zoo: the GPU sums.
`scene_env_wm_update` 0x803ce120 stores EV at wm+0x6b4, EV' at wm+0x6b0 and 2^−EV' at wm+0x6bc. Palette values 1..4 are
ExposureShadowCorrect, ExposureBakeLightCorrect, ExposureBakeLightMin- and MaxLuminance (I by name). Kokiri:
(EV' − EV) / BakeLightCorrect = 0.766 = averageB. `f_803e57d0`(wm+0x448, 0x23) is added (0 in both captures).

**The GPU sums** (engine code). Stage 0xc dispatches one 16 × 16 group per sum, in the order C, B, A (0x80661e74, 0x80661ef4,
0x80662098). Thread i samples uv = (((i + 0.5) / 16)·2 − 1)·scale + offset (then ·0.5 + 0.5). It writes a 16-byte record
at +0x10 + 16i and adds into the header. View depth is clamped to [−far, 0] after adding near.

| Sum | Program | Per sample | Header |
|---|---|---|---|
| C (+0x268) | `exposure_pass_sum_c`, `aba5e6af` | 0 or 1 from three depth textures and the view depth | +0 |
| B (+0x1d8) | `exposure_pass_sum_b`, `435a0138` | the baked light: probe SH × env 0x380 plus the sky's, × env 0x388 | +0..+8 rgb, +0xc luminance (0.2989, 0.5866, 0.1144) |
| A (+0x30) | `exposure_pass_sum_a`, `59207944` | the sun's shadow term at the depth | +0 |

Windows in `sample_kokiri_day`: A and B scale (0.5, 0.8), offset (0, −0.15), near 1, far 10; C scale (0.8, 0.8), far 12.

### P, the analyzer parameters

`System/GameGraphics/SceneShadingAnalyzerParam/Default...bgyml` (`f_831cd130` visits). Offsets, override byte at +0xb0 on:

| Field | Offset | Default file |
|---|---|---|
| Shadow SamplingRangeScale / Offset / ViewDepthOffset | +0xa4 / +0x9c / +0xac | not set |
| ShadowDepthLimit | +0x94 | 10 |
| Probe SamplingRangeScale / Offset / ViewDepthOffset | +0x88 / +0x80 / +0x90 | not set |
| ProbeDepthLimit | +0x78 | 10 |
| InnerMask SamplingRangeScale / Offset / ViewDepthOffst | +0x68 / +0x60 / +0x70 | (0.8, 0.8) / (0, −0.15) / not set |
| InnerMaskDepthLimit | +0x58 | 12 |
| LuminanceRatioSmoothingFrameNum | +0x74 | 1 (use U) |
| CharaLightAutoExposureCurve | +0x38 | Linear, MaxX 0.5, (1, 1) |

Smoothing lengths 15 (A, B, C). A field that the file does not set takes the class default; the constructor is not
found (U), so the windows above are its values.

## STOPGAP(exposure-tint): exposure object +0x3a8

`scene_env_wm_apply` stores the tint +0x3a8 from palette colour 0x52 (CubeMapAmbientColor) as (r·a, g·a, b·a, 1) (C).
Both captures hold (1, 1, 1, 1), which the zoo uses.

## STOPGAP(tonemap-kp): HdrComposeParam.cBaseParam k and p

Both captures hold 1 at c3 +0x34 and +0x38; the zoo uses them. The object (0x80 bytes, `f_80dd9900`, scene+0xb98) holds the
3 × 4 colour matrix at +8 (white balance) and its program at +0x78. `pass_copy_color_buffer` updates +0x38..+0x68 from
`[scene+0xb88]`, scene+0x1568..+0x1580 and scene+0x1570 / +0x1574 (I: p and k). The upload is not found. c3 +0x40, +0x50
are not decoded: Sage Room (3.5, 0.65, 0.75, 0.1) and (1e-6, −1.192, −3.710, 1).

## STOPGAP(m19-default): camera block m19

m19 holds a debug colour table (RGB / RG / RB / GB at 1.0, again at 0.498, RGB at 0.247) only in the Sage Room's main
view. Elsewhere it is (0, 0, 0, 1) × 18. I: `f_8007b3c0` writes it over `f_80364ee0`'s default. The zoo uses the Sage
Room's words. To close it, read the default stores of `f_80364ee0`.

## STOPGAP(weather): palette selection

The zoo takes the palette from `BasePalette_Bluesky`'s time table, or `DefaultEnvPalette`. The Cloudy table and the weather
state are not read. U: the code that picks the table by weather.

## Recipe: the time-of-day sun (IsSolarMotion)

`hr/palette.cpp` `solar_travel` is the recipe, and gives verify_hyrulefield_child's env 0x170 to the bit
(0x3d366935, 0xbf2c3828, 0xbf3d1149; clock 43200; ±1 second differs in the fifth digit). Game functions, for a port:
input 0x803eb6f8 (`scene_env_wm_input_build`), day window `f_803d32a0`, day fraction `f_803cd500`, direction
`scene_env_sun_dir_time` 0x803cd750, main light `f_803ccfd0` (0x803cf770).

Not covered there:

- The moon (`f_803cd150`), taken when ((t − cd8) mod 86400) < cdc. It uses MoonElevation and MoonMotionModify (wm+0x89c,
  +0x8ac) and the window from `MoonRiseOffsetMin` and `MoonSetOffsetMin`, both 0 in WmGlobalParam's Default.
- The sky's travel is clamped by SkyScatterLightMinElevation (wm+0x8a4, 3° in HF), the light by MainLightMinElevation.
- The DemoPalette override in `scene_env_wm_update` 0x803d02c8, taken when `f_803cde10(wm+0x448)` or wm+0xcf9 & 0x38.
- The smoothed copy wm+0x6c4.
- The clock: object `[env+0xd48]` word +0x28, or +0x58 when its +9 bit 1 is set; a blend from +0x6c while +0x74 < 1.

Hyrule Field child (degrees): SunRiseAzimuth 90, SunElevation 42.33, MoonElevation 42.33, MainLightMinElevation 20,
SkyScatterLightMinElevation 3; SunMotionModify 0.75, MoonMotionModify 0.5; sunrise 4:00, sunset 19:40.

## Open questions

- **DemoPalette direct sun:** with input +0x60 == 1, palette index 0x55 switches to values 0x57 (azimuth) and 0x56.
- **WorldParam names** (C, registration `f_803eed30`): +0xe4 MainLightMinElevation, +0xf0 MoonElevation, +0xf4
  MoonMotionModify, +0x104 SkyScatterLightMinElevation, +0x114 SunElevation, +0x11c SunMotionModify, +0x120
  SunRiseAzimuth, +0x124 SunriseHoure, +0x128 SunriseMin, +0x12c SunsetHoure, +0x130 SunsetMin, +0x16f IsSolarMotion.
  MainLightAzimuth (+0xdc) and MainLightElevation (+0xe0) are I.
- **The sun's intensity site:** BgDifIntensity × 2^−EV' matches both captures; the place of the product is not found.
- **The light object step** between `[scene+0xc98]+0x6c0` and env m5 is not read; the values are equal (I).
- **The light's scale** wm+0x704 is BgDifIntensity (I).
- **averageC's reader,** and which programs read the record's +0x10.
