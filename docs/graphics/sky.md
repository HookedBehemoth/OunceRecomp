# Sky: stopgap sources and open questions

The zoo reproduces the sky: the SkyParam and skybin files, the dims, atmosphere and view blocks, the in-scatter LUT
bake, `sky_analyze` and the sky draw, for the main sky `[scene+0xc98]` and the cube sky `[scene+0xca0]`. The code in
`hr/sky.{h,cpp}` and `renderer.cpp` cites the game functions word by word. This page keeps only what the code
does not: the sources behind the sky's STOPGAP tags, the passes not done, and open questions.

Marks: C = read in the code or the bytes; I = inferred; U = unknown.

## `ground_color` (implemented: `sky_frame`)

The atmosphere block's +0x60 is `ground_color` rgb and 1 − sat(`ground_color`.a), read raw from sky +0xa48..+0xa54 by
`sky_atmosphere_block_write` 0x8049a0c0 (C).

| Source | Value |
|---|---|
| `agl/SkyParam/MainField.agl__SkyParam.bgyml` `GroundColor` | (0.5, 0.4, 0.3, 1) |
| `sky_lut_set_construct` 0x80cfc060 default | (0.2, 0.2, 0.2, 0) |
| Captured block +0x60 (every sample) | (0, 0, 0, 1), so the stored colour is (0, 0, 0, 0) or alpha ≥ 1 |

- `sky_param_list_apply` 0x80f04250 copies the file's 48 fields by crc32 (`ground_color` = 0xfcbdae14) (C).
- Only the sky draw's fragment shader reads it (cGroundColor, c4 +0x60); the bake does not.

### Recipe: the rendering-mode apply overwrites `ground_color` (C)

The watch run `work/oot/runs/watch_hf` sees two 8-byte stores clear +0xa48 at p244/245. They are in
`scene_rendering_mode_apply` 0x80ea2840 (called from `gfx_system_update` +0xf4 and `job_scheduler`). The function
returns at once unless scene+0xe20 bit 1 is set. The mode m is the byte `[[g_84c9e740]]+0x2e5` (the rendering mode;
see [ambient-probe.md](ambient-probe.md)). For both skies, `[scene+0xc98]` (0x80ea29c4..0x80ea29cc) and
`[scene+0xca0]` (0x80ea29d4..0x80ea29dc), it stores:

- +0xa48 (8 bytes) = 0 and +0xa50 = 0, so `ground_color` rgb = 0;
- +0xa54 (`ground_color`.a) = 1.0 when m is 1 or 6, else 0.

So the block's +0x60 is (0, 0, 0, 1) for m = 0 (Hyrule Field, Kokiri, Sage), which matches the captures, and
(0, 0, 0, 0) for m = 1 (the Deku Tree, I by the RenderingMode index). The file's `GroundColor` never reaches the draw
after this apply.

## STOPGAP(palette-defaults): values a palette chain lacks

The sky reads these palette values; when no palette of the chain has the field, the game reads the root struct's
value. The ResEnvPalette constructor that sets those defaults is not found (U).

| Field | Zoo default | Evidence |
|---|---|---|
| `SfParam_far` | 15000 | volume_fog_scene (I) |
| `SfParam_density` | 0.85 | volume_fog_scene (I) |
| `SfParam_oppositionscale` (value 0x81, palette +0x178, scene+0xde8) | 3 | env 0x64c in the three captures whose palettes lack it (KokiriForest_Noon, InsideTheDekuTree, SageRoom) |
| `SkyArbitraryColorHour6` / `Hour12` | (1, 1, 1, 0) | the captured atmosphere +0x90 / +0xa0 in Kokiri |

To close it: find the ResEnvPalette constructor (the struct the palette getters `env_palette_color_get` 0x803e3ca0
and `env_palette_value_get` 0x80478a60 read) and read its stores.

## The cube sky does not get the SkyParam file

`sky_param_list_apply` 0x80f04250 writes the file's fields into the sky at `[binding+0x18]` (0x80f04274). The binding
here is `[[a2+0x1c8 table]+0x670]+0x6c8`, from `f_80ddc210`. C unless marked:

- `texdata_model_procedural` creates both skies with `sky_lut_set_construct`: `[scene+0xc98]` at 0x80ddad4c and
  `[scene+0xca0]` at 0x80ddade0. It sets the binding's target to the main sky only: `binding+0x18 = [scene+0xc98]`
  (0x80ddae48). It also sets `[ca0]+0xbc0` bit 2 and clears bit 7.
- That binding does not write the cube's +0x740 (`DynamicModifySunColor`, atmosphere block +0x78). It stays 0
  (`sky_lut_set_construct` 0x80cfc478), which matches the captured 0.
- Other file fields of the cube are written: the HF cube atmosphere +0x0c is 0.0018, the file's `static_mie`, not the
  constructor's 0.004. The cube's ground +0x60 is 0. So some writer sets `[ca0]`+0x638 and +0xa48 (U). It is not
  the per-frame copy in `scene_env_procedural_update` (0x80494818..), which copies +0x6c0.., +0x6f0.., the colour
  pairs +0x760..+0x858, +0x860..+0x9cc, +0xab0 / +0xad0 / +0xaf0 and +0x678 / +0x698 / +0x6b8, but neither +0x638 nor
  +0xa48 (C).
- Also ruled out (C):
  - **No code stores `[ca0]` into a binding's +0x18.** A scan for `ldr xN, [.., #0xca0]` followed by
    `str xN, [.., #0x18]` finds none.
  - **`sky_lut_copy`** (from `sky_lut_scene_load`, for both skies) copies only the three LUT textures.
  - **The direct stores to +0x638 / +0xa48** in the sky code are only the constructor's defaults:
    0x3b83126f = 0.004 at 0x80cfc2c8, and 0x3e4ccccd = 0.2 at 0x80cfc970.
  - **No name registry.** `f_80723d70(this, +0x540, "sky")` stores crc32("sky") at list +0x1c. Its
    `f_8355e9e0(g_84ea1b88, …)` interns the name string; it is not a list registry.
- How the apply is reached (C): `sky_param_list_apply` is slot +0x80 of two binding vtables, 0x84c1f6c0 and
  0x84c1f760 (vptr = vtable + 0x10). Slot +0x48, `f_80f04220`, calls it with mode 0. `f_80a6f920` calls slot +0x48
  on each resource binding after linking it (0x80a6fa14). Its target is that binding's +0x18.
  - The 0x630-byte records that `f_80a6cc20` builds hold a binding with vtable 0x84c1f760 at +0x388. The writer of
    their +0x18 is not found.

### Recipe: `WmGlobalParam` writes the static fields of both skies (C)

The watch run sees `[ca0]`+0x638 go from 0.004 to 0.0018 once, at p424-431 on BaseProcExecutor. The store is in
`sky_static_param_from_wm` 0x83470d00 (from `f_803ed930` +0x54, from `f_803ec480` +0xb00). E is its argument (the
env object; E+0x60 is the palette set that `scene_env_value_get` reads). It holds the mutex at E+8 and:

1. Sets E+0xc98..+0xccc (14 words) to NaN (0x7fc00000).
2. Does the rest only when E+0x28 bit 1 is set, and only when the scene `[[g_84c9e740]+0x1e8]` has +0xe20 bit 1 and a
   main sky S = `[scene+0xc98]`.
3. Reads four values through `scene_env_value_get(E+0x60, i, 0)`. These indices do not read the palette:
   `env_palette_value_get` resolves them in the `game__wm__WmGlobalParam` file (by hash 0x1a17bbc8, following the
   parent chain while the field's override bit is clear):

   | Index | WmGlobalParam field | Offset (override bit) | Sky field | Stored |
   |---|---|---|---|---|
   | 0x3f | `Rayleigh_baseHeigh` | +0x8b0 (+0x8d5) | +0x5d0 `static_rayleigh_base_height` | as is |
   | 0x40 | `Mie_baseHeight` | +0x890 (+0x8d6) | +0x618 `static_mie_base_height` | as is |
   | 0x41 | `Mie_scatteringCoeff` | +0x894 (+0x8d7) | +0x638 `static_mie_scattering_coeff` | max(0, v) |
   | 0x42 | `Mie_symmetricalPropert` | +0x898 (+0x8d8) | +0x658 `static_mie_symmetrical_prop` | clamp(v, 0, 1) |

   The field names come from the WmGlobalParam visitor `f_831a81c0` (each getter, `f_831a8920` / `f_831a8980` /
   `f_831a8a70` / `f_831a8b60`, runs right before its key).
4. Stores the four into S (0x83470f94..0x83470fc0). S keeps its own +0x5f0..+0x5f8
   (`static_rayleigh_scattering_coeff`).
5. If `[scene+0xca0]` exists, stores the same four into it, and copies S's +0x5f0 (8 bytes) and +0x5f8 into it
   (0x83470fd0..0x83470fe8).

So both skies take their static base heights, mie coefficient and mie symmetry from WmGlobalParam, not from the
SkyParam file. The cube sky's `static_rayleigh_scattering_coeff` is the main sky's. `Default.game__wm__WmGlobalParam`
sets only `Rayleigh_baseHeigh` (5.0). The other three come from the parent chain or the struct's defaults. The
struct's constructor is not found (U), so the 0.0018 default is read only from the watch run.

The function then binds a texture through `[[[g_84c9e880]+0x58]]+0x1af0` and writes the mode byte table at
`[g_84c9e870]+0xedc8` from E+0x860 (not traced further).

## What stands between the sky draw and the scene target (C, `verify_hf_batch15`)

The sky draw (`92d275bc`) is not scaled or tinted afterwards. The only pass that changes sky pixels before the post
chain is the fog composite `f_802a7380` (`1c3387c4`), which reads the fog pre-pass pair:

| Stage (dump item) | Mean of the top 300 rows |
|---|---|
| After the sky draw (63) | (0.096, 0.447, 1.307) |
| After the opaque and translucent colour passes (90) | (0.094, 0.380, 1.087): geometry covers part of the rows |
| After the composite (92) | (0.278, 0.563, 0.943) |
| The scene target at the bloom mask (114) | (0.278, 0.563, 0.942) |

The clouds are not drawn into the scene colour. They are the DrawPass 5 vfx draws into the pair's BeforeWater
target, and the composite lays them over the sky with the pair's alpha as the sky's weight. The zoo's pair has alpha
1 everywhere, so the zoo adds the clouds to the full sky colour. That is the too-bright sky and the clouds without
shading: both are one defect, and its recipe is in [fog.md](fog.md) "Recipe: the blend states of the fog targets".
Where the game's alpha is below 0.01 (8.8% of the frame, the dense clouds), the zoo's scene target is above the
game's by (0.17, 0.58, 1.30), which is the sky colour beneath (0.12, 0.51, 1.42) within the pair's own colour error.

## How the clouds are shaded (C, the fragment program `6ede931b`)

The seven Hyrule Field cloud draws are `Env_CloudSetSky_00/FarCloud` (`129a3ba2` / `59dfa087`) and
`Env_Basic_Cloud_Final_00`'s `Tex00`..`Tex02` (`3eab6019` / `6ede931b`) and `Near_Tex00`..`02` (FS `33b5f408`). There
is no shadow pass, no second sample along the sun and no shadow term from another target. The self-shadow is baked
into two textures per cloud sheet, as light arriving along six axes:

| Input | Where | Use |
|---|---|---|
| Texture0, `..._10degLgtA_NN_Fca` | c2 +0x40 | rgb: the light arriving from the three positive axes of the sheet's frame; a: the shape's alpha |
| Texture1, `..._10degLgtB_NN_Fca` | c2 +0x48 | rgb: the light arriving from the three negative axes |
| Texture2, `..._10deg_NN_Fi` | c2 +0x50 | r, squared: added to the sun term near the sun |
| A noise texture | c2 +0x68 | a: scales the lit colour by 1 + (a − 1) × u7 +0xb0 |
| The sky in-scatter LUT | c2 +0x80 | the fade to the sky colour towards the horizon, and the fog colour |
| Two froxel volumes | c2 +0x90, +0x98 | the volume fog's extinction and in-scatter along the view |
| The water-volume result (480×270 RGBA32F) | c2 +0xe0 | r and g: depths that split the froxel lookup |
| The ambient record, `gsys_user1` | FS storage 0 (c0 +0x540): +0x30 the constant term, +0x40 / +0x50 / +0x60 the linear terms | the sky's SH from `sky_analyze` |
| u7, `NnVfx3CustomShaderConstantBuffer3` | +0x00 sun direction, +0x40 sun colour, +0x80 lit tint, +0x90 ambient tint, +0x8c, +0x9c, +0xa0, +0xac, +0xb0 scalars | `STOPGAP(vfx-cb3)` |
| u16 | +0x1c (ShaderParam7) | scales the sun and horizon terms |

- **The sun term** (v119): the light's direction of travel (u7 +0x00) is taken into the sheet's tangent frame (the
  vertex stage's Generic15, 16 and 18). Per axis, a negative component is multiplied by LgtA's channel and a positive
  one by LgtB's; the three sums are added, raised to 1.1 and scaled by 0.5625 and by the luminance of the sun colour ×
  0.10142 (blended to 1 by u7 +0xa0 × ShaderParam7). The result × 25 × the lit tint u7 +0x80 is the sun-lit colour.
- **The ambient term** (v120): the SH of the ambient record is evaluated along the six axes of the same frame, with
  the exponent 1 + 2·sat(0.162868·|L1| / 0.282095·L0). Each value is blended to the constant term, clamped at 0 and
  multiplied by the matching LgtA or LgtB channel; 5 × the luminance of the sum × the ambient tint u7 +0x90 is added.
- **Alpha** is sat(Texture0's alpha × Generic6 w × Generic9 x) × Generic9 x; the fragment is discarded when it is
  0. I: Generic9 x is the emitter's alpha (the ELink's Alpha curve), Generic6 w the particle's.

Checked against the capture for the seven draws: every uniform word the fragment stage reads (u7, u12, u13, u15,
u16) and u14 equal the zoo's. Not compared, because the capture does not dump them for these draws: the ambient
record at the draw, the froxel volumes, and the water-volume result (which diverges on 5% of its pixels,
[pass-manifest.md](pass-manifest.md) row 32). The zoo's cloud colour where the game's alpha is below 0.01 is
(0.330, 0.653, 1.034) against (0.336, 0.677, 1.093): 2% to 5% low. No input is at a neutral value; the shading is
lost in the composite, not in the draw.

## Open questions

- **`[sky+0xbc0]` bits 0-2.** Their writer is not found. The constructor stores 0x1130060;
  `texdata_model_procedural` sets bit 2 for the cube sky only. The Sage Room capture bakes the LUT but records no sky
  draw, although the traced gates pass. The zoo draws a sky there.
- **wm +0xb5c** (sky +0x860, atmosphere +0x70): `scene_env_wm_update` stores 0 at 0x803ce96c, then the clock blend
  (0x803cfc28, `f_83445180`) runs over the palette's time window. Not read; the zoo's fixed clock keeps 0 (I).
- **wm +0xcf8 bit 0** zeroes +0x8c0 (SfParam_density). Its writer is not read; the zoo keeps it clear.
- **The FogStart / FogEnd blend paths** (0x803daf..0x803db10c) are not read; a still scene does not take them (I).
- **Stars.** `pass_stars` 0x80663980 (stage 0x10) records only when `[[scene+0xc38]+0x700] == 1`. No capture has a
  star draw; all samples are day or indoor. A night capture is needed.

## System blocks for non-archive programs (C)

The agl, vfx3, sky and post programs get the view's blocks from `sysbind_system` 0x80101ec0 through
`sysbind_ubo_block` 0x80101060. The location word's bytes give the slot (c = 3 + location):

| Call | Location word | Slot | Block |
|---|---|---|---|
| 0x80101f2c | 0xfb040404 | c7 | the per-view small block |
| 0x80102020 | 0xfb090909 | c12 | `view+0x3e0`: the view's `gsys_context` (camera) block, the same address the model draws bind as c3 |
| 0x80102054 | 0xfb0c0c0c | c15 | `[ctx+0x598]`: the view's `gsys_environment` block, the model draws' c6 (sets its first-bind flag +0xc0) |

- The vfx3 effect programs (c13 emitter, c14 resource) read c12 and c15; the sky programs do not.
- `sysbind_system` also binds named textures through `f_80104e60` (not read): "SkyInscatter" at location 12
  (0x80102f5c, from `[[scene+0xc98]+0x528]+8`), and 流体密度, 流体速度, 水面速度 and 室内マスク.
