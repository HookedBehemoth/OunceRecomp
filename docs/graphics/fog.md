# Fog: what is not in libs

The fog's update and block packing are code: [gsys: environment](../../libs/docs/gsys-environment.md),
`gsys_VolumeFog.h`. This page keeps the `STOPGAP` sources, the fog passes the zoo does not draw and open questions.
The fluid behind the fluid fog is in [fluid.md](fluid.md), effects in [vfx.md](vfx.md).

Marks: C = read in the code, the shaders or the bytes; I = inferred; U = unknown. "fog" is the object `[scene+0xc50]`;
S is its scene context.

## STOPGAP(fog-state): the summed run-time words

Words S +0x188, +0x18c, +0x1ac, +0x1c4 and +0x1f0..+0x1f8 sum over earlier frames (`UpdateClockAndWind`, `UpdateZPower`
in `gsys_VolumeFog.cpp`). The zoo takes them from the sample, else the first frame's values. Unknown: the 28 words per
frame of `[scene+0xb28]`, the writers of fog +0x1260, +0x1264 and +0x11a4, and the world wind's. The layer at
S +0x1d0 / +0x1e0 is the height map's (the player's height picks it, I).

## STOPGAP(fog-history): S +0x1c8

The history bit's rule is in `UpdateVolumeFog`. The zoo renders one frame from cleared volumes and writes 0 (the first
frame's value). The game's word is 1 in every capture. Reproducing it needs several frames or the captured volumes.

## STOPGAP(fog-water-sets): S +0x3b0..+0x5df

The five water fog sets come from fog +0xe30.., filled by `UpdateSceneEnv` (`SetFogRecords`). The zoo writes zeros and
has no water volume, so no froxel reads them.

## STOPGAP(worldparam-defaults): VolumeFogStart / EndDistance

`scene_env_wm_apply` stores fog +0x1258 and +0x125c from `[[wm+0x30]+0x150]` (0x803db970, 0x803db920), +0x1268 and +0x126c
the constant z power. Defaults when the chain lacks them: 1 and 200 (200 is C by the Deku Tree), false / 1. To close it,
read the WorldParam constructor.

## Textures the froxel chain binds as placeholders

- STOPGAP(fog-static-shadow): 879 / 882 t1, White2D for the static depth shadow map.
- STOPGAP(fog-projection): 882 t3, White2D for projection B's texture (`ubo_projection_tex_write` 0x80426710).
- STOPGAP(fog-height-map-tex): 882 t4, Black2DArray for the GameBancParam height map (view slot 26).

## Passes the zoo does not draw, or draws in part

### The pre-pass pair: vfx DrawPass 5 and 3

`pass_fog_water` 0x8028b110 makes "FogPrePass AfterWater" and "BeforeWataer" (fog view +0x580, +0x5d0). It clears both to
(0, 0, 0, 1), draws method 5, then the fluid fog, then method 3, both without a clear. A method 5 shader writes only
output 0 (BeforeWater). A method 3 shader writes zeros to 0 and its colour to 1 (AfterWater). The depth is the half-size
one (I). `vfx_draw_by_method` 0x8027bfe0 draws only when fog +0x1a is 1, the view's flags have both bits (0x8027c014), the
manager has the method bit (`[+0x13ec]`) and a group has emitters of it.

The zoo leaves out the continuous emitters, RandomType 0 emitters and the fluid fog ([vfx.md](vfx.md)).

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
becomes the pair's colour to 0.008). So gsys binds its own blend state; code: `gsys::ApplyVfxBlendOverride`, states in
[vfx reference](../../libs/docs/vfx.md). The states' numbers (`vfx_gsys_blend_states_init` 0x80880160):

| k | Colour (src, dst, op) | Alpha |
|---|---|---|
| 0 | SRC_ALPHA, 1 − SRC_ALPHA, ADD | ZERO, 1 − SRC_ALPHA, ADD |
| 1 | SRC_ALPHA, ONE, ADD | ZERO, ONE, ADD |
| 4 | ONE, ONE, MAX | ONE, ONE, MIN |

Info bytes: 0x706 / 7, 0x106 / 1, 0x01040101 / 0x301. Enable, depth, cull and mask stay the file's. Every rt 41, 42 and
44 draw of HF has k = 0, except draw 65 (`Obj_Sun`'s glow, k = 1). Flag 5 of the renderer follows BlendType 1 (I).

In HF (`verify_hf_batch15`) the game's BeforeWater alpha has a mean of 0.873; the zoo had 1.0, which is the too-bright
sky. The colour the composite removes, (0.015, 0.059, 0.161), explains 87%, 79% and 93% of the difference. Where alpha
is 1 (67% of the frame) the pictures differ by less than 0.006.

### Recipe: the eset cull does not apply to method 5

Code: `gsys::CullVfxEmitterSet`. That is why HF's rt 42 holds `Env_Hyrule_Fog_DeathMountain_00` and
`Env_Hyrule_Fog_ZoraArea_00`, which the main camera's sphere test rejects. Methods 3 and 22 are tested.

### The haze draws of Hyrule Field the zoo still lacks

Of the 164 draws of rt 42: draw 65 `Obj_Sun`'s glow; 73–179 the Zora River (107, continuous emitters); 180
`Env_DeathMountain_Cloud_MidRange_00`; 193–197 ZoraArea (5) and 217–222 DeathMountain (6), both the cull; 198–199
`Env_Cloud_DeathMountain_AdultFar_02` (4 and 10 instances). The zoo has 42. The pair's colour differs on 11% of texels,
all in rows 0..246. rt 44 is complete. rt 41 and `pass_fog_type3` change 4.9% of pixels, mean 0.0003: not the visible haze.

### The fluid fog (the Deku and Kokiri ground fog)

`pass_fluid_fog` 0x80295650 draws one `nvnCommandBufferDrawMeshTasks` (0x80295b38) into the pair. Gate: fluid +8 bits 9
and 10, 12, 6; fluid +0x88 ≠ 0; scene +0xc00 and +0xb60 set; the area record `fluid+0xa0 + k·0x220`, byte +0x1fe == 1
(k = byte +0x289c ? [+0x2898] : [+0x8c], record 0 when k ≥ 4). Before it, `pass_fluid_depth` 0x802ad020 draws a 960×540
depth (`0e5d6287`) when fog +0x19 is 1. The binds (slots 1, 5..0xc, 0x10; `128f711b`): the camera and env blocks, the
probe tables, the 512² fluid grid, the height map array (Deku 560×500×20, Kokiri 1360×1000×8), then the depths.

### The ReducePrePass and fog TYPE 3

- `pass_reduce_prepass` 0x8027a310 clears fog view +0x310 (960×540 RGBA16F) to fog +0x28 and draws method 22 (and 21's
  main pass), when group bit 22 has emitters and `[[g_84ca2bc8]+0x13ee]` bit 6 is set.
- `pass_fog_type3` 0x802a54e0 composites it into the HDR colour (blend ONE + dst·SRC_ALPHA).
- The sun's occlusion (`pass_scene_dispatch` 0x8065fa70) reads it too, so these effects also hide the sun.

## Open questions

- **env 0x658's switch** `[scene+0xe34]` bit 17: no setter found (1 in all captures).
- **wm+0xcf8 bit 0** zeroes the scatter density and the adhoc alpha (0x803daf0c). No writer found.
- **wm+0xaf8** (= wm+0xaf0 when > 0, else +0xaf4) moves the adhoc colour, FogStart to −25 and FogEnd to 600.
- **The area transition record** (wm+0xc84..+0xc94, ramp wm+0xc80): owner U (I: an area fog override).
- **The alternative sources** `f_803e57d0(wm+0x448, 7 / 9 / 0xb)`, when `f_803dfcd0(…, 6 / 8 / 0xa)` hold: not read.
- **The global record's bits 1 and 2** (S +0x210). Bit 0 is WorldParam byte +0x171, whose name is U.
- **S +0x1fc's scale**, and **`[scene+0xc60]`'s view +0x200** (882's slot 13): U.
- **ProbeReference**: [light-probes](light-probes.md) STOPGAP(probe-reference).

Capture questions: F1 the pair after `pass_fog_water` in samples other than HF; F2 the rt-to-image map of rt 40, 41, 44;
F3 Deku's palette chain (SfParam_density), or wm+0xcf8, for its 0 density.
