# Sky: what is not in libs

The sky's blocks are code: [gsys: environment](../../libs/docs/gsys-environment.md), `gsys_SkyAtmosphere.h`. The sky
drawing (table bake, `sky_analyze`, the draw) is in `hr/sky.cpp`. This page keeps the `STOPGAP` sources, captures and
open questions. Marks: C = read; I = inferred; U = unknown. `[ca0]` is the cube sky, `[c98]` the main sky.

## `ground_color`

`gsys::ApplySceneRenderingMode` overwrites it in both skies: rgb 0, alpha 1 in modes 1 and 6, else 0. The block's +0x60 is
rgb and 1 − alpha: (0, 0, 0, 1) outdoors (every capture), (0, 0, 0, 0) in a dungeon (I). SkyParam's file value
(MainField: (0.5, 0.4, 0.3, 1)) and the constructor's (0.2, 0.2, 0.2, 0) are never drawn. The bake does not use it.

## STOPGAP(palette-defaults): values a palette chain lacks

When no palette has a field, the game takes the root struct's value. Its constructor is not found (U).

| Field | Zoo default | Evidence |
|---|---|---|
| `SfParam_far` | 15000 | volume_fog_scene (I) |
| `SfParam_density` | 0.85 | volume_fog_scene (I) |
| `SfParam_oppositionscale` (value 0x81) | 3 | env 0x64c in the three captures that lack it |
| `SkyArbitraryColorHour6` / `Hour12` | (1, 1, 1, 0) | Kokiri's captured atmosphere +0x90, +0xa0 |

## The cube sky does not get the SkyParam file

`sky_param_list_apply` 0x80f04250 writes the file's 48 fields (by crc32) into the sky at `[binding+0x18]`, and that is
`[c98]` only (`texdata_model_procedural` 0x80ddae48). So `[ca0]` keeps `DynamicModifySunColor` (+0x740) = 0 (C, the
capture). No code stores `[ca0]` into a binding's +0x18. The per-frame copy in `UpdateSceneEnv` copies +0x6c0.. and other
fields, not +0x638 and +0xa48.

### Recipe: `WmGlobalParam` writes the static fields of both skies

`sky_static_param_from_wm` 0x83470d00 (game code, from `f_803ed930` +0x54) runs when E+0x28 bit 1 and scene+0xe20 bit 1
are set and a main sky exists. It first sets E+0xc98..+0xccc to NaN. Four values, from WmGlobalParam by hash 0x1a17bbc8:

| Index | Field | Offset (override) | Sky | Stored |
|---|---|---|---|---|
| 0x3f | `Rayleigh_baseHeigh` (5.0 in Default) | +0x8b0 (+0x8d5) | +0x5d0 | as is |
| 0x40 | `Mie_baseHeight` | +0x890 (+0x8d6) | +0x618 | as is |
| 0x41 | `Mie_scatteringCoeff` | +0x894 (+0x8d7) | +0x638 | max(0, v) |
| 0x42 | `Mie_symmetricalPropert` | +0x898 (+0x8d8) | +0x658 | clamp(v, 0, 1) |

Then the same into `[ca0]`, and the main sky's +0x5f0..+0x5f8 (Rayleigh coefficient). The other three defaults are U; the
watch run saw `[ca0]`+0x638 go 0.004 → 0.0018 (HF's `static_mie`). The function then binds a texture through
`[[[g_84c9e880]+0x58]]+0x1af0` and writes the mode table at `[g_84c9e870]+0xedc8` (not traced).

## What stands between the sky draw and the scene target

The sky (`92d275bc`) is not tinted later. Only the fog composite changes its pixels, through the fog pre-pass pair's alpha
([fog](fog.md)). Clouds are DrawPass 5 effects drawn into that pair. HF (`verify_hf_batch15`), mean of the top 300 rows:
after the sky (0.096, 0.447, 1.307), after opaque (0.094, 0.380, 1.087), after the composite (0.278, 0.563, 0.943).

## How the clouds are shaded (C, the fragment program `6ede931b`)

The seven HF cloud draws have no shadow pass. The self-shadow is baked into two textures, as light from six directions.

| Input | Where | Use |
|---|---|---|
| Texture0 `..._10degLgtA_NN_Fca` | c2 +0x40 | rgb: light from the three positive axes; a: the shape |
| Texture1 `..._10degLgtB_NN_Fca` | c2 +0x48 | light from the three negative axes |
| Texture2 `..._10deg_NN_Fi` | c2 +0x50 | r², added near the sun |
| A noise texture | c2 +0x68 | a scales the lit colour by 1 + (a − 1) × u7 +0xb0 |
| Sky table, two froxel volumes, water volume | c2 +0x80, +0x90, +0x98, +0xe0 | fog, sky fade |
| `gsys_user1` | FS storage 0 (c0 +0x540) | the sky's SH |
| u7 | sun direction +0x00, colour +0x40, tints +0x80, +0x90, scalars +0x8c.. | STOPGAP(vfx-cb3) |
| u16 | +0x1c (ShaderParam7) | scales the sun and horizon terms |

- **Sun term:** the sun's travel in the sheet's tangent frame. A negative component times LgtA, a positive times LgtB; sums
  added, ^1.1, × 0.5625 × luminance of the sun × 0.10142 (blended to 1 by u7 +0xa0 × ShaderParam7); × 25 × the lit tint.
- **Ambient term:** SH along the six axes with exponent 1 + 2·sat(0.162868·|L1| / 0.282095·L0); blended to the constant,
  clamped, times LgtA or LgtB; + 5 × luminance of the sum × the ambient tint.
- **Alpha:** sat(Texture0.a × Generic6.w × Generic9.x) × Generic9.x; discarded at 0.

All uniform words of the seven draws equal the zoo's. Not compared: the ambient record, the volumes, the water result.

## Stars and the system blocks

- `pass_stars` 0x80663980 (stage 0x10) records only when `[[scene+0xc38]+0x700] == 1`; no capture has one (needs night).
- agl, vfx, sky and post programs get the view's blocks from `sysbind_system` 0x80101ec0: c7 the per-view small block,
  c12 `gsys_context` (`view+0x3e0`), c15 `gsys_environment` (`[ctx+0x598]`, sets its first-bind flag). Effects read c12 and
  c15; sky programs do not. It also binds the textures "SkyInscatter" (location 12) and 流体密度, 流体速度, 水面速度, 室内マスク.

## Open questions

- **`[sky+0xbc0]` bits 0–2:** no writer found (0x1130060 at construction; bit 2 set for the cube sky). The Sage Room bakes
  the table but records no sky draw.
- **wm+0xb5c** (sky +0x860): `f_83445180` over the palette's time window; not read. The zoo keeps 0 (I).
- **wm+0xcf8 bit 0** zeroes SfParam_density. Its writer is not read.
- **FogStart / FogEnd blend paths** (0x803daf..0x803db10c): not read; a still scene does not take them (I).

## Old section names

"the rendering-mode apply" and STOPGAP(sky-ground): `ground_color`. "WmGlobalParam writes the static fields": the recipe above.
