# Palette, exposure and sun: what is not in libs

The world manager's update (palette choice, the clock, the sun and the moon, the exposure EV and EV', the tint) is code:
`gsys::WorldEnv` (`gsys_WorldEnv.h`, `gsys_WorldEnvUpdate.cpp`, `gsys_WorldEnvSun.cpp`). The averaging is
`SceneShadingAnalyzer`, the GPU sums its passes (`gsys_LightExposure.cpp`); see [gsys: environment](../../libs/docs/gsys-environment.md).
The palette's indices are in [seam/environment-and-lights](seam/environment-and-lights.md#the-palette-getters). This page
keeps facts the code does not show and open questions.

Marks: C = read in the code, or the formula gives the captured bytes; I = inferred; U = unknown.

## The exposure

EV is exact when ExposureShadowCorrect and ExposureBakeLightCorrect are 0 (the Sage Room). Kokiri night has EV' =
6.084756 against EV = 8; Kokiri day (EV' − EV) / BakeLightCorrect = 0.766 = averageB. Palette values 1..4 are
ExposureShadowCorrect, ExposureBakeLightCorrect, ExposureBakeLightMin- and MaxLuminance (I by name).

**The GPU sums.** Stage 0xc dispatches one 16 × 16 group per sum, in the order C, B, A (0x80661e74, 0x80661ef4,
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

## STOPGAP(tonemap-kp): HdrComposeParam.cBaseParam k and p

Both captures hold 1 at c3 +0x34 and +0x38. The object (0x80 bytes, `f_80dd9900`, scene+0xb98) holds the
3 × 4 colour matrix at +8 (white balance) and its program at +0x78. `pass_copy_color_buffer` (`gsys_ColorCopy.h`) updates
+0x38..+0x68 from `[scene+0xb88]`, scene+0x1568..+0x1580 and scene+0x1570 / +0x1574 (I: p and k). The upload is not
found. c3 +0x40, +0x50 are not decoded: Sage Room (3.5, 0.65, 0.75, 0.1) and (1e-6, −1.192, −3.710, 1).

## STOPGAP(m19-default): camera block m19

m19 (`gsys::ViewBlockSetup`) holds a debug colour table (RGB / RG / RB / GB at 1.0, again at 0.498, RGB at 0.247) only in
the Sage Room's main view. Elsewhere it is (0, 0, 0, 1) × 18. I: `f_8007b3c0` writes it over `f_80364ee0`'s default.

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
