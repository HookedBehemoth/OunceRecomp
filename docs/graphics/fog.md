# Fog: stopgap sources, passes not drawn and open questions

The zoo writes the sky-fog env words 0x640..0x68c and their item copy (`hr/sky.cpp`), runs the composite
(TYPE 2) as the game's shader, and runs the volume fog froxel chain (879, 881, 882, 889) with its SceneContext built
word by word, the global and area records (`volume_fog_record_pack`) and noise generator 2 (`hr/palette.cpp`,
`scene_inputs.cpp`, `renderer.cpp`). The code cites the game functions.

This page keeps the sources behind the fog STOPGAP tags, the fog passes the zoo does not draw, and open questions. The
fluid simulation behind the fluid fog is in [fluid.md](fluid.md); the vfx in [vfx.md](vfx.md).

Marks: C = read in the code, the IR or the bytes; I = inferred; U = unknown. "fog" is the fog object `[scene+0xc50]`
(`gfx_volume_fog_init` 0x80b64d80); S is its SceneContext CPU copy `[fog+0x1250]`, which `volume_fog_update`
0x80491580 fills each frame.

## STOPGAP(fog-state): the summed run-time words

These SceneContext words sum over earlier frames. The zoo takes them from the sample's `[volume_fog]`, else a first
frame's values (C for the stores):

| S | Source |
|---|---|
| +0x188 (clock) | fog +0xc88 += the frame dt (`[per-core g_84eb4b20 rec]+8`) each frame while `[a1+0x3b40]` > 0 (0x804919d0..0x804919d4) |
| +0x18c (z power) | fog +0x11a8: fog +0x126c when byte +0x1268 == 1 (the WorldParam's constant; 0x80491b78); else unchanged when `[scene+0xb28]` is 0; else k = the number of the 28 words `[[scene+0xb28]+0x18]+0x6f54+0x10·i` below fog +0x1264, and k·`g_83e613d4` ≤ fog +0x1260 ? max(v − r, 0.5) : min(v + r, 1), with v the old value and r = fog +0x11a4 × dt (0x80491bac..0x80491e34) |
| +0x1ac | fog +0x11ac = last frame's +0x18c (0x80491f44) |
| +0x1c4 (frame) | fog +0xc8c, += 1 each update (0x804915e8) |
| +0x1f0..+0x1f8 (wind) | fog +0x1198..+0x11a0 += dt × `[g_84c9e870]+0x46c` × (`+0x478`, `+0x47c`, `+0x480`) (0x804919ec..0x80491a1c). The writer of the world wind is U ([fluid.md](fluid.md) "Open questions") |
| +0x1d0 / +0x1e0 layer | the height map's layer (`scene_env_procedural_update` 0x80495d68 / 0x80495d74); the player's height picks it (I) |

The `[scene+0xb28]` words (28 per frame) and the fog +0x1260 / +0x1264 / +0x11a4 writers are U.

## STOPGAP(fog-history): S +0x1c8

The history bit (0x804920e0) = (fog +0x1c < 1 and none of [S+0x200 changed (0x80491f74..0x80491fd8),
`g_84eb7648+0x490` bit 1, the camera moved > 5 between last and this frame's inverse views (0x80492098)] ? the previous
fog +0x19 byte (1 when fog +0x18 is 0; 0x804918f4..0x80491908) : 0) & (fog +0x24 >> 1) (C).

The zoo renders one fog frame from cleared volumes and writes 0 (the code's first frame). The game's word is 1 in every
capture, with a running history in set A. Reproducing it needs either several frames or the captured set A.

## STOPGAP(fog-water-sets): S +0x3b0..+0x5df

`volume_fog_update` packs five water fog param sets with `f_803b1a20` from fog +0xe30, +0xea4, +0xf18, +0xf8c and
+0x1000 (0x80492128..0x80492168) (C). `scene_env_procedural_update` writes them at 0x80498024..0x804980dc from stack
sets built at 0x804960e4.., which are not traced (U). The zoo writes zeros; it has no water volume, so no froxel reads
them.

## STOPGAP(worldparam-defaults): VolumeFogStart / EndDistance

`scene_env_wm_apply` stores fog +0x1258 (start) and +0x125c (end) from the WorldParam resource `[[wm+0x30]+0x150]`
(0x803db970 / 0x803db920), and +0x1268 / +0x126c (the constant z power). The zoo's defaults when the chain lacks a
field are 1 (start), 200 (end), false / 1 (z power). Only the Deku Tree's chain lacks End; 200 there is C by its
capture. The WorldParam constructor's defaults are not read. To close it, read the constructor of the WorldParam
resource and its field visitor.

## Textures the froxel chain binds as placeholders

| Tag | Slot | Zoo | Game |
|---|---|---|---|
| `fog-static-shadow` | 879 / 882 t1 | White2D | the static depth shadow map |
| `fog-projection` | 882 t3 | White2D | projection 1 (`ubo_projection_tex_write` 0x80426710's projection B texture) |
| `fog-height-map-tex` | 882 t4 | Black2DArray | the GameBancParam height map texture (view slot 26, user2; the 882 binder `f_80297a60`) |

The sources are known. Each needs zoo code, not RE.

## Passes the zoo does not draw, or draws in part

### The pre-pass pair: vfx DrawPass 5 and 3

The zoo clears the pair, draws the single-particle DrawPass 5 and DrawPass 3 emitters into it and composites it
(`hr/renderer.cpp`). It leaves out:

- the continuous emitters (the Zora River waterfall, 107 of HF rt 42's draws; the morning fog; `HyruleField_KokiriFog_00`)
  and the RandomType 0 emitters (`HrlField_Desert_00`): [vfx-sim.md](vfx-sim.md) "Recipe: the continuous fog emitters";
- the esets the DrawPass 5 view draws although the main camera's cull rejects them (DeathMountain and ZoraArea main),
  the clouds and the sun: [vfx.md](vfx.md) "What the zoo does not draw";
- the fluid fog between the two methods (below).

`pass_fog_water` 0x8028b110 allocates "FogPrePass AfterWater" and "FogPrePass BeforeWataer" (`dta_alloc` 0x8028b254 /
0x8028b290; BeforeWater at fog view +0) and copies both into the RT object's colour slots at fog view +0x580 and
+0x5d0. In order (C):

1. Clear both to (0, 0, 0, 1) (`pass_rt_setup` 0x8028bc1c, flags 3, 3), then `vfx_draw_by_method` 0x8028bc3c, w3 = 5
   (`sky_cloud+cubemap`).
2. The fluid fog (below), no clear (`pass_rt_setup` flags 0, 0 at 0x8028be7c).
3. `vfx_draw_by_method` 0x8028c114, w3 = 3 (`mid_fog_half`), no clear.

The vfx draw with both targets bound as c0 / c1. Which slot an emitter writes is decided by its shader (C, "Recipe:
the blend states of the fog targets" below). The depth slot (+0x790.., from the view record x25+0xcf8..) is the
half-res depth (I).

`vfx_draw_by_method` 0x8027bfe0 (x0 the fog object, w3 = the method) draws the emitters whose DrawPass equals w3. Its
gate:

- fog +0x1a == 1 (0x8027c004);
- the view's byte +0x54de has bits 0 and 1 (0x8027c014..0x8027c024);
- `[[g_84ca2bc8]+0x13ec]` has bit w3 (0x8027c044);
- `vfx_group_has_emitters([[g_84ca2bc8]+0x1030], 0 or f_8007f690(), 1 << w3)` (0x8027c06c / 0x8027c08c).

**The emitters per scene are data** (C, `ptcl.py` on `romfs/Effect/<name>.Nin_Ounce_NVN2.vsetb.byml.zs`): the
`EftLoc_*` effects in `Banc/<Scene>/<Scene>_{Child,Adult}_{Static,Dynamic}.bcett.byml.zs`, plus ELink users.

| Scene (banc file) | Effects | DrawPass 5 / 3 / 22 emitters |
|---|---|---|
| HyruleField Child Static | `EftLoc_Hyrule_Fog_DeathMountain_00` | 6 / 7 / 0 |
| | `EftLoc_Hyrule_Fog_HyruleCastle_00` | 0 / 21 / 0 |
| | `EftLoc_Hyrule_Fog_HyruleLakeArea_00` | 29 / 0 / 0 |
| | `EftLoc_Hyrule_Fog_Kokiri_00` | 6 / 1 / 0 |
| | `EftLoc_Hyrule_Fog_ZoraArea_00` | 5 / 7 / 0 |
| | `EftLoc_Hyrule_MorningFog_CameraEnvEffect_00` | 0 / 2 / 0 |
| HyruleField Child Dynamic | `EftLoc_HyruleField_KokiriFog_00` | 0 / 1 / 0 |
| KokiriForest Child Dynamic | `EftLoc_KokiriForest_MidFog_00`..`_07` | 0 / 2-3 each / 0 |
| | `EftLoc_KokiriForest_DekuArea_Fog_00`..`_02` | 0 / 4, 3, 6 / 0 |
| | `EftLoc_KokiriForest_WaterFall_DryIce_00`..`_04` | 0 / 4, 6, 2, 2, 2 / 0 |
| | `EftLoc_KokiriForest_WaterFall_DryIceGround_00`, `EftLoc_DekuTree_Fog_HideFace_00` | 0 / 0 / 1 each |
| KokiriForest Child Static | `EftLoc_KokiriForest_WaterFall_00` | 0 / 0 / 1 |
| InsideTheDekuTree Dynamic | `EftLoc_DekunoKiSama_HoleFx_00`..`_05` | 0 / 6, 4, 2, 5, 3 (01..05) / 0 |
| LostWood Child Dynamic | `EftLoc_LostForest_DryIceHint_00` / `_01` | 0 / 4 / 0; 0 / 0 / 2 |

The captures' draws (kind 3, 960×540; C for the draws, I for the method match by code keys and blocks):

- **hyrulefield_child:** rt 41, 3 draws: the ReducePrePass (DrawPass 22, the static `Env_Fog_00/01/02` from the ELink
  user `Camera`). rt 42, 164 draws: method 5 (HyruleLakeArea, DeathMountain, Kokiri, ZoraArea, the clouds; 107 are the
  Zora River eset `Env_Hyrule_Fog_ZoraRiver_00` from the model `Land_HrlField_ZoraRiverFar_A_01`'s ELink user, 1 is
  `Obj_Sun`). rt 44, 36 draws: method 3. No fluid fog.
- **kokiri_day:** rt 40, 6 draws (`Glow_Sphere_00_Fi`, `Smoke_DryIce_00_Fca`): the ReducePrePass. rt 41 the fluid
  depth, rt 43 the fluid fog. rt 44, 13 draws (`Smoke_Fog_00_Fia`): the MidFog, method 3.
- **dekutree:** rt 37 the fluid depth, rt 39 the fluid fog. No HoleFx draw at this camera.

What the vfx need (simulation, shaders, state, bindings) is in [vfx.md](vfx.md) and [vfx-sim.md](vfx-sim.md).

### Recipe: the blend states of the fog targets (C)

This recipe is the cause of three Hyrule Field defects at once: the missing haze, the clouds without shading, and the
sky that is too bright. In `verify_hf_batch15` the game's BeforeWater target has a mean alpha of 0.873; the zoo's has
1.0 in every texel, while its colour is close to the game's (mean 0.066, 0.106, 0.127 against 0.068, 0.108, 0.132).

**What the pair holds.** Colour is the fog's light, already weighted by its coverage. Alpha is the transmittance of
what lies behind: 1 after the clear, 0 behind an opaque cloud. `f_802a7380` (program `1c3387c4`, the composite the
zoo runs) uses alpha as the weight of the scene colour. In the capture, where alpha < 0.001 (44,155 texels of the
half-size target) the scene colour after the composite is the pair's colour (mean absolute difference 0.008, the
edges included), and where alpha is 1 the scene colour is kept and the composite's own fog terms are added.

**The file's state cannot produce that alpha.** `vfx_particle_renderer_res_init` builds BlendType 0 as colour
(SRC_ALPHA, 1 − SRC_ALPHA) and alpha (ONE, 1 − SRC_ALPHA) ([vfx.md](vfx.md) "Render state"). On a target cleared to
alpha 1 that equation gives a + 1·(1 − a) = 1 for every draw. The zoo binds this state, so its alpha stays 1.

**The game rebinds the blend state per draw.** The renderer instance's draw `f_81291e00` calls
`vfx_renderer_draw_setup` 0x805e5a30, which runs, in order:

1. the resource's slot +0x358, `vfx_particle_renderer_draw`: the program, then the file's blend, depth and polygon
   states (`f_802fd650`);
2. the instance's slot +0x520;
3. the system callbacks' slots +0x130 (`f_80105170`: textures, the channel mask for methods 4, 0xe, 0xf and 0x19,
   depth clamp) and +0x138;
4. the draw-path callbacks (`f_812ac580`);
5. the system callbacks' slot +0x140 (`f_812ae1e0`), which for gsys is `vfx_gsys_blend_override` 0x80038110.

`vfx_gsys_blend_override` (x4 = 1 << the emitter's DrawPass, x5 the draw context, x2 the renderer instance) acts when
the DrawPass bit is in the mask 0x80c00108 (DrawPass 3, 8, 22, 23, 31), or when it is DrawPass 5 and
`[[[x5+0x48]+0xe0]+0]` is not 0 (0x80038134..0x80038158). I: that pointer is set for the pair's draw and clear for the
env cube's DrawPass 5 draw, where `f_80105170` turns the depth clamp on instead (0x801051e0). It then binds one of
three gsys blend states with `gfx_bind_blend_state` (0x800381c0). The state is `[g_84e41668]` + the offset
`g_83f0f7e8[k]`, with k = 4 when the instance's flag 6 is set (vfunc +0x2e0 with 6), else flag 5 (vfunc +0x2e0 with
5; `f_81255240` reads the instance's flag table at +0x10, count +0x18).

`vfx_gsys_blend_states_init` 0x80880160 builds the three states. Each has three targets with the same equation
(0x808801b8: target count 3, the independent flag cleared):

| k | State | Colour (src, dst, op) | Alpha (src, dst, op) | Effect on a fog target |
|---|---|---|---|---|
| 0 | +0xef18 | SRC_ALPHA, 1 − SRC_ALPHA, ADD | ZERO, 1 − SRC_ALPHA, ADD | "over", and alpha × (1 − a): the transmittance |
| 1 | +0xef40 | SRC_ALPHA, ONE, ADD | ZERO, ONE, ADD | additive light, alpha kept |
| 4 | +0xef68 | ONE, ONE, MAX | ONE, ONE, MIN | the brightest colour, the lowest alpha |

(The info bytes are source colour, destination colour, colour op, source alpha, destination alpha, alpha op at +1..+6:
0x706 / 7, 0x106 / 1 and 0x01040101 / 0x301. `f_812c3430` and `f_812c3420` map them to NVN.)

The enable bit, the depth state, the cull mode and the channel mask stay the file's. The capture's logged colour
equation of every rt 41, rt 42 and rt 44 draw is SRC_ALPHA / 1 − SRC_ALPHA (k = 0), except draw 65 (`Obj_Sun`'s glow:
SRC_ALPHA / ONE, k = 1). Which file channel sets flags 5 and 6 is U; I: flag 5 follows BlendType 1.

**Which target a draw writes** (C, the fragment programs' outputs):

- A DrawPass 5 program (`6ede931b`, `59dfa087`, `566821d3`) writes output 0 only: BeforeWater, c0. The capture's c1 is
  still (0, 0, 0, 1) after rt 42.
- A DrawPass 3 program (`89603202`) writes (0, 0, 0, 0) to output 0 and its colour and alpha to output 1: AfterWater,
  c1. With state k = 0 the zero output leaves c0 unchanged: c0 is bit-equal before and after rt 44.
- A DrawPass 5 program writes alpha = 1 when |alpha − 1| < 1e-6, else its alpha.

**To implement.** For every vfx draw into the pair (methods 5 and 3) and into the ReducePrePass target (method 22),
bind state k for both targets in place of the file's blend equation. With k = 0 on all the zoo's present draws, the
zoo's alpha becomes the product of (1 − a) over its draws.

**What it accounts for.** The scene target's mean is (0.268, 0.357, 0.486) in the game and (0.285, 0.431, 0.658) in the
zoo. The scene colour the game's composite removes, mean of before × (1 − alpha), is (0.015, 0.059, 0.161): 87%, 79%
and 93% of the difference. Where the game's alpha is 1 (67% of the frame) the two scene targets differ by less than
0.006.

### Recipe: the eset cull does not apply to method 5 (C)

`vfx_gsys_eset_cull` 0x82bf1020 returns "draw" before any test when the view's method `[view+0xbc]` is 4, 5, 16 or 25
(0x82bf1034..0x82bf1044: method − 4 < 0x16 and bit (method − 4) of 0x201003). `vfx_draw_by_method` stores its w3 at
that offset (0x8027c27c). So the pair's method 5 draw takes every emitter set whose emitters have the DrawPass 5 bit,
with no sphere test. The method 3 and method 22 draws are tested.

This is why the game's rt 42 holds `Env_Hyrule_Fog_DeathMountain_00` and `Env_Hyrule_Fog_ZoraArea_00`, which the main
camera's sphere test rejects. To implement: skip `vfx_eset_in_view` for the method 5 list.

### The haze draws of Hyrule Field the zoo still lacks (C, `verify_hf_batch15`)

The game's rt 42 has 164 draws; the zoo has 42 of them (the seven cloud draws and 35 fog draws). The rest, in the
game's order (dn is the draw's number in its list):

| dn | Draws | Emitter set / emitter | Why the zoo lacks it |
|---|---|---|---|
| 65 | 1 | `Obj_Sun`'s glow (`Glow_Sphere_04_Fi`), state k = 1 | not created ([vfx-sim.md](vfx-sim.md)) |
| 73-179 | 107 | `Env_Hyrule_Fog_ZoraRiver_00`: 102 waterfall quads, 5 `Smoke_Fog_SingleShot` | continuous emitters |
| 180 | 1 | `Env_DeathMountain_Cloud_MidRange_00/CloudFar_00_04` (`6148d18a` / `0703a496`) | not created |
| 193-197 | 5 | `Env_Hyrule_Fog_ZoraArea_00`: `Single_SmokeR_FrontR_09`..`_11`, `FrontL_10`, `_11` (FS `539f3142`) | the cull above |
| 198-199 | 2 | `Env_Cloud_DeathMountain_AdultFar_02`: `Smoke_Thick_Top` (4 instances), `Smoke_Thick_Long` (10) (FS `518bfff0`) | not created |
| 217-222 | 6 | `Env_Hyrule_Fog_DeathMountain_00`: `Single_SmokeR_FrontR_09`..`_12`, `_15`, `FrontL_09` | the cull above |

- The pair's colour differs beyond 0.05 on 11% of the texels, all in rows 0..246 of 540. The game is brighter over
  the left hill and the left mountains. The zoo is brighter over the right mountains, where these draws lie in front of
  the HyruleLakeArea haze (I: by the draw order; the "over" of a darker layer lowers the colour beneath it).
- rt 44 (method 3): the zoo has all 36 draws.
- rt 41 (the ReducePrePass, method 22: `Env_Fog_00` / `_01` / `_02`, 3 draws) and its composite `pass_fog_type3`
  change 4.9% of the scene's pixels by more than 0.002, with a mean of 0.0003. They are not the visible haze.

### The fluid fog (the Deku / Kokiri ground fog)

`pass_fluid_fog` 0x80295650 (x0 the fluid object `[scene+0xb68]`, x1 the pass context, w2 the view) draws one
`nvnCommandBufferDrawMeshTasks` (0x80295b38), geometry mode 1, into the bound pair (C). Gate:

1. fluid +8 has bits 9 and 10 (`bics 0x600`, 0x80295658), bit 12 (0x8029568c) and bit 6 (0x802956d4);
2. fluid +0x88 != 0;
3. `[[g_84e5e258]+0x1e8]` (the scene) has +0xc00 and +0xb60 set;
4. the active area record `fluid+0xa0 + k·0x220` has byte +0x1fe == 1, with k = byte +0x289c ? [+0x2898] : [+0x8c]
   (when k < 4, else record 0) (0x802956d8..0x80295710).

Before it, `pass_fluid_depth` 0x802ad020 (from `pass_fog_water` 0x8028b20c) draws "Fluid 2dVolume New Depth" (program
`0e5d6287`) into a 960×540 depth when fog +0x19 == 1 and the fluid object is set.

Bindings (`f_802a67c0` slots 1, 5, 6, 7, 8, 9, 0xa, 0xb, 0xc, 0x10; ubo binds at 0x80295a98..0x80295b10;
`ubo_env_block_write` 0x80295c18 for the env). The capture (`128f711b`, task+mesh): u7.3 and u1.5 = 0x124cb6a00; u1.3
the camera block; u1.4 the env block; s1.0 = 0x124e70000+0x980000, s1.1, s1.2 = the ambient record, s1.3 = 0x823c0580
+0x40; c2+0x20 the 512×512 fluid grid; c2+0x28 the height map array (Deku 560×500×20, Kokiri `KokiriForest_Child`
1360×1000×8); then the half depth and the fluid depth.

The simulation, the areas and the cUBO: [fluid.md](fluid.md).

### The ReducePrePass and fog TYPE 3

- `pass_reduce_prepass` 0x8027a310 clears fog view +0x10's target (fog view +0x310, 960×540 RGBA16F) to fog +0x28
  and draws DrawPass 22 emitters (and 21's main pass). It records only when `vfx_group_has_emitters` finds group
  0x400000 (bit 22), and when `[[g_84ca2bc8]+0x13ee]` bit 6 is set (C).
- `pass_fog_type3` 0x802a54e0 composites that buffer into the HDR colour. Same gate, plus fog view +0x10 set; binds
  slot 8 = fog view +0x310; blend ONE + dst·SRC_ALPHA (C).
- M37c's sun occlusion (`pass_scene_dispatch` 0x8065fa70) reads `cReducedBuffer` = fog view +0x28, so these vfx also
  occlude the sun (C).

## Open questions

- **env 0x658's switch, `[scene+0xe34]` bit 17.** No setter found: `f_80eca420` zeroes byte +0xe36 (0x80eca878),
  `gfx_scene_ext_setup` 0x80b64718 sets bit 27. The switch is 1 in all captures; the bit's meaning is U.
- **wm+0xcf8 bit 0** zeroes the scatter density (sky P+0x8c0, B817 0x803dedb0) and the adhoc alpha (`[scene+0x9f0]`
  +0x184, 0x803daf0c..0x803daf34). No writer found (`re field 0xcf8`: only RMWs of bits 9, 10, 16..19).
- **wm+0xaf8** (= wm+0xaf0 when > 0, else wm+0xaf4; `scene_env_wm_update` 0x803ce850..0x803ce860) lerps the adhoc
  colour towards `g_83e610b8`.., FogStart towards −25 and FogEnd towards 600. Its sources are U.
- **The area transition record** at x20+0x9f0..+0xa00 (copied to wm+0xc84..+0xc94; wm+0xc80 ramps by wm+0x870 × rate,
  0x803d0f94..0x803d1038). Its owner is U (I: an area fog override).
- **The alternative adhoc sources** `f_803e57d0(wm+0x448, 7 / 9 / 0xb)` when `f_803dfcd0(…, 6 / 8 / 0xa)` hold: not
  read.
- **The global record's bits 1 and 2** (S +0x210: sp+0x81 / 0x82, zeroed at 0x803db3f8..0x803db3fc). Bit 0 is the
  WorldParam byte +0x171, whose field name is U.
- **S +0x1fc's s14** (the exposure ratio's scale) is U.
- **`[scene+0xc60]`'s view +0x200**, bound at 882's texture slot 13 (0x80297c80..0x80297cc0): the object is U.
- **ProbeReference**: [light-probes.md](light-probes.md) STOPGAP(probe-reference).

Capture questions (verification only):

- F1: the pair's two 960×540 RGBA16F images after `pass_fog_water`, for the samples other than Hyrule Field
  (`verify_hf_batch15` has them: dump items 79, 80, 82 and 83).
- F2: the rt index → image mapping of rt 40 / 41 / 44 (the drawlog lines stop before the target list).
- F3: Deku's palette chain (SfParam_density), or wm+0xcf8 in memory, for its 0 density.
