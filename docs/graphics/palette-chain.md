# From the environment palette to the scene-dependent block values

This page covers the values the zoo used to copy from a capture: the tonemap colour matrix, the exposure words, the sun
colour and intensity, and c7's `p_dynamic_exposure`. For each it gives the function that produces it, the palette
fields it reads, the formula, and the check against both `debug.blockdump=1500` captures:

- `work/oot/runs/blocks_sage`, the Sage Room zoo;
- `work/oot/runs/blocks_kokiri`, Kokiri Forest at night.

The block layouts are in [blocks-environment.md](blocks-environment.md) and [blocks-camera.md](blocks-camera.md).

**Marks:**

- **C (bytes)**: the formula reproduces both captures to float precision.
- **C (code)**: read in the listing.
- **I**: inferred.

## The palettes

Palettes are `game::wm::ResEnvPalette` files in `romfs/Pack/EnvPalette.pack` (274 of them). A file may name a
`$parent`, and a field it lacks falls back to the parent. `work/handover/tools/palette.py <Name> [field...]` prints
one.

The scene's wm environment object keeps the active palettes at `+0x10`, `+0x18` and `+0x20`, and a blend weight at
`+0x28c`. **`scene_env_value_get` (`f_803da5b0`)** returns a palette value by index (the palette's virtual getter,
vtable `+0x38`). It blends two palettes by `+0x28c` during a transition **C (code)**. With a still scene, one palette
applies.

| Capture | Palette | Evidence |
|---|---|---|
| Sage Room | `SageRoom` | every value below matches |
| Kokiri (night) | `KokiriForest_Night` | WhiteBalance 5500/0, ExposureValue 8, BgDifColor (0.425, 0.8, 1.0) and BgDifIntensity 4480 all match |

The getter's index is not the order of the field visitor (`scene_env_palette_fields_visit`). These are known:

| Index | Field | How it is known |
|---|---|---|
| 0x00 | ExposureValue | C (bytes) |
| 0x2e | WhiteBalanceTemperature | C (bytes) |
| 0x2f | WhiteBalanceTint | C (bytes) |
| 0x3b | SkySunColor + SkySunColorIntensity (BgDifColor + BgDifIntensity with SkySunColorNoUse), colour getter `f_803e3ca0` | C (code, sky.md "The files") |
| 0x3c, 0x3d, 0x3e | SkyRParam_rayleigh_amplifier, SkyRParam_mie_symmetrical, SkyRParam_mie_amplifier (scalar getter `f_80478a60`, cases 60..62) | C (code) |
| 0x6b..0x71 | SkyArbitraryColorHour0, Hour6, Hour12, ZenithA, ZenithB, ZenithC, ZenithD (colour getter) | C (code) |
| 0x01-0x04 | ExposureShadowCorrect, ExposureBakeLightCorrect, ExposureBakeLightMinLuminance, ExposureBakeLightMaxLuminance | I: their roles in the code fit, and the visitor lists them in this order |

## 1. The tonemap colour matrix M (hdr_compose c3 +0x00..+0x2f)

**The chain** (C, code):

1. **`f_803da7d0`** (the wm environment's per-frame apply, at `0x803dd08c`) writes
   `[scene+0xc68]+0xc0 = value(0x2e)` and `+0xc4 = value(0x2f)`.
2. **`scene_white_balance_update` (`f_80355d20`)**, called from `f_831f25a0` (`0x831f2a94`), builds a 3x3 matrix at
   `[scene+0xc68]+0x98..+0xb8` from those two values. It also uploads `(T, tint, 0, 0)` and the three rows into its own
   uniform block.
3. **`f_831f25a0`** then copies the three rows, as float4 rows with w = 0, to `[scene+0xb98]+0x08/+0x18/+0x28`. That
   is the HdrCompose parameter object, so they land at c3 +0x00, +0x10 and +0x20.

**The formula.** It is UE4's `WhiteBalance` (all constants read from the listing):

1. **Daylight locus.** `x_D(T')` is the CIE daylight polynomial in `1/T'`, with `T' = T · 1.4388/1.438`. Below
   `T' = 7000` the coefficients are (-4.607e9, 2.9678e6, 99.11, 0.244063); above it (-2.0064e9, 1.9018e6, 247.48,
   0.23704). Then `y_D = -3x² + 2.87x - 0.275`.
2. **Planckian locus.** `(u, v)(T)` is Krystek's rational fit, and `x = 3u/(2u - 8v + 4)`, `y = 2v/(2u - 8v + 4)`.
3. **The source white** is the Planckian point when T < 4000, else the daylight point.
4. **The tint** moves the white along the isotherm, as UE4 does: `(u, v) += tint · 0.05 · (-v̂, û)`, where `(û, v̂)`
   is `(u, v)` normalised. The source white gets that same offset.
5. **The matrix** is a Bradford adaptation from the source white to D65 (LMS of D65 = (0.941379, 1.040436, 1.089767)):
   `M = XYZ→sRGB · Bradford⁻¹ · diag(LMS_D65 / LMS_src) · Bradford · sRGB→XYZ`.

| Capture | Palette T, tint | Max error vs the bytes |
|---|---|---|
| Sage Room | 6000, 0 | 5.6e-7 |
| Kokiri | 5500, 0 | 5.5e-7 |

**C (bytes)** for both. `work/handover/tools/wb_game.py` is the float32 reference.

## 2. The exposure words

**`exposure_env_set` (`f_803e16a0`)** takes the scene (`[[g_84c9e740]+0x1e8]`) and three floats: s0 = EV', s1 =
2^-EV', s2 = 2^-EV. Its caller is `f_803da7d0`, which passes `+0x6b0`, `+0x6bc` and `+0x6c0` of the wm object. It
stores the values on the scene (C, code):

- `scene+0xda8 = EV'`, `+0xdac = 2^-EV'`;
- `+0xdb0 = (scene+0xe20 & 0x1000) ? 2^-EV' : 2^-EV`;
- `[scene+0xc00]+0x2fc = EV'` (the exposure object).

It then copies them into every procedural item of `[scene+0x990]` (0x8d0 bytes each; the env block is item + 0x1f0):

| env | Value |
|---|---|
| 0x380 | `+0xdb0` |
| 0x384 | `+0xdac` |
| 0x388 | `+0xdb0 / +0xdac` |
| 0x38c | `+0xda8` |

**Where EV and EV' come from** (`f_803ce120`, the wm environment's update; C, code):

- **EV.** `wm+0x6b4 = EV = value(0)` (ExposureValue), and `wm+0x6c0 = 1/max(exp2(EV), ε)`.
- **EV'.** `wm+0x6b0 = EV' = scene_env_value_adjusted` (`f_803d94b0`, index 0xd). When the exposure object's flags
  allow it (`+0x3a0` bit 1 set, bit 2 clear), that function returns
  `EV' = EV + value(1) · avgA + value(2) · avgB + value(0x23 of the second table)`. Then `wm+0x6bc = 2^-EV'`.
- **The averages** are kept by **`exposure_light_readback`** over `exposure_param_len_a/b` frames.
  - avgA (`+0x32c`) comes from buffer A, which is not decoded.
  - avgB (`+0x34c`) is the mean of `1 - saturate((L - value(3)) / (value(4) - value(3)))`, where L is
    `light_sum_B[+0xc] / 256`. That sum is GPU-computed by `exposure_pass_sum_b`.

So EV' is the **per-frame adaptation**. With a still camera it settles at
`EV + ExposureBakeLightCorrect · (1 - saturate((L - Min)/(Max - Min)))`, plus the ShadowCorrect term (I for the field
names). L is measured on the GPU, so the zoo can only reproduce it with that pass. When both corrections are 0 (the
Sage Room), EV' = EV exactly.

**The exposure record.** `gsys_user1 +0x10..+0x2c = scene+0xdb0 × (exposure object +0x3a8)`, written by
`exposure_light_readback` (C, code). The bytes equal env 0x380 in both captures, so `+0x3a8` is (1, 1, 1, 1) there (I).

**Checks against the bytes:**

| | Sage Room | Kokiri |
|---|---|---|
| ExposureValue (palette) | 3 | 8 |
| env 0x380 = 2^-EV | 0.125 | 2^-8 |
| env 0x38c = EV' | 3 | 6.084756 |
| implied avgB = (EV' - EV) / BakeLightCorrect | (correction 0) | 1.915244 / 2.5 = 0.766 |
| env 0x384 = 2^-EV' | 0.125 | 0.0147335 = 2^-6.084756 |
| env 0x388 = 0x380 / 0x384 | 1 | 0.265127 |

All are **C (bytes)**. The flag `scene+0xe20 & 0x1000` was clear in both captures.

**c7 `p_dynamic_exposure` (24).** `exposure_env_set` sets this scene-material parameter to `min(EV'/18 + 1/9, 1)`
(constants `g_83e60f64` = 1/18, `g_83e60f50` = 1/9). It gives 0.27778 for the Sage Room and 0.44916 for Kokiri.
**C (bytes, code)**.

## 3. The sun (env m2[0])

**The colour.** With `BgDifUseTemperature`, the colour is the Planckian-locus chromaticity at BgDifTemperature, as
linear sRGB at luminance Y = 1. Otherwise it is BgDifColor.

| Capture | Palette | Formula | Bytes / intensity |
|---|---|---|---|
| Sage Room | 7500 K | (0.973985, 0.989973, 1.176004) | (0.973987, 0.989973, 1.176004): error 1.5e-6 |
| Kokiri | UseTemperature off, BgDifColor (0.425, 0.8, 1.0) | (0.425, 0.8, 1.0) | (0.42500, 0.80000, 1.0) |

**C (bytes).** The converter is **`math_color_temperature_to_rgb` (`f_831fa050`)**: it holds the same Krystek constants,
a tint term (×0.05) and a 3x3 output. Its call site for the sun is not read (I). `f_803da7d0` calls it at
`0x803de514` with a constant temperature for another light.

**The intensity** (m2[0] +0x0c, and the w of +0x10 and +0x20) is `BgDifIntensity × env 0x384` (2^-EV'):

- Sage Room: 18 × 0.125 = 2.25;
- Kokiri: 4480 × 0.0147335 = 66.0061 (bytes 66.00609).

**C (bytes).** The site that multiplies them is not found (I). The palette field `HemiLightIsEnableExposureLink`
suggests the same link for the hemisphere light.

## 4. Camera m19

m19 holds the debug colour table (RGB/RG/RB/GB at 1.0, again at 0.498, RGB at 0.247) only in the Sage Room's main
view. Kokiri's main view, and the Sage Room's shadow views (5, 6, 7), hold the default `(0, 0, 0, 1)` x18. So the table
is **data written for some views**, probably by `f_8007b3c0` over `f_80364ee0`'s default (I). For a zoo, use the
default.

## Not done

- The site that scales the sun by 2^-EV'.
- Exposure buffer A's quantity.
- The term `value(0x23)` of the second table in `f_803d94b0`: 0 in both captures.
