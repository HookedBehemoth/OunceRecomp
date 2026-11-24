# The main light's direction (env m5)

The environment block's m5 (c6 0x170) is the world-space direction the main light travels (see
[blocks-environment.md](blocks-environment.md)). This page says where it comes from. Machine-readable form:
`tools/dump/block_layouts.json` → `sun_direction`.

Marks: **C** confirmed (code read and bytes match), **I** inferred.

## The result

For a scene whose world uses the fixed main light (both captures):

```
A = MainLightAzimuth, E = MainLightElevation, Emin = MainLightMinElevation   (degrees)
k = 0.01745329424738884f                                                     (float32 pi/180)
v = ( sin(A·k)·cos(E·k),  max(sin(E·k), sin(Emin·k)),  cos(A·k)·cos(E·k) )
m5 = -v / |v|                                                                (float32 throughout)
```

The values come from the world's `game::wm::WorldParam`. The files are romfs
`WorldMgr/WorldParam/<world>.game__wm__WorldParam.bgyml`, and each one merges its `$parent` chain.

| Scene | WorldParam (chain) | A | E | m5 (computed = captured, bit for bit) |
|---|---|---|---|---|
| Sage Room | SageRoom → Dungeon | 0 | 90 | (0, -1, 1.6292068e-07) = `00000000 bf800000 342eef4c` |
| Kokiri (night) | KokiriForest_Child → SpecialField | 333.36 | 50.76 | (0.2836335, -0.7745031, -0.5654176) = `3e913869 bf4645d6 bf10bf35` |

**C**: both computed vectors equal the captured m5 words exactly. The time of day does not matter here: Kokiri was
captured at night with the same vector. Neither chain sets MainLightMinElevation, so the input keeps its default
-π/2 and the clamp has no effect (FixedField sets 15°). The palette has no direction field, and `dir_main.Direction`
of `agl/EnvObjMgrParam/Main`, (-0.3975, -0.6179, -0.6784), is **not** used.

The other WorldParams name their own angles, for example DeathMountainTrail_Child (300, 55), HyruleCastle (-60, 58)
and ZoraRiver_Child (231.12, 72.36). Dungeon-type worlds inherit (0, 90), a light straight down.

## The chain

1. **`scene_env_wm_input_build` (`f_803eb170`)** fills an input struct on its stack (sp+0x10) and passes it to
   `scene_env_wm_update` as `x1`.
   - Defaults (0x803eb248): `+0x54` = 0xbfc90fdc (-π/2), `+0x58` = 1.0.
   - It looks up a WorldParam component (type `g_84c9dbd8`, in the list at `[[this+0xd58]+0x150]`). Unless the
     component's byte `+0x16f` bit 0 is set (I: IsSolarMotion), it sets `+0x60 = 1`. It also sets `+0x64..+0x6c` =
     (sin A cos E, sin E, cos A cos E), with A = `[comp+0xdc]`·k and E = `[comp+0xe0]`·k (0x803eb4d4..0x803eb53c).
   - `+0x54 = [comp+0x104]`·k (0x803eb8c0): the minimum elevation, I by the name order. `+0x58 = [comp+0x11c]`
     (0x803eb928). `+0x50` is set at 0x803eb854; not decoded. `+0x14` comes from `[[this+0xd48]+0x20 or 0x50]+8`, I:
     the time of day in seconds (the update reduces it mod 86400).
2. **`scene_env_wm_update` (`f_803ce120`)** copies `input+0x1c..+0x6f` to `wm+0x86c..`, so `wm+0x8a4` holds the
   minimum elevation. Then:
   - when `input+0x60 == 1` (0x803ce880), it calls the palette's virtual `+0x30` with index 0x55. If that is true (a
     DemoPalette `IsDirectSun*`), the vector is built from palette values 0x57 (azimuth) and 0x56 (elevation) in the
     same form. Otherwise it is `input+0x64..+0x6c`. It is stored to `wm+0xb2c..+0xb34` (0x803ce954), with its
     negation at `+0xb38`;
   - otherwise (0x803cf718) it takes the time-of-day sun (`scene_env_sun_dir_time`, `f_803cd750`, into
     `+0xafc/+0xb08`) or moon (`f_803cd150`, into `+0xb14/+0xb20`). It chooses by the time against `wm+0xcdc` and
     copies the choice to `+0xb2c`. The sun is the base vector `wm+0x50` rotated about the axis `wm+0x38` by an
     angle from `f_803cd500(time)`·π, warped by `atan(tan(·)·wm+0x8a8)`. That path is **not** decoded further.
3. **`scene_env_wm_apply` (`f_803da7d0`, 0x803dba10..0x803dbac0)** writes
   `[scene+0xc98]+0x6c0 = -normalize(wm+0xb2c, max(wm+0xb30, sin(wm+0x8a4)), wm+0xb34)`.
4. **`scene_env_procedural_update` (`f_80494700`, 0x80498634)** copies `[scene+0xc98]+0x6c0..+0x6c8` into the 0x630-byte
   procedural struct at `+0x3d0` (written as item `+0x3f0`), w = 0, so it lands at env 0x5e0. It also normalises a
   copy into `[scene+0xca0]+0x6c0`.
5. **env m5** (0x170) holds the same three words as env 0x5e0 in both captures (C, bytes). The step through the light
   object (`[obj+0x1e0][view]`, written by `ubo_env_block_write`) is not read. Its value is equal, so the light takes
   its direction from the same `+0x6c0` (I).

The sky's atmosphere block carries `-m5` (towards the light) at +0x20 (see [sky.md](sky.md)).

## For the zoo

Read the scene's WorldParam chain, take A, E and Emin (default -90), and compute m5 as above in float32. m2[0].dir is
`view3x3 · m5`.

## Not done

- The time-of-day path (`IsSolarMotion`, or worlds without a fixed light): `f_803cd500`, the axis/base vectors
  `wm+0x38`/`+0x50`, `f_803cd150` (moon) and the sun/moon switch at `wm+0xcdc`. HyruleField (MainField) probably uses
  it.
- The WorldParam component's field names: they are inferred from the bgyml key order and the values, not from a field
  visitor.
