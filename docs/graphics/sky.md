# Sky: what is not in libs

The sky's blocks, tables and draws are code: [gsys: environment](../../libs/docs/gsys-environment.md),
`gsys_SkyAtmosphere.h`, `gsys_SkyTables.h` (`pass_sky_lut`, `sky_bake_on_demand`), `gsys_SkyDraw.cpp`, `gsys_Stars.h`
(`pass_stars`). The ground colour is overwritten in `ApplySceneRenderingMode`; wm+0xb5c is the twilight
(`WorldEnv`, `CalcTwilight`). This page keeps facts the code does not show and open questions. Marks: C = read;
I = inferred; U = unknown. `[ca0]` is the cube sky, `[c98]` the main sky.

## STOPGAP(palette-defaults): values a palette chain lacks

When no palette has a field, the game takes the root struct's value. Its constructor is not found (U). Values the
captures imply:

| Field | Value | Evidence |
|---|---|---|
| `SfParam_far` | 15000 | volume_fog_scene (I) |
| `SfParam_density` | 0.85 | volume_fog_scene (I) |
| `SfParam_oppositionscale` (value 0x81) | 3 | env 0x64c in the three captures that lack it |
| `SkyArbitraryColorHour6` / `Hour12` | (1, 1, 1, 0) | Kokiri's captured atmosphere +0x90, +0xa0 |

## The cube sky does not get the SkyParam file

`sky_param_list_apply` 0x80f04250 (engine code) writes the file's 48 fields (by crc32) into the sky at
`[binding+0x18]`, and that is `[c98]` only (`texdata_model_procedural` 0x80ddae48). So `[ca0]` keeps
`DynamicModifySunColor` (+0x740) = 0 (C, the capture). No code stores `[ca0]` into a binding's +0x18. The per-frame copy
in `UpdateSceneEnv` copies +0x6c0.. and other fields, not +0x638 and +0xa48.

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
([fog](fog.md)). Clouds are DrawPass 5 effects drawn into that pair.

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
| u7 | sun direction +0x00, colour +0x40, tints +0x80, +0x90, scalars +0x8c.. | STOPGAP(vfx-cb3) in [vfx](vfx.md) |
| u16 | +0x1c (ShaderParam7) | scales the sun and horizon terms |

- **Sun term:** the sun's travel in the sheet's tangent frame. A negative component times LgtA, a positive times LgtB; sums
  added, ^1.1, × 0.5625 × luminance of the sun × 0.10142 (blended to 1 by u7 +0xa0 × ShaderParam7); × 25 × the lit tint.
- **Ambient term:** SH along the six axes with exponent 1 + 2·sat(0.162868·|L1| / 0.282095·L0); blended to the constant,
  clamped, times LgtA or LgtB; + 5 × luminance of the sum × the ambient tint.
- **Alpha:** sat(Texture0.a × Generic6.w × Generic9.x) × Generic9.x; discarded at 0.

## Open questions

- **`[sky+0xbc0]` bits 0–2:** no writer found (0x1130060 at construction; bit 2 set for the cube sky). The Sage Room bakes
  the table but records no sky draw.
- **wm+0xcf8 bit 0** zeroes SfParam_density. Its writer is not read.
- **FogStart / FogEnd blend paths** (0x803daf..0x803db10c): not read; a still scene does not take them (I).

## Old section names

"the rendering-mode apply" and STOPGAP(sky-ground): the ground colour, now `ApplySceneRenderingMode`.
"WmGlobalParam writes the static fields": the recipe above.
