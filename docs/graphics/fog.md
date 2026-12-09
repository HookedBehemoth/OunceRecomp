# Fog: what is not in libs

The fog's update, block packing and passes are code: [gsys: environment](../../libs/docs/gsys-environment.md),
`gsys_VolumeFog.h` (`UpdateVolumeFog`, `UpdateClockAndWind`), `gsys_SceneDispatch.h` (`DrawWaterFog` = `pass_fog_water`,
`DrawReducePrepass`, `DrawReduced` = `pass_fog_type3`), `gsys_FluidFog.h` (`pass_fluid_depth`, `pass_fluid_fog`), and the
effects' blend and cull in `gsys_VfxCallback.h`. This page keeps facts about the game's data and open questions. The
fluid behind the fluid fog is in [fluid.md](fluid.md), effects in [vfx.md](vfx.md).

Marks: C = read in the code, the shaders or the bytes; I = inferred; U = unknown. "fog" is the object `[scene+0xc50]`;
S is its scene context.

## Run-time words a capture must carry

Words S +0x188, +0x18c, +0x1ac, +0x1c4 and +0x1f0..+0x1f8 (clock, z power, wind) sum over earlier frames, and the history
bit S +0x1c8 needs the last frame's volumes: a single frame does not reproduce them (STOPGAP(fog-state),
STOPGAP(fog-history)). The game's history word is 1 in every capture. Still U: the writers of fog +0x1260, +0x1264 and
+0x11a4, and the world wind's.

## The pre-pass pair: vfx DrawPass 5 and 3

"FogPrePass AfterWater" and "BeforeWataer" are cleared to (0, 0, 0, 1); method 5 is drawn, then the fluid fog, then method
3. A method 5 shader writes only output 0 (BeforeWater). A method 3 shader writes zeros to 0 and its colour to 1
(AfterWater). The depth is the half-size one (I).

Emitters per scene (C, the banc files; DrawPass 5 / 3 / 22):

| Scene | Effects |
|---|---|
| HyruleField Child Static | `Fog_DeathMountain_00` 6/7/0, `Fog_HyruleCastle_00` 0/21/0, `Fog_HyruleLakeArea_00` 29/0/0, `Fog_Kokiri_00` 6/1/0, `Fog_ZoraArea_00` 5/7/0, `MorningFog_CameraEnvEffect_00` 0/2/0 |
| HyruleField Child Dynamic | `HyruleField_KokiriFog_00` 0/1/0 |
| KokiriForest Child | `MidFog_00..07` 0/2–3/0, `DekuArea_Fog_00..02` 0/4, 3, 6/0, `WaterFall_DryIce_00..04` 0/4, 6, 2, 2, 2/0, `DryIceGround_00` and `DekuTree_Fog_HideFace_00` 0/0/1, `WaterFall_00` 0/0/1 |
| InsideTheDekuTree | `HoleFx_01..05` 0/6, 4, 2, 5, 3/0 |
| LostWood Child | `DryIceHint_00` 0/4/0, `_01` 0/0/2 |

(All names start with `EftLoc_` plus the scene.) Captured draws: HF rt 41 3 (method 22), rt 42 164 (method 5; 107 are the
Zora River), rt 44 36 (method 3); Kokiri rt 40 6, rt 41 and 43 the fluid, rt 44 13; Deku rt 37, 39 the fluid.

### Recipe: the blend states of the fog targets

What the pair holds: colour is the light already weighted by its coverage; alpha is what still shows behind it. The
composite `f_802a7380` (`1c3387c4`) weights the scene colour by alpha (checked: where alpha is < 0.001, the scene
becomes the pair's colour to 0.008). That is why gsys binds its own blend state over the file's
(`gsys::ApplyVfxBlendOverride`, states in [vfx reference](../../libs/docs/vfx.md)). Every rt 41, 42 and 44 draw of HF
has k = 0, except draw 65 (`Obj_Sun`'s glow, k = 1). Flag 5 of the renderer follows BlendType 1 (I).

The eset cull (`gsys::CullVfxEmitterSet`) does not test method 5, so HF's rt 42 holds
`Env_Hyrule_Fog_DeathMountain_00` and `Env_Hyrule_Fog_ZoraArea_00`, which the main camera's sphere test rejects. Methods
3 and 22 are tested.

### The fluid fog (the Deku and Kokiri ground fog)

`pass_fluid_fog` draws one mesh task into the pair, after `pass_fluid_depth` (960×540, when fog +0x19 is 1). Code:
`gsys_FluidFog.h`. Height map arrays: Deku 560×500×20, Kokiri 1360×1000×8.

### The ReducePrePass and fog TYPE 3

The ReducePrePass (method 22, 960×540 RGBA16F) is composited into the HDR colour by fog TYPE 3. The sun's occlusion
(`pass_scene_dispatch` 0x8065fa70) reads it too, so these effects also hide the sun.

## Open questions

- **env 0x658's switch** `[scene+0xe34]` bit 17: no setter found (1 in all captures).
- **wm+0xcf8 bit 0** zeroes the scatter density and the adhoc alpha (0x803daf0c). No writer found.
- **wm+0xaf8** (= wm+0xaf0 when > 0, else +0xaf4) moves the adhoc colour, FogStart to −25 and FogEnd to 600.
- **The area transition record** (wm+0xc84..+0xc94, ramp wm+0xc80): owner U (I: an area fog override).
- **The alternative sources** `f_803e57d0(wm+0x448, 7 / 9 / 0xb)`, when `f_803dfcd0(…, 6 / 8 / 0xa)` hold: not read.
- **The global record's bits 1 and 2** (S +0x210). Bit 0 is WorldParam byte +0x171, whose name is U.
- **S +0x1fc's scale**, and **`[scene+0xc60]`'s view +0x200** (882's slot 13): U.

Capture questions: F1 the pair after `pass_fog_water` in samples other than HF; F2 the rt-to-image map of rt 40, 41, 44;
F3 Deku's palette chain (SfParam_density), or wm+0xcf8, for its 0 density.
