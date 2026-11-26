# Palette, exposure and sun: stopgap sources and open questions

The zoo reproduces the palette chain for a still scene: palette and WorldParam loading, the white-balance matrix
(`scene_white_balance_update` 0x80355d20), the exposure words (`exposure_env_set` 0x803e16a0), c7
`p_dynamic_exposure`, the sun colour and intensity, the fixed main-light direction, and the tonemap. The code in
`zoo/render/palette.{h,cpp}` and `zoo/render/scene_inputs.{h,cpp}` cites the game functions. This page keeps the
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
     last P+0x98 values. The writer of +0x310 is U.
   - b = saturate((B.header[0xc] / 256 − Min) / (Max − Min)) when Max > Min, else 0 (or +0x388 when bit 5); avgB
     (+0x34c) = mean of the last P+0x7c values of 1 − b. Skipped while +0x3a4 bit 0 or 1 is set.
   - C = C.header[0] / 256 (or +0x384, bit 4); avgC (+0x36c) over P+0x5c frames. Its reader is U.
   - P = `[[exposure+0x390]+0x150]`, the exposure param struct (U: its file and field names).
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

**To replace the stopgap**, trace: P (window, depth range, lengths), exposure +0x310, the palette names of values 1..4,
`f_803e57d0` index 0x23, and A's cascade inputs. Then run the sums and the averages over several frames per sample.

## STOPGAP(exposure-tint): exposure object +0x3a8

The exposure record (`gsys_user1`) +0x10..+0x2c = `scene+0xdb0` × exposure +0x3a8, written by `exposure_light_readback`
(0x803575a0..0x8035761c). `scene_env_wm_apply` stores +0x3a8 (0x803dab2c..0x803dab58) from palette colour 0x52
(`f_803e2380`) as (r·a, g·a, b·a, 1) (C). The palette field name of colour 0x52 is U. Both captures hold (1, 1, 1, 1),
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

## Open questions

- **The time-of-day sun.** `scene_env_wm_input_build` 0x803eb170 sets input +0x60 = 1 (the fixed light) unless the
  WorldParam component's byte +0x16f bit 0 is set (I: IsSolarMotion). Otherwise `scene_env_wm_update` (0x803cf718)
  takes the sun (`scene_env_sun_dir_time` 0x803cd750, into wm +0xafc / +0xb08) or the moon (`f_803cd150`, +0xb14 /
  +0xb20) by the time against wm+0xcdc. The sun is the base vector wm+0x50 rotated about the axis wm+0x38 by an angle
  from `f_803cd500(time)`·π, warped by atan(tan(·)·wm+0x8a8). Not decoded. HyruleField (MainField) probably uses it.
- **DemoPalette direct sun**: with input +0x60 == 1, palette index 0x55 (IsDirectSun*) switches the direction to
  palette values 0x57 (azimuth) and 0x56 (elevation) (0x803ce880).
- **WorldParam field names** (MainLightAzimuth, Elevation, MinElevation at component +0xdc, +0xe0, +0x104) are I, from
  the bgyml key order and the values.
- **The sun intensity site.** Sun intensity = BgDifIntensity × 2^−EV' matches both captures, but the multiplying site
  is not found. `math_color_temperature_to_rgb` 0x831fa050 (Planckian colour) is called at 0x803de514 with a constant
  temperature for another light; the sun's call site is not read.
- **The light object step** (`[obj+0x1e0][view]`, written by `ubo_env_block_write`) between `[scene+0xc98]+0x6c0` and
  env m5 is not read; the values are equal (I).
- **Exposure buffer A's quantity**, and which programs read the record's +0x10.
