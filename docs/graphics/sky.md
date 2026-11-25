# Sky: stopgap sources and open questions

The zoo reproduces the sky: the SkyParam and skybin files, the dims, atmosphere and view blocks, the in-scatter LUT
bake, `sky_analyze` and the sky draw, for the main sky `[scene+0xc98]` and the cube sky `[scene+0xca0]`. The code in
`zoo/render/sky.{h,cpp}` and `renderer.cpp` cites the game functions word by word. This page keeps only what the code
does not: the sources behind the sky's STOPGAP tags, the passes not done, and open questions.

Marks: C = read in the code or the bytes; I = inferred; U = unknown.

## STOPGAP(sky-ground): `ground_color`

The atmosphere block's +0x60 is `ground_color` rgb and 1 − sat(`ground_color`.a), read raw from sky +0xa48..+0xa54 by
`sky_atmosphere_block_write` 0x8049a0c0 (C).

| Source | Value |
|---|---|
| `agl/SkyParam/MainField.agl__SkyParam.bgyml` `GroundColor` | (0.5, 0.4, 0.3, 1) |
| `sky_lut_set_construct` 0x80cfc060 default | (0.2, 0.2, 0.2, 0) |
| Captured block +0x60 (every sample) | (0, 0, 0, 1), so the stored colour is (0, 0, 0, 0) or alpha ≥ 1 |

- `sky_param_list_apply` 0x80f04250 copies the file's 48 fields by crc32 (`ground_color` = 0xfcbdae14) (C).
- No later writer was found: `scene_env_wm_apply` and `scene_env_procedural_update` do not write +0xa48; the hash
  0xfcbdae14 occurs only in the apply; the string only in the constructor; `GroundColor` in the romfs only in the
  hemisphere and sky files (C).
- Only the sky draw's fragment shader reads it (cGroundColor, c4 +0x60); the bake does not.
- To close it: find the store that zeroes +0xa48 after the apply (a watchpoint on sky +0xa48 in a run, or the apply's
  mode 1 / 2 callers).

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
