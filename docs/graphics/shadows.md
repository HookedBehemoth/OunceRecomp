# Shadows: stopgap sources, missing passes and open questions

The zoo reproduces the sun shadow: the depth prepass, the cascade splits and fit (`sun_shadow_split_update`
0x80492370, `sun_shadow_view_update` 0x80731040 and its callees), the caster flags (`model_render_state_from_render_info`
0x80451d60 through `f_8051f560`), the shadow mask `shadow_pre_pass_merge`, SSAO (`pass_ssao_chain` 0x802a0590), the
static depth shadow (fine and coarse maps, mask variation 51), and projection shadow B. The code in
`hr/shadows.{h,cpp}`, `renderer.cpp`, `model.cpp`, `map.cpp` and `zoo/main.cpp` cites the game functions. The
captured cascade matrices are in [`tools/dump/block_layouts.json`](../../tools/dump/block_layouts.json) `sun_shadow`.

This page keeps the sources behind the shadow STOPGAP tags, the shadow passes the zoo does not draw, and open
questions.

Marks: C = read in the code or the bytes; I = inferred; G = guess; U = unknown.

## STOPGAP(shadow-mode): when the sun shadow is drawn

`pass_opaque_xlu` 0x80a47660 calls `pass_sun_shadow` 0x80668fc0 at one of three points, picked by
`[[x21+0x168]+0x1e98]` bit 0 and `+0x1eb8` (C):

| Mode | Condition | Call site |
|---|---|---|
| 0 | bit 0 clear and +0x1eb8 == 0 | 0x80a47864, early |
| 1 | bit 0 set, or +0x1eb8 == 1 | 0x80a47af8 and 0x80a489d4 |
| 2 | bit 0 clear and +0x1eb8 == 2 | 0x80a47cec, after the prepass |

The mode is when, not whether: every mode calls `pass_sun_shadow`, which applies its own gate ("Whether the cascades are drawn").
+0x1eb8 == 2 agrees with ModelSceneConfigParam Main's `DepthShadowDrawTiming` 2 (I). The zoo takes mode 2. The writers of
+0x1e98 bit 0 and +0x1eb8 are not read.

## Whether the cascades are drawn

`pass_sun_shadow` (0x8066900c..0x80669044) and `sun_shadow_view_update` 0x80731040 (0x80731068..0x8073108c) draw and
fit the cascades only when all of these hold (C), with `mod` the ModelScene's shadow module (ModelScene +0xae0):

- `[mod+8]` +0xa40 == 1, +0x4e0 == 1, and +0x19f8 bit 0 clear. `[mod+8]` holds 0x20-byte parameter nodes
  (`gfx_param_nodes_ctor` 0x80723ef0 clears all three). The writers of +0xa40 and +0x19f8 are not traced (U).
  +0x4e0 is written by `scene_rendering_mode_apply` 0x80ea2840 at 0x80ea2918, through `[L+0x168]` (L = the Main
  ModelScene). That `[mod+8]` is `[L+0x168]` is I (the offsets fit; the store of L+0xae8 is not found). See "The
  rendering mode" below.
- The view's bit in `[mod+0x360]` is set (cleared by the constructor `f_80cf9810`; its writer is U).

Without the cascades the mask merge is `shadow_pre_pass_merge` variation 36 (SSAO 2, DYNAMIC_DEPTH_SHADOW 0; VS
`bdf04fe642c233dc`, FS `a6ca4fba6181d394`, the drawlog's program `dba8de00`). It reads only c3 and, at c2 + 0x20 + 8L,
the linear depth (L 0), the half one (1) and SSAO (2), so G stays 1 (C: verify_seed_dekutree, mask G 1 everywhere).

ModelSceneConfigParam, ModelSceneShadowParam, the DirectionalLightParam files and SceneShadowSetting are the same for
the Deku Tree and the scenes with cascades. Only the Deku Tree's capture lacks them. The file that differs is the stage's
GameBancParam field RenderingMode (see "The rendering mode").

### The rendering mode

`scene_rendering_mode_apply` 0x80ea2840 (C) runs when bit 1 of b`[scene+0xe20]` is set. It reads the mode
m = b`[[g_84c9e740]+0x2e5]` (the graphics system `[g_84e5e258]`) and sets:

| m | `sun_shadow_quality_reset`(`[scene+0xb30]`, class, 1) | b`[[L+0x168]+0x4e0]` | `[scene+0xdc8]` |
|---|---|---|---|
| 1 | 1 | 0 | 0.0 |
| 6 | 1 | 0 | 1.0 |
| 5 | 2 | 1 | 1.0 |
| 4 | 2 | 0 | 1.0 |
| other | 0 | 1 | 1.0 |

It also sets b`[scene+0x1555]` = (m == 1), then calls `scene_banc_shadow_setting_apply`(scene).

Where m comes from:

- C: `gfx_system_update` 0x831dff00 copies the request byte +0x2e4 into +0x2e5 when it is not 0xff.
- C: `wm_env_scene_apply` 0x803edad8 stores the request byte (under the mutex gfx+0x2c0) from the WorldMgr env's
  virtual +0x180, on the first apply after a WorldParam is selected. The same block applies the env set (virtual +0x178).
- C: the stage's GameBancParam enum field RenderingMode (`game_banc_param_visit` 0x8083b770, at 0x8083bb50, next to
  EnvSetName) is parsed by `gamebancparam_rendering_mode_parse` 0x80f5d470: the murmur3 hash of the name is searched in
  the seven hashes at 0x83f38bb0, and the stored value is its index. Index 0 = `MainField` (1713552710), 1 = `Dungeon`
  (121762225), 2 = `Viewer` (926102983); 3..6 are hashes with no name found (2427079393, 3117357888, 336774075,
  1313265412).
- Files: InsideTheDekuTree and DodongoCavern hold `Dungeon` (mode 1: no cascades, 0x4cc = 0); HyruleField_Child,
  KokiriForest_Child, KakarikoVillage_Child and SageRoom hold `MainField` (mode 0: cascades, 0x4cc = 1).
  HyruleField_Adult inherits through `$parent`. hr already reads the field (hr/map).
- I: that the WorldMgr env's virtual +0x180 returns this index. The Deku Tree capture matches mode 1 (no cascades,
  0x4cc = 0, the sky's ground alpha 1). The wm env object's class and vtable are not found (U), so the body of
  +0x180 is not read.
- The WorldParam's own WorldType (the same names; `f_80f5b5a0`: 0 None, 1 MainField, 2 Dungeon) is a different
  enum. It is not the mode: it would give the Deku Tree 2, a mode with cascades.
- The other stores at +0x2e4 write other objects (I: none of these functions loads `g_84e5e258`). `f_80310080`
  0x80310280 is a camera parameter object (it clamps an angle at +0x2d4 to 360). `f_80677670` 0x80677bd8 copies
  a job's frame state. `f_80e2fda0`, `f_80b4a840`, `f_82eac5c0`, `f_82eac610`, `f_82fbd9e0` and `f_82fbf540` are
  not read (U), but they are not on the graphics system.

- The zoo takes the mode from the stage's GameBancParam RenderingMode index (STOPGAP(rendering-mode-links) below). In
  the game, take b`[gfx+0x2e5]` at the seam. Still open: the writers of +0xa40, +0x19f8 and `[mod+0x360]`.

### STOPGAP(rendering-mode-links): the zoo's gate and 0x4cc

The zoo takes m from the stage's GameBancParam RenderingMode (`hr/map.cpp`; index 0 MainField, 1 Dungeon, 2 Viewer):
the cascades are drawn unless m is 1, 4 or 6, and env 0x4cc = min(1, (m == 1) ? 0 : 1). Two links are I:

- The env object's vfunc +0x180 returns this index into the mode byte b`[[g_84c9e740]+0x2e5]`.
- `[mod+8]` is `[L+0x168]`.

The other gate bytes (+0xa40, +0x19f8 bit 0, the view bit in `[mod+0x360]`) are taken as set. All four captures agree.

## STOPGAP(shadow-env-words): env 0x410..0x42c and 0x700..0x70c

`scene_env_procedural_update` 0x80494700 writes these each frame into the procedural struct (env = the listing's `x28`
offset + 0x1f0). The values come from
`System/GameGraphics/ModelSceneEnvParam/Default.game__gfx__ModelSceneEnvParam.bgyml` in
`Pack/Bootup.Nin_Ounce_NVN2.pack.zs` (the only file of that type). Its field visitor `f_831c5fc0` pairs each name with
its getter (`[[env+0xd28]+0x150]` + offset, with a `$parent` fallback). C unless marked:

| env | Value | Captured |
|---|---|---|
| 0x410, 0x414, 0x418 | the view's cascade margins `[view+0x378][0..2]`, from the shadow quality object +0x30 / +0x44 / +0x58 (`sun_shadow_quality_reset` 0x80ea27b0) | 1, 1, 1 |
| 0x41c | not written here (I: the item's initial value) | 1 |
| 0x420 | 1 / v, v = max(DynamicDepthShadowFadeOutDist + q[0xb0] − q[0xb4], 1); q = the quality object `[env+0xb30]`, +0xb0 = +0xb4 = 160 | v = 80 |
| 0x424 | (q[0xb0] − v) / v | 1 |
| 0x428 | ShadowOffsetViewZScale × `[env+0xe68]` | 0.4 × 1 |
| 0x42c | ShadowOffsetSkinScale | 0 |
| 0x430..0x43c | LocalShadowOffsetLightV, LocalShadowOffsetLight, LocalShadowOffsetPowNL, LocalShadowOffsetDepthNrmWeight | 0.001, 0.0005, 2, 0 |
| 0x700..0x70c | ShadowOffsetLightV, ShadowOffsetLight, ShadowOffsetPowNL, ShadowOffsetDepthNrmWeight | 0.01, 0.005, 3, 1 |

DynamicDepthShadowFadeOutDist and ShadowOffsetSkinScale are not in Default.bgyml, so they take the class defaults. The
ModelSceneEnvParam constructor is not read; 80 and 0 are I from the captures. To replace the stopgap: read the file's
fields through the visitor, and the constructor for the defaults.

## Env 0x4cc

env 0x4cc = min(`[env+0xdc4]`, `[env+0xdc8]`), written by `scene_env_procedural_update` (C). It is not a shadow weight:
the Model FS uses it only in the caustics term, `caustics × (1 + (lit − 1) × env[0x4cc])`.

- `[env+0xdc4]` is palette value 0x39, stored by `scene_env_wm_apply` at 0x803dd0f8 next to 0x37 CausticsIntensity
  (env+0xe78) and 0x38 CausticsReflectionIntensity (env+0xe7c). By the visitor's field order it is
  CausticsShadowAffectedRatio (I). No sample's palette sets it, so it takes the class default (1 by the captures).
- `[env+0xdc8]` is written by `scene_rendering_mode_apply` 0x80ea2840 at 0x80ea291c (C): 0 in rendering mode 1,
  else 1 (see "The rendering mode" above). `f_803b3530` and `wm_mgr_update` 0x803ecde0 read it, as the middle word of
  a 12-byte triple at +0xdc4 that they copy into the world manager's input.
- Captured 1 everywhere except the Deku Tree (0, with CausticsIntensity 130). The same mode (1: the Deku Tree's
  RenderingMode `Dungeon`) also turns the cascades off through +0x4e0 (C, except the wm env's virtual +0x180: I).
- The zoo: min(1, (mode == 1) ? 0 : 1) from the stage's RenderingMode (`zoo/main.cpp`), STOPGAP(rendering-mode-links).

## STOPGAP(shadow-focus): the cascade focus distance

`sun_shadow_split_update` reads the focus from the per-view entry +0 of the shadow quality object `[scene+0xb30]`
(default 10). The zoo takes the camera's look-at distance, or 3.5 for the Sage Room capture camera. The game's focus is
a depth measured on the GPU, then smoothed. In verify_hyrulefield_child the game's focus is 3.84035, and the look-at
distance is 3.8301.

Implemented for samples: the smoothed focus is history state, so a sample carries it as a captured state input
(`[camera] shadow_focus`, c3 +0x3a0 − 6). The look-at rule remains for the scenes without a capture.

### Recipe: the focus distance

C unless marked. Each step names the code it comes from.

1. **The GPU measurement.** `agl::utl::DepthBufferEx` (the occlusion depth grid, `pass_occlusion_grid_gather`) writes
   a 0x5b40-byte result buffer B. `depth_grid_slots_create` 0x80c5ab08 creates B at DBX+0x2b20.
   - `f_80652a80` (vtable 0x84c2ad18) maps B when DBX byte +8 has bit 7 set. With n = B+0x58f0 and f = B+0x58f4, it
     stores these values, each n + (f − n) · d:
     - the grid points into [DBX+0x2f28] (0xc each);
     - the centre triple into DBX+0x2f30..+0x2f38, from B+0x58d0..+0x58d8;
     - B+0x58e0 words into DBX+0x2f3c.., from B+0x5b30.. (0x80652c0c).
   - The program that writes B+0x5b30 is not read (U). B's d values look like normalised depths, and (n, f) like the
     camera range (I).
2. **The per-view record.** `f_831e3140`, a callback through 0x84ca9cb8, runs with a1 = {DBX, view, camera}. It writes
   R = `[[scene+0xb28]+0x18] + view · 0x7408`:
   - R+0x73f8 = DBX+0x2f3c (0x831e3278);
   - the 10-sample ring R+0x7394.. of the centre value DBX+0x2f30 (0x831e3188).

   Then `f_80706470` copies the 0x6c bytes R+0x7394.. to R+0x7228.., so R+0x728c = R+0x73f8 (0x807064dc).
3. **The target.** `scene_resolution_update` 0x831f3864..0x831f388c takes t = R+0x728c, or s8 when t is NaN (I: s8 = 1,
   0x831f3600). It stores t into entry +8 of D = `[scene+0xb78]` (0x28 bytes per view at `[D+0x10]`, count D+8).
4. **The smoothing.** `f_8035d270(step, D, view, camera)` 0x8035d2ac..0x8035d2f0 is called with step = `[[g_84c9e890]]`
   +0x10:
   - e+0xc += (1 − (1 − D+0x18)^step) · (e+8 − e+0xc).
   - Then e+0 = e+0xc when byte D+0x20 == 1, or e+0 = e+4 when it is 0. Any other value leaves e+0 unchanged.
   - It also stores eye − e+0 · z and eye − e+4 · z into e+0x10 / e+0x1c, with z the camera's inverse-view z column.
5. **The copy.** `scene_env_procedural_update` 0x804987ec..0x80498818 copies e+0 into the quality entry +0, then
   calls `sun_shadow_split_update`.

Open (U):
- the program that writes B+0x5b30 and how it chooses its sample (I: the screen centre);
- D+0x18 (the rate), D+0x20 (the mode) and e+4, and their writers;
- the frame step `[[g_84c9e890]]+0x10`.

With the mode set to 1 and a steady camera, e+0 converges to the measured depth. A guestlog read of
`[[[84c9e740]]+1e8]+b78` (then +0x10, +0x18, +0x20) would give the mode and the rate in one run.

## STOPGAP(static-shadow-gate): whether the static depth shadow runs

The Model FS's sun-mask fade-out and bake fade-in words (env 0x3e0..0x3ec) and the static depth shadow run when
`[env+0xfa8+0x22d] == 1` and `([env+0xe35] & 0x60) == 0` (C). Neither writer was found: the byte has no direct store;
the struct at env+0xfa8 is filled by copy.

- The zoo uses `Banc/GameBancParam/<banc>.game__banc__GameBancParam.bgyml` `SceneShadowSetting.IsEnableStaticDepthShadow`
  (follow `$parent`). It matches all six captures: KokiriForest_Child and KakarikoVillage_Child true; SageRoom false;
  HyruleField_Child, HyruleField_Adult and InsideTheDekuTree not set (I for the link, C for the data).
- agl `ShadowPrePassParam.IsUseStaticDepthShadow` does not decide it: KokiriForest's file says false, MainField's
  true, the opposite of the captures.
- The words when set: 0x3e0, 0x3e8 = max(BakeShadowStartDist, 0) (10); 0x3e4, 0x3ec = max(StaticDepthShadowEndDist,
  1e-7) (20). When clear: 0 and 1e-7 (`g_83e61094`).
- The only runtime writer is `scene_env_procedural_update` 0x804984bc..0x80498524 (the clear branch at 0x80498b44
  joins it at 0x8049850c). It runs per view item, and the gate does not depend on the view, so every view's
  struct gets the same four words. The struct's initialiser `f_80dd8840` (0x80dd8974) leaves (0, 0.001, 0, 0.001).
  `ubo_env_block_write` copies the struct into the block at the block's first bind of the frame; nothing writes
  the four words into the block itself (C: image scan for stores at the env, struct and item offsets).
- The actor-side switch is settings `[[g_84c9e740]+0x1e8]+0xe30` bits 0 / 1, which clear the dynamic caster bits
  (0x80514944..0x80514b04). Its writer is U (I: the static depth shadow's).
- To close it: find the copy that fills env+0xfa8 and the path from the GameBancParam flag to it.

## STOPGAP(static-bias): the coarse static map's bias

The game's coarse map (#3655, 4096² D32F) is the fine map's centre plus a positive bias that grows with the depth slope
s per 4096 texel, about 0.09·√s (C: Kokiri texdump):

| Slope s | Bias |
|---|---|
| below 1e-5 | 8e-5 |
| 5e-5 | 5.2e-4 |
| 3e-4 | 1.7e-3 |
| 3e-3 | 4.9e-3 |

It is not a plain polygon offset. How the game makes it is not read (G: one of the computes that bind #3655,
`592079442d7129da` or `6214a97bec4cc0bf`; or `StaticDepthShadowGaussianNum`). The map holds unclamped negative values
(down to −0.066) where casters lie above the box, so no depth clamp (C).

Related words: env 0x3f0..0x3fc are `[sobj+0xb88]` / 12288, `[sobj+0xba4]` and `[sobj+0xba8]`, with sobj =
`[env+0xba8]` (C for the reads, U for the sobj writers; captured 1/8192, 0, 0.5).

## STOPGAP(static-fade-words): env 0x404 − 0x400 and 0x3cc

`zoo/main.cpp` writes the capture's values (C for the reads):

| Word | Value | Source | Writer |
|---|---|---|---|
| env 0x404 − 0x400 | 5 | `[sobj+0xc24]` | U |
| env 0x3cc (X) | 25 | `[[scene+0xcf8]+0x528]` (I: the SSAO detect's max view Z, AoFar) | U |

`scene_env_procedural_update` writes both words at 0x80498364..0x804983a4 (C):

- The only condition is that the SSAO object `[x22+0xcf8]` exists. The static depth shadow does not gate the
  write, so the words hold in Hyrule Field too (captured 22.5 and 25).
- env 0x3c8 = max(X − SsaoDistDampWidth, 0). SsaoDistDampWidth is the float that `f_804998b0` returns
  (ModelSceneEnvParam +0x180, with the `$parent` fallback): 2.5 in `Default.bgyml`.
- env 0x3cc = max(X, 0.01) (`g_83e60aac`).

X is the `ao_far` parameter of the `aglssao` env object. Its constructor `f_80cfd9c0` sets the default 200
(0x80cfdb84, stored at 0x80cfdbf4). No pack member holds the name or its CRC32 (`0x74d17f50`), so the store of 25 is
code or a file outside the packs (U). To close the entry, find the stores to `sobj+0xc24` and that store.

## STOPGAP(shadow-sampler): the system shadow samplers

The zoo reads the system shadow textures through its default sampler, whose compare twin compares ALWAYS. The game's
samplers (C, the drawlogs):

| Slot | Game sampler |
|---|---|
| `gsys_depth_shadow_cascade` (and the mask's c2+0x30) | lin-mip-lin, border / border / edge, compare LEQUAL, border colour 1 |
| `gsys_static_depth_shadow` | lin-mip-lin, border / border / edge, border 1; a D16 with LEQUAL compare in 3 Kokiri draws |
| the mask's fine static map (c2+0x38) | sampler 421: compare LEQUAL, white border |
| the mask's coarse static map (c2+0x40) | sampler 399: linear, no compare, white border |

The view's texture objects carry the sampler (+0xf2 sampler id, +0xc0..+0xe6 its parameters); not decoded.

## The shadow mask's view swizzle

The draws read the shadow mask (system slot `gsys_shadow_prepass`) through a texture view with the swizzle
(G, A, B, R): a sample's x is the mask's G, y its A, z its B and w its R (C: all 785 bindings of the mask at p1500 of
`verify_hf_probe_P1`, drawlog "swizzle 2345 view swizzle 3542", NVN's 2..5 = R..A). The texture object applies it in
`sysbind_system` 0x801043ac and `f_80106f40` 0x801075a0: when +0xf0 bit 1 is set, `nvnTextureViewSetSwizzle` takes
the object's bytes +0xe8..+0xeb, then `desc_reregister` writes the descriptor. `pass_shadow_prepass` writes the bytes
from four `aglshpp` parameters (see "Recipe: the texture object's view swizzle"). hr reads the four from the env set's
`ShadowPrePassParam` (`hr::load_shadow_prepass_param`) and makes the mask and `mask_id_`'s swizzle from them. Every
env set's file sets `IsUseDecalAo`, so every map takes RGBA8 with (G, A, B, R). The in-game host does not hand the
value over yet: STOPGAP(shadow-prepass-host).

**How it was found (C, the shader value probe on the curb FS `bb11f9d6749332bf`).** At the stone pixel (1704, 846)
the game's scene colour was 0.046 and the zoo's 0.388. Probing the sun factor's operands in both:

| Value | IR | Game | Zoo |
|---|---|---|---|
| −d | %3711 | 5.125 | 5.145 |
| f_a | %3841 | 1.000 | 0.9995 |
| the f_b arm, 1 − sat(X × (1 − f_a) − f_b × S), X = 1 − sample.y | %3872 | 1.000 | 0.9995 |
| 1 − max(0, 1 − sample.x) | %4172 | 0.000 | 0.897 |
| min of the two arms, 1 | %4242 | 0.000 | 0.897 |
| the cloud term 1 − %4099 | %4111 | 0.984 | 0.994 |
| the shadow factor %4311 | %4311 | 0.000 | 0.893 |

The mask's texels agree (game dump 067 and the zoo's `shadow_mask.bin`: R 0.898, G 0 at the stone). The game's
sample.x is 0 (the mask's G); the zoo's is 0.898 (its R). Over the 0..10 m pixels with G < 0.5, the arm's mean is 0.19
in the game and 0.97 in the zoo. With the swizzle, the stone reads 0.032 (game 0.046) and its neighbour (1668, 846)
0.497 (game 0.500); the whole frame's mean |zoo − game| drops from 0.0336 to 0.0311.

## Recipe: the texture object's view swizzle (the shadow mask's format and swizzle)

hr computes the mask's format and swizzle from four `aglshpp` parameters this way (`TargetDesc::shadow_prepass_full`).

**The mechanism (C).** A texture object (the type `sysbind_system` binds) carries a swizzle in bytes +0xe8..+0xeb
(NVN's enum: 0 ZERO, 1 ONE, 2..5 R..A), a "swizzle set" flag in +0xf0 bit 1, and a dirty flag in +0xec bit 0. Every
binder of a texture object (`sysbind_system`, which inlines the step 27 times, and `sysbind_slot_texture` 0x80106f40)
applies the swizzle when the dirty flag is set, then clears the dirty flag:

1. If +0xf0 bit 1 is set: `nvnTextureViewSetDefaults`, then `nvnTextureViewSetSwizzle(+0xe8, +0xe9, +0xea, +0xeb)`, then
   `desc_reregister(td, view, 0)`, and +0xf0 |= 0x20 (0x8010437c..0x801043ec).
2. Else, if +0xf0 bit 5 is set: `desc_reregister(td, 0, 0)` drops the view, and bit 5 is cleared (0x801043d0).

`sysbind_slot_texture(binder, slot, locations, stage mask)` takes the object from the view's system table:
`[[binder+0xe0]+8 + 8·slot + 0x20]` (0x80106f64..0x80106f84). `sysbind_system` binds slot 5
(`gsys_shadow_prepass`) with it at location 0x1b of every stage (0x80102538..0x80102548). The slot index is the
position in the name table at 0x84c274d0 (0 `gsys_depth_shadow` ... 5 `gsys_shadow_prepass` ... 26 `gsys_user2`).

**The shadow mask (C).** `pass_shadow_prepass` 0x8065e180 makes the mask's target
"shadow_prepass_light_buffer" once per view and writes the swizzle. M is the `aglshpp` object (`agl_shpp_params_ctor`
0x80cfaed0); V is its per-view record `[M+0x1c8] + 0x14d0·view`.

1. `full` = `is_useStaticDepthShadow` (byte M+0x308) | `is_useDecalAo` (M+0x348) | `is_useDepth2Normal` (M+0x448) |
   `is_usePreCombSsao` (M+0x568), bit 0 of each (0x8065e1ec..0x8065e218). The ctor sets all four to 0.
2. The target's agl format is 0x1e if `full`, else 10. Through the table at 0x83f4848c, these are NVN 0x25 (RGBA8) and
   0x0d (RG8). The size is the scaled view size (`pass_shadow_prepass_light` 0x8065dca0: [V+0xfc0] × the view's
   width and height). There is 1 level, and the layer count is 2 when M+0x4e8 is set, else 1.
3. The target's texture object is copied twice: to V+0x1f0, with the identity swizzle it came with, and to V+0xe50.
   The second copy gets the swizzle (0x8065e794..0x8065e7cc):

   | `full` | +0xe8 | +0xe9 | +0xea | +0xeb | Swizzle |
   |---|---|---|---|---|---|
   | 1 | 3 | 5 | 4 | 2 | (G, A, B, R) |
   | 0 | 3 | 1 | 1 | 2 | (G, 1, 1, R) |

   Then +0xf0 |= 2 and +0xec |= 1.
4. `pass_scene_pipeline` stores V+0xe50 into the system table's slot 5 (+0x48) at 0x80662760, after the prepass
   (0x8066221c..0x80662274, gated by `[x21+0xe37]` bit 3). It also passes V+0xe50 to a later call at 0x80662bb8.

The mask's draws therefore render into the identity view (V+0x1f0), and every reader of `gsys_shadow_prepass` samples
the swizzled one. The captures' RGBA8 mask with (G, A, B, R) means `full` was 1 in those scenes (I: at least one of the
four parameters is on there). The prepass re-runs only when its key changes: [M+0x268], V+0xf50 with M+0x1d0 bit 0,
[M+0x288] and M+0x4e8 (0x8065dce8..0x8065dd40). The four parameters are not in the key, so a change to them alone keeps
the old target (C).

`pass_shadow_prepass_temp` 0x8065ddf0 picks the same format for its "_temp" / "_half" targets from the same four
bytes. It writes no swizzle bytes, so those targets keep the identity swizzle (C for the stores; I that its texture
object copies, `f_809e8270`, leave the bytes at identity).

**Other writers of the swizzle bytes (C, from a scan for `orr #2` stores next to the four bytes).** None of these feed a
scene system slot that hr binds:

| Writer | Object | Swizzle |
|---|---|---|
| `texdata_swizzle_broadcast` 0x809e62e0 (td, n) | the noise and fluid textures' object at holder +0xf8; n from holder +0x1f0 (set by `texdata_holder_set_broadcast` 0x809e62b0, called by `fluid_init`) | n 0: the flag is cleared; 1..4: (R,R,R,R), (G,G,G,G), (B,B,B,B), (A,A,A,A) |
| the `MultiFilter*` outputs: Blur 0x809ebc70, ColorCorrection 0x809ec0e0, Reduce 0x835a0a30, Expand 0x835a0ea0, ColorDrift 0x835a1520, Trimming 0x835a17d0, HDRCompose 0x835a1ae0 | the filter's object at +0x18 | (R, G, B, [filter+0x280]) |
| `f_8093aea0` (called by `pass_pause_texture`) | the object at +0x5f0 | (R, G, B, [+0x858]) |
| `f_80bd0b80` | the object at +0x300 | (R, G, B, 1) when [x21+0x3c] is 0; (R, G, B, A) when it is 1; otherwise unchanged |

The only other code that sets +0xf0 bit 1 is `f_809f2c40`, and it clears it: a per-core copy with the identity bytes
0x05040302.

**File textures go through a separate path (C).** `texdata_init_nvn_texture` 0x807987d0 builds an nn::gfx texture view
info. The default (R, G, B, A) comes from `f_807988f0`; the code then stores the word at td+0x58 into its channel
mapping (0x80798860..0x80798864), which is I: the BNTX's channel sources. `gfx_texture_view_initialize` and
`desc_register_texture` then bake that mapping into the descriptor. The +0xe8 bytes are not involved. hr already does
this (`TexStore`; state-audit row "Swizzle, file textures").

**`gsys_user2`'s (R, R, R, 1).** Slot 26 is the scene height map, a file texture (`HyruleField_Child.bntx`, R16_UNORM):
`view_system_slots_env_write` 0x8035054c binds `[scene+0xbe0]`+0x10, which `texture_object_assign` fills from the
BNTX ([blocks-environment.md](blocks-environment.md#recipe-slot-26-gsys_user2-is-the-scene-height-map-c)) (C). So the
swizzle is the file texture's channel sources through `texdata_init_nvn_texture` (I: a one-channel BNTX carries
(R, R, R, 1)), not a +0xe8 swizzle. hr's file-texture path already applies it.

## Recipe: the depth bias (polygon offset)

NVN's `SetPolygonOffsetClamp(factor, units, clamp)` takes the slope factor first. In state-audit's tuple
(constant, clamp, slope), constant = units and slope = factor. Every model draw takes its bias from a 0x10-byte
polygon block at draw context +0x148 (factor), +0x14c (units), +0x150 (clamp, always 0) and +0x15d bit 0 (enable:
`SetPolygonOffsetEnables` 7, else 0). `f_834a57d0` and the recorder's copies apply it (C).

### Per-view table (main passes and sun cascades)

`render_job_record` 0x80084de0 starts each job with the block zeroed and enable 0 (0x80085728..0x80085730) and the
mode cache ctx+0x58 at 0 (C). Per draw (0x80086130..0x80086194, C):

1. Mode m:
   - pass kind ctx+0x39 = 8 (depth shadow): m = 4 + ctx+0x64 (the cascade, from job +0x38);
   - else m = 1 when (draw flags & 6) = 0, else 2; draw flags bit 3 makes m = 3.
2. When m differs from the cache: units = `[X + 0x4c8 + 8m]`, factor = `[X + 0x4cc + 8m]`, clamp 0, with
   X = ctx+0x18 (the view's 0x5548-byte entry).
3. Enable = bit 2 of (ctx+0x59 | ctx+0x3a): the draw's flags or the job's (0x80085f80..0x80085fa8, 0x80086ba4).

The table is filled per frame by `view_bias_table_update` 0x807ce270 (from `job_calc_runner`) into each view entry
(`[scene+0x138]`, stride 0x5548) whose halfword +0x54dc bit 0 is set, from P = `[scene+0x168]` (C):

| m | Pass | units | factor | P ctor default (`gfx_param_nodes_ctor` 0x80723ef0) |
|---|---|---|---|---|
| 1 | opaque | P+0x1008 | P+0x1028 | −1, −1 |
| 2 | translucent | P+0x1048 | P+0x1068 | — |
| 3 | flags bit 3 | P+0x1088 | P+0x10a8 | — |
| 4..7 | depth shadow, cascades 0..3 | P+0x1c38 | P+0x1c58 | 0.2, 2.7 |

`scene_env_procedural_update` 0x80495300 rewrites modes 1..3 of one view with a per-frame term subtracted (C; the
term is not read). P is a tree of 0x20-byte parameter nodes (vtable, name hash, link, value at +0x18) whose names are
hashed inline, so its node names are not recovered (U).

**Cascade 0's (6, 7) is a code constant (C).** `scene_env_procedural_update` (mode 2, x24 = scene, x25 = the view)
stores the 64-bit word 0x40e0000040c00000 at view+0x4e8 (0x80495a2c..0x80495a50): units 6.0 at +0x4e8 and factor 7.0
at +0x4ec, which is m = 4 only, so cascade 0 only. It does this when b`[scene+0x190c]` & 3 is non-zero
(0x804953c8..0x804953d0). In the same branch it sets view w+0x5d0 = (w & ~0x10) | 0x180 and calls `f_8007b3c0`(view,
0, 0, 0, 0, `g_84c9dee0`, `g_84ca9d50`) (not read, U). No file parameter is involved.

The flag (C unless marked):

- bit 0 of b`[scene+0x190c]` is set by `env_static_shadow_update` 0x8049a790 (an env update with 0 direct callers, 0x8049acc4..0x8049acd0)
  on the path where b`[env+0x11a6]` = 1 (0x8049a94c..0x8049a954). The same function writes b`[[scene+0xd08]+0x308]`
  (0x8049a924; I: M+0x308, `is_useStaticDepthShadow`) and, when the flag is already set, skips its static depth shadow request
  (0x8049abc4..0x8049abd0).
- b`[env+0x11a6]` = 1 is written by `seq_update_static_depth_shadow` 0x8330c570, a virtual of the sequence command
  whose name function returns "SeqOneShotUpdateStaticDepthShadow" (vtable around 0x84be29a0, slot at 0x84be2ad8). It
  also sets env b+0xe42 = 1. env = `[[g_84c9e740]]+0x1e8`.
- `cull_view_setup` (0x807cda78) and `f_80553cd0` (0x80553dcc) test the same two bits when `[[scene+0xae8]+0x520]` = 1.
- Bit 1's writer was not found; `f_8087c1d0` and `f_82e90950` store 0 to +0x190c of their objects (that these are
  the scene is U).

So while the static depth shadow is updating, cascade 0 draws with (factor 7, units 6, clamp 0) and the other three
read P+0x1c38 / +0x1c58, which the run read as 0 / 0. When the flag is clear, all four read P. I: the run's frame had
the flag set, and `scene_env_procedural_update` runs after `view_bias_table_update` in that frame (the order of the two
was not read). **Run request:** log b`[scene+0x190c]` and b`[env+0x11a6]` per frame with the view's +0x4e8 / +0x4ec,
and check whether the 6 / 7 stays after the static map is done.

The same names exist as file parameters: `gsys::ModelSceneConfigParam` (`config_render_visit_params` 0x835867c0)
has OpaPolygonOffset / Scale (+0x510 / +0x514), XluPolygonOffset / Scale (+0x570 / +0x574), RevPolygonOffset (+0x524)
and DepthShadowPolygonOffset / Scale (+0x3d8 / +0x3dc); GameBancParam SceneShadowSetting has IsOverwritePolygonOffset
(+0x73), PolygonOffsetOffset / Scale (+0x58 / +0x5c) and the Terrain variants (+0x74, +0x64, +0x68)
(`scene_shadow_setting_parse` 0x831cdf50). Offset maps to units and Scale to factor (I). How they reach P is not
traced (U).

### Local depth shadows (the mask's 2432² and 1024² maps)

`pass_local_shadow` 0x80255be0 sets the view table's m = 1 slot per light before `pass_local_shadow_depth`
(0x80256500..0x80256548, C): the pair at `LDS+0xb4c` (factor, units), or the light's +0x7b0 pair when light +0x5f8
bit 8 is set. The wind test runs after either choice (0x8025a7f0): with the wind state on and light +0x5f8 bit 17,
the pair at `LDS+0xad8` replaces both. It hands its draws the delegate `draw_bias_per_shape` 0x831e5d50 (this = LDS), which `draw_state_polygon`
0x8008b3e0 inlines (C):

- the draw's shape entry `[[[item+8]+0x78]+0x18]` + 12·h[item+0x1a] has halfword +8 bit 7 set: factor `LDS+0xb54`,
  units `LDS+0xb58`;
- else: factor / units from the view table's m = 1 slot (+0x4d4 / +0x4d0), that is the pair above.

`local_depth_shadow_ctor` 0x80d05a10 writes the constants (C): +0xb4c = 7, +0xb50 = 0.2, +0xb54 = 5, +0xb58 = 100000.
No other store to these offsets was found. So 19 draws get (0.2, 0, 7) and the flagged one (100000, 0, 5), as
captured. The light's +0x7b0 override is `LocalDepthShadowParam` (`game::component`, ctor 0x80dcd3d0): its
`IsOverwritePolygonOffset` and its `PolygonOffset` member (pointer at +0x38, a `game::gfx::PolygonOffset`, ctor
0x80d37700: Offset +0x38 = 3, Scale +0x3c = 0.2) (C for the reflection; the copy into +0x7b0 is not traced, U).

## The Kokiri tunnel: a near Bakeable wall without a shadow

In sample_kokiri_day the tunnel's left wall (LostWoodGate_A_01, Bakeable) is too bright. Measured left-wall mean
(1280×720, x 0..330, y 0..480):

| Run | Mean |
|---|---|
| The game | 8.9 |
| The zoo | 27.3 |
| `--no-bake` | 26.1 |
| `--captured-shape` (the game's whole c4, 425 draws) | 27.3 |
| `--captured-material` | 27.3 |
| `--no-static-shadow` | 11.2 (looks like the game) |
| `--bakeable-cascades` | 3.3 |
| `--no-shadows` | 40.7 |

The bake is ruled out: the game's d0 records 0x105 / 0x412 equal the zoo's BYML records (handle 0x102007b1), and the
captured c4 words (0x80000412 / 0x80016412: slot 0, R 0x1600, S 16) change nothing (C).

The sun shadow is the cause. The wall lies within 10 m of the eye, where the env words 0x3e0..0x3ec (10 / 20, see
STOPGAP(static-shadow-gate)) fade the static shadow out and the cascade mask in. The zoo's Bakeable rule keeps the
wall out of the cascades, so nothing shadows it there (C for the measurements, I for the rule).

**How the tunnel's Model FS uses the mask (C, the SPIR-V of FS `96f6b8e9adb4ffe1`).** The drawlog binds the mask
img3666 at c2+0xb0. In the expressions below, d = −z_view (the c3 view row 2), sat = clamp to [0, 1], and the env
words are the capture's (0x3c8 / 0x3cc = 22.5 / 25, 0x3e0..0x3ec = 10 / 20 / 10 / 20, 0x444 = 1; they equal the
zoo's).

| Term | Expression | Values |
|---|---|---|
| f_a | sat((d − env 0x3e0) / (env 0x3e4 − env 0x3e0)) | %3539 |
| f_b | sat((d − env 0x3e8) / (env 0x3ec − env 0x3e8)) | %3564 |
| f_c | sat((d − env 0x3c8) / (env 0x3cc − env 0x3c8)) | %3588 |
| S | a per-material select (phi): `fs_tex2_30`.x, 0, or static − 1, where static is `fs_tex2_58`.z, the vertex attribute 14.y, or `fs_tex0_00`.y | %3808 |
| shadow | sat((1 − mask.G) × (1 − f_a) − f_b × S) | %3812 |
| V, the sun's visibility | min(1 − shadow, 1 − max(0, 1 − mask.R), 1) | %3882 |
| sun factor | sat(V × (1 − X) + c7[2]) × c7[1], X another lighting term | %3906, %3924 |
| occlusion k | AO × lerp(mask.A, 1, f_c), AO = 1 + (ao.x − 1) × env 0x444 | %3765 |
| indirect weights | mask.B × k and (0.8 mask.B + 0.2) × k, times (1 − sat(0.5 − 0.5 N·L')) | %3915, %3917 |

So mask.R and mask.G shadow the sun; mask.A and mask.B only scale the indirect (probe) terms; the static term S acts
only through f_b, which is 0 below env 0x3e8 (10 m).

Correction: in this table, "mask.R, G, B, A" name the sample's x, y, z and w. The mask is bound with the view swizzle
(G, A, B, R) ("The shadow mask's view swizzle" above), so they are the mask's G, A, B and R: the sun is shadowed by
mask.G and mask.A, and mask.B and mask.R scale the indirect terms. The wall's texel means below are the stored
channels.

**The game's mask on the wall (C, img3666, x 0..495, y 0..720 at 1920×1080).** Mean R 205, G 250, B 255, A 13; by
row band R falls from 234 at the top to 142 at the bottom, and A rises from 0 to 30. The wall's depth (img3662) is
about 3.5 m, so f_a = f_b = f_c = 0 there:

- V = min(mask.G, mask.R); S has no effect.
- k = AO × mask.A, about 0.05 × AO: the wall's indirect light is almost fully occluded by mask A.

**The zoo's mask matches (D, the implementer's `--dump-bloom` `bloom/shadow_mask.bin`).** On the same wall the zoo's
merged mask equals img3666 within about 1 level in every row band (R 205.4 / 205.5, G 250.3 / 250.4, A 13.1 / 13.1,
zoo / game). So the merge is not the cause, and in this FS the static term cannot reach the wall at 3.5 m. Yet
`--no-static-shadow` takes the wall from 27.3 to 11.2 (game 8.9). That flag must therefore change an input other than
this FS's S at the wall: the mask's A it feeds (which would then no longer match), another draw, or the lighting.

Open (U): why the zoo's wall is brighter (27.3 against 8.9) with a matching mask. Leads, in order:

1. Which inputs `--no-static-shadow` changes on the wall's draw (if only the mask's A, the zoo's A on the wall is not
   13 in that run, and the brightness is in k's other factors).
2. The wall draw's AO input (`fs_tex2_58`, `fs_tex0_00` or the vertex attribute, per material) and env 0x444.
3. The indirect light that k scales: the probe or the bake records (c4) for the wall's draw.

**Stopped here (the near-camera floor and wall).** The last lead read is the wet term in the same FS (see
[blocks-environment.md](blocks-environment.md), "Recipe: the wet, cloud-fade and caustics words"). It computes
wet = sat(max(max(0, s · c5[0x328]), max(m, env 0x374)) + env 0x37c), and when c5[0x324] != 0 it moves the albedo
toward a darkened copy by sat((wet − 0.45) / 0.55). The wall's c5 has 0x324 = 0.775 and 0x328 = 1 (C). That term is
the probable cause of the bright tunnel wall and floor (I). It does not explain the Deku floor, where
HumidityWetRatio (env 0x374's source) is 0 (C). None of this is checked per pass: the step-by-step verifier should
take it up from the first pass that diverges, not from this final-image difference.

## Passes the zoo does not draw

### Local light shadow

1. The light's casters draw into a square D32F map (Sage Room 1024², #2080) with the `zonly` programs and the light's
   view. The size is per light (docs/direct/render-targets.md, "local lights").
2. AglShader `local_depth_shadow` variation 76 (`a4786d5409c1b63e` / `c04435cb0d32a44a`; PCF_TYPE 1,
   ENABLE_OUTPUT_SHADOW 1, OUTPUT_AO_TYPE 2) draws the light's box (36 indices) onto the mask: cull front, depth test
   on, no depth write, write mask G|B, blend MIN. It reads the map and the linear depth; its uniforms are the
   `LocalDepthShadow` block. So G = min(sun, local), B = local AO / shadow.

The recorder (`pass_local_shadow` 0x80255be0) and the light list are in "Recipe: what a light hands over" below.

### Recipe: the local depth shadows on the mask (C: the capture `verify_hf_batch15` and the two FS's IR)

Hyrule Field has two local depth shadows. Each is a depth pass, then one box draw onto the mask (#4188) before the
merge:

| | Depth pass | Casters | Resolve FS |
|---|---|---|---|
| Foliage | step 55, 2432×2432 D32F (#4279) | the 2 foliage mesh draws (programs `b0b3b402`, `02ee95fb`; `Foliage_Turf_Alb`) | `da501c0f5e68142e` (step 56) |
| The player | step 58, 1024×1024 D32F (#4191) | the player's 18 draws, depth-only programs | `c04435cb0d32a44a` (step 59) |

Neither is the static depth shadow, so they do not contradict STOPGAP(static-shadow-gate).

**The depth pass.** The casters draw with an orthographic camera block: c3 view 3×4 and projection 4×4 are the
light's (the player's: projection diagonal (1.40372, 0.96204, −0.2), z translation −0.79266, w row (0, 0, 0, 1)).
The view's row 2 is minus cDirection, and cDirection is the sun's travel direction.

**The resolve draw.** VS `a4786d5409c1b63e`, a unit cube (36 indices, positions only): cull front, depth test on
(function 6), no depth write, colour write mask G|B, blend MIN. Textures: c2+0x20 the depth map with a compare
sampler (linear, clamp to border, border 1), c2+0x28 the normalised linear depth (#4277). Blocks: bank 3 the camera
block, bank 4 the environment block, bank 5 the `LocalDepthShadow` block (0x200 bytes).

**The block** (names from the archive's string pool, matched by value: I for the names):

| Offset | Member | Value |
|---|---|---|
| +0x00 | cInvView, 3×4 | the main camera's world matrix |
| +0x30 | cGSysCtxNearFarParam2 | (near, far − near, tan x, −tan y): (0.1, 24999.9, 0.829, −0.466) |
| +0x50 | cCubeWorldViewProj, 4×4 | the box to clip (the VS) |
| +0x90 | cCubeInvWorldView, rows +0x90 / +0xa0 / +0xb0 | view space to the box's unit cube (−0.5..0.5) |
| +0xd0 | cShadowMatrix, 4×4 | world to the map: (0.5, −0.5, 0.5) scale and +0.5 bias times the light's projection × view |
| +0x110 | cSphereAoDampParam | xyz a world point, w a radius: the player's position and 0.3; (0, 0, 0, 0.3) for foliage |
| +0x120 | cShadowPcfOffset (xy), cAoPcfOffset (zw) | player (0.002478, 0.002478, 0.018587, 0.018587); foliage 0.0025 ×4 |
| +0x130 | cHeightDampParam | (start, end, cShadowAlpha at +0x138): player (0, 0.3, 1); foliage (0, 0.2, 0.97) |
| +0x140 | cAabbHeight and cAoShadowUpperDampParam | (y1, y0, a, b): player (150.47, 151.897, 0.4, 0.6); foliage (138.008, 165.986, 0.999, 1) |
| +0x150 | cPixelDistFadeOutParam (xy), cAoScale (+0x158) | player (100000, 200000, 1); foliage (31, 40, 0.388) |
| +0x160 | cDirection | (−0.0445, −0.6727, 0.7385) |
| +0x170 | | (1 / 1920, 1 / 1080) |

**The fragment stage.**

1. d = linear depth × c5[0x34] + c5[0x30]. The view position is v = (−d × ray.x, −d × ray.y, −d), with the ray from
   the VS (varying 0).
2. q = cCubeInvWorldView × v. The fragment is discarded when any |q component| > 0.5.
3. A view normal n comes from the linear depth: one gather at the uv + 0.25 texel, the three neighbour positions
   rebuilt with the camera block's words (c3 +0x78, +0x88, +0xe0, +0x100, +0x110, +0x114, +0x128, +0x12c), three
   normalised cross products averaged and renormalised.
4. The receiver offset: t = sat(−n · env[0x40..0x48]) (I: the main light's view direction);
   o = env 0x430 + t^(env 0x438) × (env 0x434 − env 0x430), the LocalShadowOffset words. p = v + n × o.
5. W = cInvView × p (world). s = cShadowMatrix × W, uv = s.xy / s.w, ref = s.z / s.w.
6. The taps (each a compare sample, 1 = lit):
   - the player's FS: shadow = the mean of 4 taps at uv ± 0.5 × cShadowPcfOffset; ao = the mean of 9 taps at
     uv + {−1, 0, 1} × cAoPcfOffset;
   - the foliage FS: one mean of 9 taps at uv + {−1, 0, 1} × cShadowPcfOffset, used for both.
7. The fades:
   - h = sat(((q.z + 0.5) − c5[0x130]) / (c5[0x134] − c5[0x130])), q.z from row +0xb0;
   - the foliage FS multiplies h by 1 − sat((|v| − c5[0x150]) / (c5[0x154] − c5[0x150]));
   - u = 1 − sat(((1 − sat((W.y − c5[0x144]) / (c5[0x140] − c5[0x144]))) − c5[0x148]) / (c5[0x14c] − c5[0x148]));
   - the player's FS also has r = 1 − sat(|W − c5[0x110..0x118]| / c5[0x11c]).
8. The outputs:
   - G = 1 − h × c5[0x138] × (1 − shadow);
   - B = 1 − (1 − ao) × u × h × c5[0x158], times r inside the product for the player's FS.

**What a light hands over:** the map size, its caster draws, the light's view and projection, the box, and the
block's words from +0x110 on. See the recipe below.

### Recipe: what a light hands over (C unless marked)

**The light list.** The manager M is `pass_local_shadow`'s a0. The list is `[M+0xab0]`, its count `w[M+0xaa8]`.
Entry +8 is the light index and entry +0x10 the light object L. The fields named below are all on L. L+0x100 is the
depth sub-object: the map size is `L+0x5e8` (= sub+0x4e8).

**The map size** (`light_local_shadow_update` 0x8049dd00, at 0x8049f1f0):
size = int(min(a1, 1) × clamp(f27, 0.01, cap) × L+0x6b0). Here cap is 5, 3 or 20 by the light type `L+0x7e8` and
the mode. (I) The host quantises the size to its classes (render-targets.md): the player's 807 becomes 1024, and the
foliage's about 2400 becomes 2432.

**The rest of `light_local_shadow_update`** (called from `scene_env_procedural_update`):

| L field | Value |
|---|---|
| +0x668..+0x67c, the box | centre ± (the AABB extent at +0x650..+0x664 + the pad at +0x6c4..+0x6cc) / 2 |
| +0x248..+0x287, the light's world-to-map matrix | B × P × V, see "The light camera" below (0x8049eac0..0x8049ec08) |
| +0x620..+0x64f, the box matrix (3 rows) | V⁻¹ × T(0, 0, zc) × S(\|2r\|, \|2t\|, \|f − n\|) with zc = (\|n\| × −2 + \|f − n\|) × −0.5 (0x8049ec5c..0x8049ede4); r, t, n and f are the ortho P's right, top, near and far. The \|·\| tests are `b.lt`, so a NaN is negated |
| +0x2a4..+0x2ac, the direction | default `[M+0xc50]`+0x198..+0x1a0, with per-light overrides |
| +0x7c8 | a fade by distance |
| +0x7dc | f27 × f26 |
| +0x828 | L+0x7fc × L+0x7f8 (× M+0xc38 for type 0) |
| +0x6b4, +0x6b8 | from the environment records |

**The light camera (C).** `light_local_shadow_update` places an orthographic camera on the box:

1. The direction D = L+0x2a4..+0x2ac. Its default is the sun's, `[M+0xc50]`+0x198..+0x1a0 (0x8049e0ac, 0x8049e12c),
   with per-light branches for L+0x5f8 bits 7, 12 and 24 and M+0xc08 = 1.
2. The box corners use min = L+0x668 (copied to +0x288) and max = L+0x674 (copied to +0x294). The eye E = L+0x140 is
   the mean of the eight corners, which is the box centre. The target is E + D (L+0x14c). The up vector L+0x158 is
   (0, 0, 1), with another branch when |D.y| ≤ 0.01 (0x8049e34c..0x8049e368).
3. The view V (L+0x110..+0x13f, 3 rows) is a look-at: z = normalize(E − (E + D)) = −D, x = normalize(up × z),
   y = z × x, and the translation is −(row · E) (0x8049e3b0..0x8049e520).
4. The eight corners in view space give the bounds (0x8049e524..0x8049e914). Each view row's dot product with a
   corner, plus the row's translation, gives one axis:
   - x (row 0, L+0x110..+0x11c): max at L+0x244, min at L+0x240;
   - y (row 1): max at L+0x238, min at L+0x23c;
   - z (row 2): near = the min at L+0x230, far = the max at L+0x234.

   When far − near is less than L+0x2a0 (= L+0x7b8), far += L+0x2a0 − (far − near) (`fcsel mi`; a NaN extent
   adds +0).
5. The orthographic P (L+0x1a4..) is 2 / (r − l), −(r + l) / (r − l), and the same for y. z gets −2 / (f − n) and
   −(f + n) / (f − n) (0x8049e940..0x8049e9c8).
6. L+0x248 = B × P × V. B is the constant at 0x83f499fc: rows (0.5, 0, 0, 0.5), (0, −0.5, 0, 0.5), (0, 0, 0.5, 0.5),
   (0, 0, 0, 1). This is the block's cShadowMatrix. The casters draw with V and P.

The AABB at L+0x650..+0x664 is written at 0x8049f8a0 from `f_80360a60`(…, 30.0, …) on one branch. Its other sources
are not read (U).

**The params** (`light_shadow_params_write` 0x831eb120; inlined copy `f_8034bb40`, caller `f_803521d0`). These
conditions feed the table:

- b4 = M+0xc08 == 0 && M+0xc34 < a constant && L+0x7e8 < 2.
- b5 = M+0xc08 == 0 && M+0xc34 == 0 && L+0x7e8 == 0xb.
- b3 = the wind path: M+0xbc8 / +0xae0 / +0xae1 / +0xae4 with L+0x5f8 bit 17.
- b2 is false when L+0x828 ≤ 0, or when all of these hold: the mode is not 1 or 2, not b4, not b5, and
  (M+0xc34 ≤ 0 or L+0x7e8 == 9).

| L field | Value |
|---|---|
| +0x84c | L+0x7dc / L+0x5e8 |
| +0x850 | 15 / L+0x5e8 when b4; else the same as +0x84c; 0 when not b2 |
| +0x854 | L+0x7c8 × L+0x7c0 × L+0x7c4 (× M+0xac0 when M+0xbc8 and L+0x5f8 bit 17) when M+0xc08 == 0 and M+0xc3c; else 0 |
| +0x858 | L+0x828 × f16 when b2; else 0 |
| +0x85c | −1 when L+0x5f8 bit 6; 1 when bit 5; else 0 |
| +0x860 | 0 when not b2; else 3 when b5 or b3, 2 when b4, 1 otherwise |
| +0x844 | L+0x7d8 |
| +0x848 | M+0xc28 |
| +0x838..+0x840 | `[M+0xb00]` +0xe4 / +0xf4 / +0x104 |

(I, a cross-check against the capture.) The player: size 807, L+0x7dc = 2, b4. This gives 2 / 807 = 0.002478 and
15 / 807 = 0.018587. The foliage: L+0x7dc / size = 0.0025 for both pairs, so not b4.

**The resolve program** (`pass_local_shadow` 0x80256d70..0x80256e24). The program object is `[[M+0xa50]+8]`. The
variation is mixed radix over these options, the last fastest. The radices are the halfwords at
obj+0x30 + 0x28·k + 0x20.

| Option | Value |
|---|---|
| PCF_TYPE | L+0x844 |
| GLASS_TRUTH_DISCARD | L+0x85c != 0 |
| ENABLE_ROTATE_JITTERING | M+0xc0d bit 6 && L+0x7e8 != 0xb |
| ENABLE_OUTPUT_SHADOW | L+0x854 > 0 |
| OUTPUT_AO_TYPE | L+0x860 |
| ENABLE_PIXEL_DIST_FADEOUT | L+0x5f8 bit 23 |

Variation 0 is `[obj+0x10]`; variation v > 0 is `[obj+0x20]` + (v − 1) × 0x170. The resolve is skipped when
L+0x860 == 0 and L+0x854 ≤ 0 (0x80256c78).

The two captured programs (C, the AglShader.sharcb reflection):

- The player's `c04435cb0d32a44a` is variation 76.
- The foliage's `da501c0f5e68142e` is variation 143: PCF_TYPE 2, GLASS_TRUTH_DISCARD 0,
  ENABLE_ROTATE_JITTERING 0, ENABLE_OUTPUT_SHADOW 1, OUTPUT_AO_TYPE 3, ENABLE_PIXEL_DIST_FADEOUT 1.
  OUTPUT_AO_TYPE 3 means b5 or b3; PIXEL_DIST_FADEOUT is bit 23.

The reflection also places cGSysEnvDirectionalLight[0] at env +0x40 and cAoShadowUpperDampParam at block +0x148.

**The block fill** (0x80257950..0x80257a6c). a2, a4 and a5 are the recorder call's arguments: a5 is the camera
projection, a4 the camera view.

| Block | Source |
|---|---|
| +0x00..+0x2f | `[a2+0x18]`+0x30..+0x5f |
| +0x30, +0x34 | near (a5+0x98), far − near (a5+0x9c) |
| +0x38 | tan(a5+0xa0 × 0.5) × a5+0xb0 |
| +0x3c | −tan(a5+0xa0 × 0.5), the negated tangent (not the negated +0x38) |
| +0x40 | (tan × aspect) × 0: +0 for a positive product |
| +0x44 | tan × −0.0: −0 for a positive tangent |
| +0x48..+0x4f | not written |
| +0x50..+0x8f | P × R: P = proj(`sead_persp_proj_inline_a`(a5)), R = view (a4 rows +8, +0x18, +0x28) × the box matrix (L+0x620 / +0x630 / +0x640, the row (0, 0, 0, 1) from 0x83e40770) |
| +0x90..+0xcf | the inverse of R (not of P × R). On a zero determinant the rows are (the partial values, 0, 0, 0) |
| +0xd0..+0x10f | L+0x248..+0x287 |
| +0x110..+0x118, +0x11c | L+0x6a4..+0x6ac, 0.3 |
| +0x120, +0x124 | L+0x84c |
| +0x128, +0x12c | L+0x850 |
| +0x130 | L+0x7d0 (0 when L+0x5f8 bit 7) |
| +0x134 | L+0x7cc (0.001 when L+0x5f8 bit 7) |
| +0x138, +0x13c | L+0x854, L+0x85c |
| +0x140, +0x144 | L+0x66c, L+0x678 (the box's y) |
| +0x148, +0x14c | L+0x6b4, L+0x6b8 |
| +0x150, +0x154, +0x158 | L+0x80c, L+0x810, L+0x858 |
| +0x160..+0x168 | the view rows (a4) · L+0x2a4..+0x2ac |
| +0x170, +0x174 | 1 / width, 1 / height of the render target |
| +0x15c, +0x16c, +0x178.. | not written |

**The casters' draw context** (`pass_local_shadow` 0x80256550..0x802565ac). The recorder job at sp+0x508 has word +4
= 8, the depthshadow pass, and word +0x38 = 0. `render_job_record` copies these into the draw context:
+4 → ctx+0x39 at 0x80085654, and +0x38 → ctx+0x64 at 0x80085b3c. A drawer therefore sees pass 8, cascade 0, like
the first sun cascade. (I: that the job layout is the same as the job `render_job_record` reads.)

**The foliage casters** (`mesh_drawer_gather_b` 0x82c03470, the Turf drawer). The drawer is called with
a2 = the view index (clamped to 0 when ≥ `[obj+0x298]`).

1. In pass 1 or 8, the cascade `ctx+0x64` 0 / 1 / 2 gives index 1 / 2 / 3. In other passes the index is 0.
2. In pass 1 or 8 the drawer returns unless drawer+0xc bit 2 is set (0x82c03534).
3. Name 9 (UboCtx) binds copy `[[obj+0x2a0] + a2 × 0x498 + 0x488]` + index × 0x88. The index is clamped to 0 when
   ≥ `[… + 0x480]` (0x82c0360c).
4. Name 7 binds the instance list `obj340+0x1c0` at its current copy `[obj340+0x1d0]` (0x82c036bc). That is the same
   list the main pass draws: there is no per-light list in this drawer.
5. The draw count is `[obj340+0x1e8]`, shifted left by 2 outside passes 1 and 8 (0x82c03758).

So the local shadow's turf draws read UboCtx copy 1 (cascade 0's copy) and the main instance list. This holds only
when drawer+0xc bit 2 is set, and the Kokiri drawlog has no turf cascade draws, so that bit is a per-scene state.
(U) Whether the foliage compute culls for the light: the turf list is not per view, so a light-specific cull would
have to rewrite the main list. None is traced.

Run request (`verify_hf_batch15` place). For each entry of `[M+0xab0]`, log:

- L+0x7e8, L+0x5e8, L+0x5f8, L+0x7dc, L+0x844..+0x860, L+0x248..+0x287 and L+0x620..+0x64f;
- M+0xc08, M+0xc34 and M+0xc0d;
- for each turf drawer: drawer+0xc and the UboCtx copy 1 contents during step 55.

This confirms which entry is the foliage light, b5 against b3, and the bit-2 gate. Tracked as A20, D3 in [run-requests](run-requests.md).

### Recipe: the screen-space shadow (C unless marked)

**Gate.** The pass runs when bit 0 of `[[scene+0xc08]+0x318]` is set. `scene_banc_shadow_setting_apply`
(0x8083a03c..0x8083a054) copies it from GameBancParam `SceneShadowSetting.IsEnableScreenSpaceShadow` (follow
`$parent`; default false; the parser `f_831cdf50` stores the value at +0x6f, `f_80839f60` reads it). Hyrule Field
sets it; Kokiri Forest and the Deku Tree do not. The same bit hands the texture to the merge
(`pass_scene_pipeline` 0x80662a8c), which is why the merge is the SS_SHADOW_TYPE 1 variation there (I for the
option select).

**Order.** `pass_scene_pipeline` allocates the target (`pass_screen_space_shadow` 0x80664830) and records the
dispatch (`f_8065e9a0`) at 0x8066151c / 0x80661534, before the mask merge of the same frame. The target is an R8
image of the scene target's size (1920×1080). It is written as a storage image, not as a render target.

**The dispatch.** AglShader `screen_space_shadow` (compute, one variation, stage `ba798e13d3ea7dfa`), groups
((w + 15) >> 4, (h + 7) >> 3, 1), so 120×135×1 with a 16×8 local size.

| Binding | Content |
|---|---|
| texture c0+0x30 | the scene depth (D32F, #4370) |
| image c0+0x38 | the R8 target |
| bank 3, 0x80 bytes | the context block below |
| bank 4, 0x30 bytes | the size block below |

**The context block** (`f_8034eff0`, called per view from `f_80074b60` 0x800755c4). L is the vec3 at
`[scene+0x9a8]+0x198`: the main light's travel direction, the WorldParam's (env m5; the zoo's
`main_light_travel`). C: with it, every word of the zoo's context and size blocks matches the capture's printed
digits; with its negation, +0x00..+0x08 and the size block's +0x1c change sign. V is the camera's view 3×4, P its
projection (P11 is negative), near and far the camera's.

| Offset | Value | Capture |
|---|---|---|
| +0x00 | −(V row 0 · L) × 0.5 × P00 | 0.02686 |
| +0x04 | −(V row 1 · L) × 0.5 × P11 | 0.72134 |
| +0x08 | −(V row 2 · L) | −0.73855 |
| +0x0c | near | 0.1 |
| +0x10 | the 8 bytes at camera +0x1e8 | 0, 0 |
| +0x18 | near × (1 / (far − near)) | 4.000016e-06 |
| +0x1c | 1 − near / far | 0.999996 |
| +0x20 | far − near | 24999.9 |
| +0x24 | 1 / (far − near) | 4.000016e-05 |
| +0x28, +0x2c | P22, P23 | −1.000008, −0.2000008 |
| +0x30 | u32 `[o+0x320]` | 16 |
| +0x34 | ((P23 − P22 × z0) × 0.5) / z0 + 0.5, z0 = clamp(`[o+0x32c]`, near, far) | 0.999004 (z0 = 100) |
| +0x38 | the same with z1 = clamp(`[o+0x330]`, near, far) | 0.9999707 (z1 = 3000) |
| +0x3c | `[o+0x328]` | 1e-06 |
| +0x40 | `[o+0x324]` | 0.03 |

The same function computes the light's screen position. With c = P × V applied to L as a direction (w = 0):
X = −c.x, Y = c.y, Z = −c.z, W = −c.w.

- s = 0.5 / W; when −2e-6 < W < 0, s = −250000; when 0 ≤ W < 2e-6, s = 250000.
- `[o+0x308]` = X × s + 0.5; `[o+0x30c]` = Y × s + 0.5 (both fmadd).
- `[o+0x314]` = 1 when W > 0, else −1.
- `[o+0x310]` = 0.5 when W = 0, else Z × 0.5 / W + 0.5.

**The size block** (`f_8065e9a0` 0x8065eea4..0x8065eef4):

| Offset | Value | Capture |
|---|---|---|
| +0x00 | u32 w, h | 1920, 1080 |
| +0x08 | 1 / w, 1 / h | |
| +0x10 | `[o+0x308]` × w, `[o+0x30c]` × h | 1029.83, −514.84 |
| +0x18 | `[o+0x310]`, `[o+0x314]` | 1.000004, 1 |
| +0x20 | `[o+0x31c]` × h / (float)`[o+0x320]` | 1.35 (`[o+0x31c]` = 0.02) |

The six parameters `[o+0x31c]..[o+0x330]` (0.02, 16, 0.03, 1e-6, 100, 3000) are the capture's; their writer is U.

**The merge.** With the bit set, the mask merge is `shadow_pre_pass_merge` variation 120 (SS_SHADOW_TYPE 1, SSAO 2,
DYNAMIC_DEPTH_SHADOW 2; VS `b25d5396e4398b0b`, FS `1548f5f99204d503`, the drawlog's program `7501e066`). Its
textures: c2 +0x20 the linear depth, +0x28 the half one, +0x30 the cascades, +0x38 this target (sampler 258: linear,
clamped to the edge), +0x40 SSAO. Its c5 block (0x100 bytes): (w, h, 1 / w, 1 / h), then +0x10..+0x24 (0.05, 5, 1, 1,
1, 1) (cSsShadowFadeParam from +0x10); the writer of these six words is U. The depth's sampler in the dispatch is the
game's 418: nearest, clamped to a border of 1.

**The program.** It writes 1 where the depth is outside (+0x34, +0x38), that is nearer than z0 or beyond z1.
Elsewhere it marches the depth image from the pixel towards the light's screen position in steps of the +0x20
length. Run the stage as is; its loop is not transcribed here.

### Recipe: the projection shadows (gsys_projection0/1, c3 +0x230..0x29c)

The camera block's m5 (+0x230: matrix 0, +0x260: matrix 1, each 3×4) and m6 (+0x290: (w0, w1, 0, 0)) project two
textures onto the scene. Both are filled per frame from two env objects. C unless marked.

**The objects.**

- The ModelScene's shadow module (`mod`, at ModelScene +0xae0) holds the projection-shadow items at `[mod+0xee0]`
  (count `[mod+0xed8]`, 0x5d8 bytes each). Seen from the ModelScene, the same items are at +0x19c0 / +0x19b8.
- Each item is an agl `aglprojsdw` env object (constructor `f_80cf8f30`). Its parameters come from the env set's
  ModelSceneShadowParam `ProjectionShadow[i]`:

  | Item offset | Parameter |
  |---|---|
  | +0x380 | BiasScale (default (1, 1)) |
  | +0x3a0 | AnimTransVel |
  | +0x3c0 / +0x3e0 | AnimSwingCycX / AnimSwingCycY |
  | +0x400 | AnimSwingAmp |
  | +0x420 | BiasTrans |
  | +0x440 | AnimRotSpeed |
  | +0x460 | BiasRotate |
  | +0x480 | Repeat |
  | +0x4b8 | ProjName (a string) |
  | +0x500 | Density (I: the HF capture's w0 = 0.85 = MainField's Density) |

- `f_83622b50` finds the env object named ProjName among `[mod+0x210]`'s objects and stores it at item+0x498. That
  object is an agl ProjectorParam env object, from the EnvObjMgrParam lists. It has ViewPos, ViewAt, ViewUp, Fovy,
  Aspect, Near, Far, Height and ProjType. For example, `cloud_proj` ("shadowTex_Projector") has ViewPos
  (0, 8000, 0), ViewAt (0, 0, 0.1), Fovy 5, Near 1 and Far 10000.

**Per frame, `f_805283d0` (called from `f_8007e200`), for item i:**

1. The item is enabled (+0x5d0 = 1) when item+0x498 != 0 and `[[mod+0x238]+0x538+8i]` != 0. Otherwise +0x5d0 = 0.
2. M is the projector's 4×4 at projector+0x2a8: four rows of four floats, at +0x2a8, +0x2b8, +0x2c8 and +0x2d8.
   With v at item+0x2b8, the item's row +0x578 = Σ_j v[j] · M.row_j. Row +0x588 is the same with v at item+0x2c8,
   and row +0x598 the same with v at item+0x2d8. Row +0x5a8 = M.row3, unchanged.
3. item+0x1c0 takes the texture view `[mod+0x238]+0x3b8+0xc0·i`. `f_803594d0` binds item 0's at 0x80359744 and
   item 1's at 0x803597cc as `gsys_projection0` / `gsys_projection1` (view slots 7 / 8).

**`ubo_shadow_cascade_write` 0x80425950:**

1. The weights start at (1, 1).
2. For an enabled item: w_i = sat(+0x500) · sat(+0x5c4). Its rows are (+0x578, +0x588, +0x5a8), times the view's
   inverse when `[[mod+8]+0x1f58]` == 1 and as they are otherwise.
3. A disabled item gets the identity rows (1,0,0,0), (0,1,0,0), (0,0,1,0) (0x83e40760, 0x83e414a0, 0x83e40ba0) and
   keeps weight 1.
4. `ubo_projection_tex_write` 0x80426710 writes the two matrices to m5 and (w0, w1, 0, 0) to m6.

**Item 0's +0x5c4 (the cloud weight).** `scene_env_wm_apply` (0x803dc858..0x803de18c) writes item 0's +0x5c4 and
+0x5c8, only when the value changes (cached at wm+0xcbc), and only when `[scene+0xe20]` bit 1 is set:

- The value is wm+0xb70 · (1 − wm+0xaec), or wm+0xb70 when wm+0xaec <= 0.
- `scene_env_wm_update` 0x803cefa8 sets wm+0xb70 = palette value 0x48 × (the last WorldParam node's +0x16c byte ?
  1 : 0). It sets wm+0xb70 = 0 when wm+0xcf8 bit 1 or `a2[2]` bit 6 is set.
- Palette value 0x48 is probably CloudShadowRate (I: it is near that name in the visitor's order, but the index is
  not proven).
- This factor is the captured w0: 0 in Kokiri and Deku, 0.85 · 1 in HF.

The Model FS also fades the clouds with env 0x3d0 / 0x3d4 (CloudShadowFadeInStart, 1 / CloudShadowFadeInRange; see
[blocks-environment.md](blocks-environment.md)).

**The textures per env set** (EnvSetParam, through the `$parent` chain):

| Env set | ProjShadowA | ProjShadowB |
|---|---|---|
| MainField and every child of it | ShadowClouds | — |
| HyruleField_Child | ShadowClouds | ShadowHyrule_Child |
| HyruleField_Adult | ShadowClouds | ShadowHyrule_Adult |
| KokiriForest | ShadowClouds | KokiriForest_shadow_leaves |
| KakarikoVillage | ShadowClouds | ShadowKakariko |
| DeathMountainTrail_Adult | ShadowClouds | ShadowCastle |
| SacredForestMeadow, ZoraRiver | ShadowClouds | `*_shadow_leaves` |
| Dungeon (the Deku Tree) | ShadowClouds | — |

For Dungeon, ProjectionShadow[1].ProjName is "". Item 1 is therefore disabled: identity rows and weight 1, as
captured.

**Captured (present 1500).**

| Scene | m6 | Matrix 0, row 2 | Matrix 1 |
|---|---|---|---|
| Kokiri | (0, 1) | (0, −1, 0, 7877.457) | the leaves projector |
| Deku | (0, 1) | (0, −1, 0, 7897.695) | identity |
| HF | (0.85, 1) | (0, −1, 0, 7848.003) | rows (1.207, −0.5, 0, 1303.3), (0, −0.5, 1.207, 1027.7), (0, −1, 0, 2848.0) |

Row 2 is not a world-space row: the rows are multiplied by the view's inverse (see "Checked against Kokiri" below).

**The bias rows: `f_80528860` (C).** It runs from `proj_shadow_items_update` when item+0x5d1 == 1, with
dt = item+0x5cc · `[mod+0x230]` (0x8052846c..0x80528478). The writers of +0x5cc, +0x5d1 and mod+0x230 are U. The
animation state is item+0x2e8.. (zeroed by the constructor `f_80cf8f30`):

1. The scroll s = (+0x2e8, +0x2ec). Each component first wraps: +1 when < 0, then −1 when > 1. Then
   s += dt · AnimTransVel (+0x3a0, +0x3a4) / 60. The wrap runs before the add, so the stored value can leave [0, 1].
2. The rotation ρ (+0x2f0) first wraps: −2π when > π, then +2π when < −π. Then ρ += dt · AnimRotSpeed (+0x440) / 60.
3. When AnimSwingCycX (+0x3c0, an integer) ≥ 2: φx (+0x2fc) += dt · 2π / CycX, and the swing
   wx (+0x2f4) = AnimSwingAmp.x (+0x400) · cos(φx). Otherwise neither changes.
4. When AnimSwingCycY (+0x3e0) ≥ 2: φy (+0x300) += dt · 2π / CycY, and wy (+0x2f8) = AnimSwingAmp.y (+0x404) · sin(φy).
5. `f_80528a00` builds the rows from θ = BiasRotate (+0x460) + ρ, BiasScale S (+0x380, +0x384) and
   BiasTrans T (+0x420, +0x424):

   | Row | Bytes | Value |
   |---|---|---|
   | v0 | +0x2b8..+0x2c4 | (0.5·cos θ / Sx, 0.5·sin θ / Sy, 0, Tx + 0.5 + sx + wx) |
   | v1 | +0x2c8..+0x2d4 | (0.5·sin θ / Sx, −0.5·cos θ / Sy, 0, Ty + 0.5 + sy + wy) |
   | v2 | +0x2d8..+0x2e4 | (−0, 0, 1, 0) |

   The function computes two more angles as sincos(0); they only add zero terms. Repeat (+0x480) is not read here.

**Item 0's BiasTrans and AnimTransVel are overwritten every frame (C).** `scene_env_wm_apply` 0x803dc858..0x803dc87c
stores, into item 0 (`[ModelScene+0x19c0]`), AnimTransVel (+0x3a0, +0x3a4) = (0, 0) and BiasTrans (+0x420, +0x424) =
the two floats at wm+0x314 and wm+0x318. So the cloud shadow does not scroll by `f_80528860`'s step 1; its scroll is
BiasTrans itself. Those two floats are the scroll state T of the sub-object S = wm+0x2f0 (S+0x24, S+0x28), advanced
by `f_803d2500`(S, I) from `scene_env_wm_update` (0x803cef14) each update:

1. The input I (0x1c bytes, built at 0x803ceee4..0x803cef08) is:
   - step = the float at +0x34 of the frame argument of `scene_env_wm_input_build` 0x803eb170 (0x803eb3c4);
   - d = the two floats at M+0xe6c and M+0xe70, and v = the float at M+0xe60, where M is the object whose +0x10 is
     wm (0x803eb64c, 0x803eb628). (I: the wind direction's two horizontal components and the wind speed.)
   - an override flag and position, normally 0.
2. k = sat(0.1 · v). S+0x1c = 0.0003 · k and S+0x20 = 0.3 · k (the constants at 0x83e60fb4, 0x83e609e4, 0x83e6103c).
3. T ← frac(T + d · (step · 0.000525 · k)) per component (0x83e613ec; frac(x) = x − floor(x), 0x803d25b4..0x803d25d4).
4. With the override flag (wm+0xcf8 bit 9, which is then cleared and takes wm+0xd10 / +0xd14; or the update
   input's byte +0 bit 1, which takes its +0x18 / +0x1c), T ← frac(that position) instead.

T is history state: it starts from the object's initial value and accumulates the wind since. A sample carries T
as a captured input (BiasTrans of item 0); to advance it, apply step 3 with the frame's step, d and v. The same call
advances three more phases (S+0x88, S+0xe8, S+0x148) by step · (0.3 · k) · a per-layer rate, wrapped at the float
at 0x83e600e4; their readers are not traced.

Open: the names of M+0xe60 / +0xe6c / +0xe70 and the step's unit. A `debug.guestlog` of those three floats and of
wm+0x314 / +0x318 over two frames gives the check: ΔT = d · step · 0.000525 · sat(0.1 · v).

**The projector's M (C).** The ProjectorParam env object (`Projector`, 0x2e8 bytes; factory `f_80cfe540`,
constructor `f_80cfe580`, vtable 0x84c21480) holds its parameters as value nodes. Their order follows the visitor
`f_834fc3d0` (ProjType, ViewPos, ViewAt, ViewUp, Near, Far, Aspect, Fovy, Height):

| Value | Field | Constructor default |
|---|---|---|
| +0x118 | ProjType | 0 |
| +0x138 | ViewPos | (0, 1000, 0) |
| +0x160 | ViewAt | (0, 0, 0.1) |
| +0x188 | ViewUp | (0, 0, 1) |
| +0x1b0 | Near | 1 |
| +0x1d0, +0x1f0, +0x210, +0x230 | Far, Aspect, Fovy (degrees), Height (names I: by the visitor's order) | 10000, 1, 45, 1000 (0x80cfe7b4, 0x80cfe804, 0x80cfe840, 0x80cfe890) |

The env binding `f_80e80ea0` copies the file's values into the nodes (by name hash). No other writer of +0x138 was
found: the projector does not follow the camera. Vtable slot +0x80, `f_8025c8a0`, computes:

1. `f_8025cb00`, the look-at V (3×4 at +0x238):
   - d = normalize(ViewPos − ViewAt). It is (0, 1, 0) when that length is ≤ 9.1e−14.
   - u = normalize(ViewUp). When |d·u| > 0.99999988, another up is used (0x8025cd94..).
   - r = normalize(u × d), and the rows are r, d × r and d. Each row's w is −row · ViewPos.
2. `f_8025c950`, the projection P (4×4 at +0x268):
   - ProjType 0: a sead perspective projection. It is fed Near, Far, Fovy·π/180, sin / cos / tan of
     Fovy·π/360 and Aspect.
   - ProjType 1: an orthographic one, through `f_80dd9840`(0, 0, Aspect · Height) and `f_834a5ed0`(Near, Far, …).
3. M = P · V (V as a 4×4 with last row (0, 0, 0, 1)), stored at +0x2a8, rows at +0x2a8 / +0x2b8 / +0x2c8 / +0x2d8.

m5 reads M's rows 0, 1 and 3 only. For a perspective P these are (1 / (Aspect·t))·r, (1 / t)·(d × r) and −d, plus
w terms, with t = tan(Fovy / 2).

**Checked against Kokiri (`sample_kokiri_day`, present 1500).** Undoing the inverse view (rows · the captured m0
view) gives matrix 0's world rows:

| Row | World row |
|---|---|
| 0 | (−11.452, −1.382, 0, 11058.45) |
| 1 | (0, −0.608, −11.452, 4864.52) |
| 2 | (0, −1, 0, 8000.00) |

These are exactly B · M for `cloud_proj`:

- ViewPos (0, 8000, 0) and ViewAt (0, 0, 0.1) give d = (0, 1, 0), r = (−1, 0, 0) and d × r = (0, 0, 1).
- With Fovy 5, 0.5 / tan(2.5°) = 11.452, so Sx · Aspect = 1 and Sy = 1.
- θ = 0. The translations are Tx + 0.5 + sx + wx = 1.382 and Ty + 0.5 + sy + wy = 0.608 (1.382 · 8000 = 11058).

So in this capture `[[mod+8]+0x1f58]` == 1: the game multiplies the world rows by the inverse view
(`[pipe+0x18]` + `[pipe+0x54e0]`·0x480 + 0x30, rows +0x30 / +0x40 / +0x50). The 7877.46 is 8000 minus the camera's
y, 122.54. The writer of +0x1f58 was not found (no byte store at that offset); the rows match only with it set.

**What the zoo needs to reproduce m5 / m6.**

- **Static (C):** the ProjectorParam values, the bias rows, M = P · V, B · M, then × the frame's inverse view, as the
  zoo already does for projection B.
- **Time-dependent:** the scroll s, the rotation ρ and the swing phases. They accumulate from 0 at item construction
  with dt = item+0x5cc · `[mod+0x230]`. The captured state needs the frame count since load (U).

**Checked against Hyrule Field (`verify_hf_batch15`, present 1500).** HF's `castle_shadow` sets only ViewPos
(−100, 3000, −300), ViewAt (−100, 0, −300) and Height, so it takes the defaults Fovy 45 and Aspect 1:
0.5 / tan(22.5°) = 1.2071, the captured matrix 1's scale. With item 0's tau from the sample (BiasTrans + 0.5 =
(1.031482, 0.825180)), the zoo's m5 and m6 equal the game's in all 672 matched draws. The guest log's `projanim` lines
at present 1500 show item 0's +0x2c4 / +0x2d4 one wind step later (1.0313, 0.82504): the dumped c3 was written
before that frame's step.

**Open.**

- The writers of item+0x5cc, item+0x5d1, `[mod+0x230]` and `[[mod+8]+0x1f58]`.
- The proof of palette index 0x48 and the meaning of WorldParam +0x16c.

### Recipe: the light view's operations (C)

The cascade passes' c3 view is the cascade record's R+0x158. Its values differ from a Gram-Schmidt basis in the last
bits, and the fit amplifies that. All of it is float32; "n(v)" below is: len = sqrt(fma(v.z, v.z, fma(v.x, v.x,
v.y × v.y))); when len > `g_83e604ac`, v × (1 / len) (one `fdiv`, three `fmul`); else 0.

1. `sun_shadow_view_update` 0x80731330..0x80731380 takes the light direction d0 (the 12-byte entry
   `[obj+0x1e0]` + 12·index) and stores n(d0).
2. `f_80730cc0`(F+0x152c, n(d0)) picks an up vector and calls `f_80730ec0`, which builds the light matrix L with
   the look-at below: pos = the vector `g_84c9ddc0`, at = pos + n(d0) (float adds), up = n(up vector).
3. `f_80733620` 0x80733620 (from `sun_shadow_cascade_setup`, with L and the main camera's view V) builds R+0x158
   with the look-at again:
   - pos P = L's eye: P.x = fma(−L[2][0], t.z, fma(−L[0][0], t.x, −(t.y × L[1][0]))), and the same with columns
     1 and 2 for P.y and P.z (t = L's translation column);
   - at = P + n(−L row 2) (float adds);
   - up = n(n(−V row 2)): normalised twice.
4. **The look-at, `f_807339c0` 0x807339c0.**
   - Inside the look-at, the length is sqrt(fma(v.z, v.z, fma(v.y, v.y, v.x × v.x))) (x first, not y) and the
     threshold is 0x29cccccd. "n'" is n with these two changes.
   - D = (float)((double)pos − (double)at) per component. z = n'(D).
   - x' = (fma(up.y, z.z, −(up.z × z.y)), fma(up.z, z.x, −(up.x × z.z)), fma(up.x, z.y, −(up.y × z.x))).
     x = n'(x').
   - y = (fma(x.z, z.y, −(x.y × z.z)), fma(x.x, z.z, −(x.z × z.x)), fma(x.y, z.x, −(x.x × z.y))). It is not
     normalised.
   - The translations are computed in double from pos and the float rows, then negated as floats:
     t.x = −(float)fma(pos.x, x.x, fma(pos.y, x.y, pos.z × x.z)), and the same for y and z.
   - Rows: (x, t.x), (y, t.y), (z, t.z).

`sun_shadow_lispsm_fit` 0x80733be0 is float32 as well (109 fused multiply-adds, one `math_sqrtf`, one
`math_mtx44_inverse`; doubles only inside its look-at). A fit in double differs from it by about 2e-5 in the
projection's elements. To match the words, port it operation for operation from its listing.

### Per-cascade size thresholds

`f_805100d0` (when settings +0xe20 bit 1 is set) sets cascade k's bit when the instance's largest AABB extent is at
least `[cascade settings +0xb30]` + 0x28 / 0x3c / 0x50 / 0x64 (k = 0..3). A material's params at
`[unit+0x18] + mat*0xc` (halfword +8) refine it: bit 0 every cascade, bit 1 only the last, bit 2 none, bit 5 a
per-shape sphere test. An IsFarActor unit casts nothing while the settings byte +0x8a bit 0 is clear. The threshold
values are not traced.

### Recipe: the per-cascade CPU cull (C unless marked)

`cull_cpu_shapes` 0x8009bb80 tests each shape against each cascade at 0x800a0464..0x800a06a0. Here V is the culling
view (x25), F = `[V+0xd60]` + c·0x15d0 is the shadow c (c < `[V+0xd58]`), and n = F+0x250 is its cascade count.

1. **The item.** The items are the model's shapes: item = `[[model+0x158]` + 8·h`[[model+0x30]` + 2k]]` for k <
   h`[model+0x24]` (`[model+0x30]` is a pointer to the index array, 0x800a033c..0x800a0360; the model's vfunc +0x1f0 when it is not the default `g_84ca3100`). Item+8 is the
   model, item+0x18 h the shape's entry index into model+0x100 (stride 0x70), item+0x1a h the material index.
2. **The bounds.** When `[model+0x60]` == model+0x68, the sphere is rec = `[[model+0x100] + h[item+0x18]·0x70 +
   0x38]`: centre at rec+0..+8, radius at rec+0x10 (0x800a04f4..0x800a0548). It is read through the item's vfunc
   +0x40, which is the default `shape_item_sphere_get` 0x83607630 in all three shape-item vtables (0x84c29760, 0x84c2a130, 0x84c324d0).
   Otherwise the sphere is `[model+0x60]` (x, y, z, r). This loop reads no field of the instance set `[model+0x48]`
   (below), so it is one sphere per shape, not an AABB.

   rec is in the space of the model's matrix buffer, which is world space only for a model whose matrices carry its
   placement. `shape_sphere_world_update` 0x800a8400 (entry, `[model+0xf8]`) writes it at 0x8009c264. That happens
   when model+0x12 bit 9 (a dirty bit, cleared at 0x8009c200) is set, `[model+0x60]` == model+0x68, and the model's
   vfunc +0x2e8 is the default (`model_shape_spheres_update` 0x835b97a0, through `g_84ca3158`; otherwise that vfunc runs instead,
   0x8009bc58..0x8009c1e8):
   - S = `[entry+0]` is the shape; its local sphere is S+0x40 (centre +0..+8, radius +0xc).
   - The centre is M·c, with M = `[[model+0xf8]+0x20]` + h`[S+0x54]`·0x40, the model's matrix buffer: 0x40-byte
     column matrices, translation at +0x30.
   - The radius is scaled by M's column lengths (the squares at 0x800a86ec; that it takes the largest is I).
   - When model+0x2fc bit 8 is set, the cell offset model+0x2d0..+0x2d8 is added back to the centre (0x8009c274).

   Two kinds of model keep a local rec, because their matrix buffer does not place them:
   - **An instanced model** (`[model+0x48]` != 0): its matrix buffer is the template's (t0 = 0), and the
     placements are in the instances (below). Its rec, and so this test, sees the file sphere. The instances are
     culled per view instead ("Recipe: the per-view instance cull" below).
   - **The terrain** (Terrain.TeraTerrain, a deformable model): its matrices are the template's bones (matrix 1's
     translation is (0, 5, 0)), so every rec is (0, 5, 0) r 7.07, or (0, 5, 10) for the ZOnly shape. That sphere is
     outside every HF cascade, so the terrain gets no cascade bit and casts no dynamic shadow. Its h12 is 0x400 at
     p1500 (bit 9 clear: no update pending); that the values come from 0x800a8400 rather than the file is I.
     The file's spheres through the bind-pose bones give exactly these records: (0, 5, 0) r 7.07117 for the three
     casting shapes (NormalNear, NormalMiddle, NormalNearDeformable; the zoo's `bind_pose_shape_recs`). With them
     the zoo's HF cascades 1 and 2 lose their 1104 terrain draws (cascade 2: 85.12% → 3.98% of pixels differ).

   The model's own sphere (model+0x68, through model+0x118) is the union of these records (0x8009c200..0x8009c320).
   A radius ≤ 0 sets no cascade bit (0x800a05d0).

   **Checked against `verify_hf_batch15`.** The port of `shape_sphere_world_update` (`GpuModel::shape_rec`) gives
   all 665 records of the walk's named models to the log's 6 digits: the template's for the 87 instanced models and
   the placed ones for the 128 models without an instance set.

   **The sphere test does not decide whether the shape is in the shadow list.** The result of step 5 is only ORed
   into the record's mask (see "The shadow record" below). So for an instanced model the template sphere must not
   be used to drop the shape from a cascade: that contradicts the run (it drops ShadowBoard_A_01, RockGround_A_01
   and Fence_A_01, which the game draws in its cascades, and keeps MiddleMountain_A_03_UnBake's instances, which
   the game leaves out).
3. **Which cascades are tested.** Cascade k is tested only when its bit is in T = (the model's cascade bits) &
   (the variant byte e+5) & 0xf (0x800a0464..0x800a046c, 0x800a056c, 0x800a0590, 0x800a060c). The model's cascade
   bits are bits 5..8 of its per-view word `[x2+0x10]`, taken only when that record's byte +0x1b bit 6 is set
   (0x800a02b4..0x800a0304; see "The model's cascade bits" below). When a tested cascade has the float
   `[V+0xd88 + 8k]` ≥ 1.0, that cascade's bit is added to the skip mask (w9 = ~T & 0xff; 0x800a0598..0x800a05a0,
   0x800a1c2c `orr w9, w9, w13`, back to 0x800a05a4), and the loop goes on with the next cascade. The other cascades
   are still tested. The meaning of that float is U.
4. **The gate and the multi-part branch** (0x800a03a0..0x800a0548):
   - **The material view byte.** `[[model+0x38]+8 + h[item+0x1a]·0x14 + 0x11]` & the view's byte +3 must be
     nonzero.
   - **The variant byte.** With e = `[[model+0x38]+0x10]` + (view + `[model+0x38]+0x20` · h`[item+0x1a]`)·0xc,
     the cascade path needs the view's byte +0x1b bit 4 and (e+5 & (0x20 | the view's cascade bits)) >> 5 != 0.
   - **The part count.** With the item's vfunc +0x30 the default (`g_84cb5d60`) and `[[item+0x68]+8]`+0x5b != 0,
     n = h`[[[entry+0]+0x18]+0x34]`, with entry = `[model+0x100]` + h`[item+0x18]`·0x70. Otherwise n = vfunc
     +0x30(item, 0).
   - **The multi-part branch.** When n > 1 and F+0x2b0 != 2, the shape is not tested by its sphere. For each part
     p < n, vfunc +0x38 (`shape_item_part_box_get` 0x83607670, the default in all three shape vtables) reads the part's box from
     `[entry+0x40]` + (the part counts of the earlier LODs + p)·0x20 (min, max; each axis sorted). Then
     `cascade_box_test` 0x836225e0 (1.0, V+0xae0, c, &box, …, mask) tests the box against each cascade's planes (the n-vertex, the same
     R+0x490 / +0x494 planes and the same V+0xd88 skip as step 5). When `[entry+0x40]` is null, it returns
     false and leaves the box at (+FLT_MAX, −FLT_MAX). That box fails every plane, so the shape gets no cascade bit.
   - Otherwise (n ≤ 1, or F+0x2b0 == 2) the sphere test of step 5 applies.

   `[entry+0x40]` holds world-space boxes, written by `submesh_boxes_world_update` 0x800acd20; see "Recipe:
   per-submesh selection" below. The cascade passes also draw by submesh runs (same recipe).
5. **The test.** It runs when the shadow's class function `[F+0x1d0]` (adjusted by F+0x1d8) is the default
   `g_84cb5928`; otherwise that function decides (0x800a05c8, 0x800a3618). For each cascade k left, the planes are in
   the cascade record R = `[F+0x390]` + k'·0x628 (k' = k when k < F+0x388, else 0): count R+0x490, planes (nx, ny, nz, d) at R+0x494, 16 bytes each, at most 24. The shape
   is outside the cascade when n·c − d > r for any plane (0x800a063c..0x800a0670). Otherwise cascade k's bit is set.
   The result is ANDed with 0xdf (bit 5 cleared) and ORed into the item's cascade bits (0x800a0694).

   So a model is kept while its sphere reaches across every plane. A large shape whose centre is outside a cascade is
   kept by its radius (CastleGate_A_03, FlagEmblem_A_01).
6. **The planes.** `sun_shadow_cascade_setup` 0x80733120 clears R+0x490 and calls `cascade_planes_build` 0x80731c40.
   That function takes the 8 corners of an NDC box (x, y = ±1; z = z0 and z1), unprojects them through the inverse
   projection and the inverse view, and makes one plane per face from three corners (the face table at 0x83f498ac).
   It turns each plane so that the box centre (the mean of corners 0 and 7) is inside (n·centre ≤ d). It merges
   planes whose normals agree to 1.19e-6, keeping the larger d. Which box it takes depends on the byte F+0x159c
   (R+0x614):
   - **F+0x159c == 1: the camera slice, extruded toward the light.** The view and projection are the camera's (R+0x2e8,
     R+0x318). z0 and z1 are the slice's near and far (R+0x144, R+0x154) through the projection's z and w rows. L is
     −(R+0x178..+0x180), the light view's −z row, normalized. A face is kept only when n·L > −0.001, so the faces
     that look toward the light are dropped and the volume is open toward the light. For each face, the function also
     adds the plane through the face's edge that is parallel to L (n = normalize((n_face × L) × L)). It sets d to
     the largest n·p over the face's four corners, and adds the plane only when all 8 corners satisfy
     n·p ≤ d. These are the side planes of the extrusion.
   - **Else: the light box.** The view and projection are the light's (R+0x158.. copied to R+0x238, R+0x188.. to
     R+0x268), z = −1..1, and no L. That gives the 6 planes of the cascade's own box: four sides, near and far.

   The slices come from `sun_shadow_cascade_ranges` 0x80732f40. Cascade 0 is [split0, split1 + ov0]. Cascade k ≥ 1
   is [split k − ov k, split k+1 + ov k], using F+0x330 (splits) and F+0x378 (overlaps). The last cascade has no
   far overlap. Cascade k writes record k (record 0 when k ≥ F+0x388).

   **The shadow record** (0x800a045c..0x800a0468, 0x800a0694..0x800a06a0, 0x800a1780..0x800a182c). The shape gets
   a record in the view's shadow list whenever the model record's byte +0x1b has bit 4 and (e+5 & S) has bit 5, where S =
   0x20 | the model's cascade bits when the model record's byte +0x1b bit 6 is set, plus bit 4 from bit 9 of the
   model's word. The record is 0x18 bytes: +0 the sort key, +8 the mask, +0x10 the shape item. The mask is
   (e+5 & S & 0x30) | (the cascades that passed step 5), so bit 5 is always set and the sphere test adds only the
   low cascade bits. The record goes to the per-model list at +0x48 (count h +0x50) of the cull's output block,
   and bit 4 of `[R+0x18]` is set.

   **How the cascade passes use the record, for an instanced model (I, not traced).** The reader of the record's
   mask is not found. What the code and the run show:
   - The visible lists of `verify_hf_batch15` hold only main-view entries: every entry's mask (+0x1c) is 3, with no
     cascade bit. So a cascade pass cannot pick instances from them by a cascade bit.
   - The walk-all drawers (`draw_bind_object_ubo` 0x800715e0, `draw_instance_loop` 0x83670280) test every live
     instance's world sphere against the camera record VR = `[[D+0x18]+0x18]` + 0x480·b`[D+0x63]` of the pass
     that draws, when the model flag bit 3 is set, and every pre-actor type model has it (0xbe). See "The
     draw-time test" below.

   So the reading that fits is: in a cascade pass an instanced model's shape is drawn by a walk-all drawer, which
   tests each instance's world sphere against that cascade's camera record (view transform, near, far, four side
   planes), and the template sphere plays no part. It fits both cases of the run: ShadowBoard_A_01's instances
   stand inside the cascades, and MiddleMountain_A_03_UnBake's nearest instance sphere is 216 units beyond its
   own radius from the player. Run request to settle it: at 0x80071714, 0x83670354 (the walk-all drawers' flag
   test) and 0x80861464 (`draw_visible_list_loop`), log b`[D+0x38]`, b`[D+0x39]`, b`[D+0x63]`, b`[D+0x64]`,
   w`[D+0x5c]`, `[D+0x18]` and the model name of `[X+8]` (D is x1 at entry; x22 in `draw_instance_loop`), and dump
   the 0x480 bytes of VR once per distinct (b`[D+0x39]`, b`[D+0x64]`). The hits with b`[D+0x39]` == 8 are the
   cascade passes: they show which drawer runs there and give the record the instances are tested against. Tracked as A19 in [run-requests](run-requests.md).

### Recipe: instanced models, the instance set `[model+0x48]` (C unless marked)

One model can draw at several placements. X = `[model+0x48]` is its instance set:

- X+8 is the model. The instances are I = `[X+0x10]` + 8i, for i < h`[X+0x22]`.
- Each instance I has its source 3×4 at I+0x30 (translation at +0x3c, +0x4c, +0x5c), its scale at I+0x60..+0x68,
  flags h at I+0x86 (bit 6 live, bit 1 rebuild, bit 4 the LOD-cycle path, bit 10 the sphere buffer select), and a
  pointer to its world sphere (x, y, z, r) at I+0x28.

**The fill: `model_component_models_build` 0x82e78ec0, the model component** (vtable 0x84b6cd00). The component holds the actor at +0x18. It
walks the placement records of the actor's resource: rec = `[[actor+0x270]+0x120]+0x38` + i·0x30, for i <
`[[actor+0x270]+0x120]+0x30`. Each record has an id at +0, a scale at +4..+0xc, an Euler rotation at +0x10..+0x18
(radians, through sincosf) and a translation at +0x1c..+0x24. For each record (0x82e79b44..0x82e79b9c):
- the instance's 3×4 at +0x30 = the actor's rotation (actor+0x328..+0x348) × R(rec);
- its translation = actor+0x31c..+0x324 + the actor's rotation × rec.T;
- its scale = rec.S × actor+0x34c..+0x354;
- it sets I+0x86 bit 1.

The component registers its models with `cull_group_node_add` 0x80ddc350 (`[component+0x38]`, model, 1, …). That appends the node
{+0 model, +0x1c index, +0x1e 0x30 / 0x32} to the cull group `[component+0x38]` (node array +0x18 at stride 0x38;
heads +0x28, count +0x20).

**The per-frame update** in `cull_cpu_shapes` (0x8009c78c..0x8009ca2c), for each live instance:
1. When I+0x86 bit 1, X+0x70 bit 0 or model+0x12 & 0x180 holds, `model_world_matrix_set_full` 0x80828170 rebuilds I.
   It is called at 0x8009cb24 with s0 = `[model+0x60]`+0xc, x0 = I, x1 = `[model+0x60]`, x2 = X+0x40 and w3 = model+0x2fc
   bit 7. It writes:
   - the world 3×4 = I's rows × its scale;
   - the world sphere centre = that 3×4 · the model sphere's centre, stored at `[I+0x90]` (+0x80 when bit 10 is set);
   - with bit 7, the world offset (see `blocks-camera.md`).

   Otherwise the bit-4 path runs.
2. I's sphere `[I+0x28]` is folded into an AABB at X+0x74..+0x88. Then the sphere X+0x8c..+0x98 is the AABB's centre
   ((min + max) / 2) with radius half the AABB's diagonal (0x8009c9f4..0x8009ca2c), and h`[X+0x24]` = the index + 1 of the last live instance (h`[X+0x26]`, 0x8009c8c0, 0x8009c9bc). The number of
   live instances is h`[X+0x28]` (0x8009c8b8..0x8009c8c8).

**The render-view test.** For an instanced model, the render-view tests (the 0x830-byte views) use X's bounds instead
of the model's:
- the sphere test reads X+0x8c, not `[model+0x60]` (0x8009db04, 0x800a3d60, 0x800a6028);
- when h`[X+0x24]` != 0, X's AABB is tested against the view's box and planes (0x8009dcd0..0x8009de04).

**The model's cascade bits.** In the same view loop, the model's per-view word gets its cascade bits (bits 5..,
0x800a4f94) from a cascade test of its bounds, when the view word's byte +3 bit 6 is set:
- instanced: X's AABB X+0x74..+0x88 against each cascade's planes (the n-vertex), when the shadow's class
  function `[F+0x1c0]` is the default `g_84cb5920` (0x800a4e44..0x800a4fa8);
- not instanced: the sphere `[model+0x60]` against the planes, when `[F+0x1d0]` is the default `g_84cb5928`
  (0x800a4244..0x800a4398).

The per-cascade shape test above does not read X: it tests rec, which for an instanced model is the local file
sphere. The model's cascade bits limit which cascades that test covers and go into the shadow record's mask
("The shadow record" above).

**Which loop draws the instances.** `draw_occlusion_gated_b` 0x800955a0 picks one of 512 drawers from the table
0x84c304a0 (16-byte entries). The index is built from the pass's draw context D and the shape item
(0x800955c4..0x80095668):

| Index bit | Source |
|---|---|
| 0, 1, 4 | (item+0x54 & w3) bits 4, 3 and 9 |
| 2 | D+0x5c bit 8 |
| 3 | b`[[item+0x68]+0x638]`+0x58 bit 0 (when D+0x5c bit 6 is set) |
| 5 | b`[[D+0x18]+0xa]` bit 0 |
| 6, 7, 8 | D+0x5c bits 17, 16 and 18 |

- **Index bit 2 set: the visible-list drawers** (for example entry 12, `draw_visible_list_loop` 0x80861440). They
  walk the view's visible list L = `[X+0x38]` + 0x10 · b`[D+0x38]` (count at L+0, 0x28-byte entries at `[L+8]`) and
  draw entry e when `[e+0x1c]` has bit b`[D+0x63]` and (`[e+0x20]` & w4 & 0xffff) == 0 (0x80861464..0x808614cc). The
  list is the output of the per-view instance cull below.
- **Index bit 2 clear: the walk-all drawers** (entry 8, `draw_bind_object_ubo` 0x800715e0; entry 24,
  `draw_instance_loop` 0x83670280). They walk every instance of X with the draw-time test below.

Which passes set D+0x5c bit 8 is U in the code. In the HF run `verify_hf_batch10` (p1500) every hit of the draw-time
test had b`[D+0x38]` = 0 and one view record with a 90° frustum, near 0.1 and far 45: a cube-face view, not the main
camera. So the main view draws instances from the visible lists, and the walk-all drawers serve the cube faces (I,
from that capture).

**The draw-time test** (`draw_bind_object_ubo` 0x800716e8..0x8007177c; the walk-all drawers). The drawer walks the
instances I = `[X+0x10]` + 8i, i < h`[X+0x22]`, with the pass's draw context D (x1) and the mask w4. It draws I only
when:
- I+0x86 bit 0 is set;
- `[I+0x70]` has the bit b`[D+0x38]` (the pass's view index). `instance_array_alloc` 0x80ed7770 initializes it to
  0xffffffff; no other writer was found;
- `[I+0x80]` & w4 & 0xffff is 0;
- when h`[[X+8]+0x10]` bit 3 is set, I's world sphere s = `[I+0x28]` (x, y, z, r) passes the view record
  VR = `[[D+0x18]+0x18]` + b`[D+0x63]`·0x480:
  1. v = M·s.xyz + t, with M's columns at VR+0x168, +0x178, +0x188 and t at VR+0x198 (the view transform).
  2. Rejected when VR+0x228 − r > −v.z (near) or VR+0x22c < −v.z − r (far).
  3. Rejected when the max over the 4 planes (nx, ny, nz, d) at VR+0x68, +0x78, +0x88, +0x98 of (n·v − d) is ≥ r.

  Without bit 3, every live instance in the mask is drawn.

The same gate and sphere test are in the other walk-all entries (C for `draw_instance_loop`; the predecessor's scan
found the same reads in the template copies from 0x8366d820 to 0x836a83b0).

**The model flags h`[model+0x10]`.** `cull_cpu_shapes` ANDs them with its caller's flags h`[ctx+0x2a0]` (a1) into the
cull flags F (0x8009bbfc). The model constructor sets them: the halfword starts at 0x86 and gets `|= 0x38`
(0x83b08e00, 0x83b08eec in `actor_preactor_model_build` 0x83b08450, which builds every pre-actor type model; the same
inlined constructor is at 0x8051ba48, 0x809dc9a8, 0x80c7e144, 0x80df01ac and 0x811ca100). So every such model has
0xbe, as captured (0xbe and 0xfe in `verify_hf_batch10`).

| Bit | Meaning | Read at |
|---|---|---|
| 0, 1, 2 | select the model-level cull variant (table 0x84c2f838 entries 128..191) | 0x8009bd44..0x8009bda0 |
| 3 | the draw-time sphere test above; also selects the cull variant | 0x80071714, 0x8009bd3c |
| 4 | the occluder test in the view cull (model and instance level) | 0x8009df44, 0x8363c4c8 |
| 5 | the LOD count b`[model+0x17]` is used (else 1) | 0x8363c530 |
| 6 | with bit 3 and no instance set: another model-level variant | 0x8009bd50 |

### Recipe: the per-view instance cull (C unless marked)

For an instanced model, `cull_cpu_shapes` runs this once per view, in the view loop at 0x8009daf0..0x8009dea8 (two
more inlined copies of the loop are at 0x800a3d38.. and 0x800a6004..). It fills the view's visible list. The main view
draws from that list, so this is the test that removes in-view instances.

**Inputs.**
- view = a2 + 0x830·v, the cull's view array. h view+0 is the view's bit index, view+0x818 is the view's occluder O
  (may be null).
- R = `[model+0x38]`; k = b R+0x22.
- C = `[view+0x18 + 8k]`, the frustum of the view's camera record k (VR + 0x480·k + 0x60; the class is in "Recipe:
  the occluder build" below):
  - C+0x08..+0x44: 4 planes (nx, ny, nz, d), in view space;
  - C+0xa8, +0xb8, +0xc8: the view matrix rows (x, y, z, t);
  - C+0x1c8: near; C+0x1e0: 1 / tan(fovy / 2).
- The initial mask m0 (0x8009dbbc..0x8009dbf8): 3 when k == 0, else 1 << k. It also gets:
  - bit 3 when R+0x24 bit 1 and view byte +1 bit 1 are set;
  - (`[R+0x2c]` & 0xf) << 5 when (`[view+0x10]` & `[R+0x2c]`) bit 5 is set (the cascade bits);
  - 0x200 when bit 4 of the same AND is set.

  The main bits are bit k (bits 0 and 1 when k == 0).

**Step 1: the instance set's box** (0x8009dcd0..0x8009de54). When h`[X+0x24]` != 0, X's AABB (X+0x74..+0x88) is
tested against the view's box (C'+0x250..+0x264) and its 6 planes (C'+0x1f0..+0x24c, the p-vertex), C' being the same
`[view+0x18+8k]`. A failure clears the main bits of the working mask. With mask bit 3 set, `f_8356d490`(`[view+0x180]`,
min, max) tests the box against an occluder and clears bit 3 on failure (not read). When the working mask is 0 and
R+0x24 bit 2 is clear, the model is skipped for this view: its visible list stays empty.

**Step 2: each instance** (`cull_instances_view` 0x8363c470; table 0x84c2f838 entries 76..79 and 108..111 are the
same function specialized by "first view" and "last view"; entry 79 is `cull_cpu_occlusion_reader` 0x812342c0, with
the callees inlined). For each instance I with I+0x86 bit 6:

1. rec = `[I+8]` + 0x40·h`[view+0]`; rec+8 = 0.
2. Skip I unless I+0x86 bit 0 is set and `[I+0x70]` has bit h`[view+0]` (0x8363c5d8).
3. The mask m = m0 (the result of step 1 is not carried over). s = `[I+0x28]` (x, y, z, r).
4. v.z = C.row2 · s.xyz + t; rec+0x10 = v.z. rec+0xc = −(C+0x1e0 · r) / v.z, or FLT_MAX when v.z ≥ 0.
5. **Near:** culled when r − v.z < C+0x1c8.
6. **Planes:** v.x and v.y from C's rows 0 and 1. Culled when r ≤ max over the 4 planes of (n·v − d).
7. **The occluder,** only when F bit 4 is set and O != null (0x8363c4c8, 0x8363c6ec). With d0 = −v.z − r, the
   sphere's nearest depth:
   - when d0 < O+0x6a0, the instance is visible without a test;
   - else b = `cull_occluder_sphere_test`(r, d0, O, v) (below). When b bit 0 is set and (b & 6) == 0, the instance
     is culled. When b bit 0 is set and (b & 6) != 0, it is visible and rec+0x15 |= b & 6.
8. Culled means m &= ~(the main bits) (0x8363c878). Other bits of m stay, so an instance outside the main frustum
   keeps its cascade bits.
9. When m != 0: rec+8 = m; the LOD is chosen (`f_836b82e0`, writes rec+0x14; not read) and stored in the nibble of
   `[I+0x6c]` (`f_835b2190`); `cull_visible_list_add` 0x8366d170 appends {I+0x10, …, +0x1c m, +0x20 `[I+0x80]`,
   +0x26 the LOD} to the view's visible list.

A non-instanced model gets the same near, plane and occluder tests on its sphere `[model+0x60]` at model level
(0x8009dec4..0x8009df44; the occluder branch when F bit 4 is set and view+0x818 != 0).

**`cull_occluder_sphere_test` 0x834bca90 (r, d0, O, v).** O holds a depth buffer of W × H cells in view depth
(positive, in front of the camera) and a min / max pyramid over it.

| O field | Meaning |
|---|---|
| +0 w | flags; bit 1 set makes every test return "visible" |
| +0x5c0, +0x5c4 w | W, H |
| +0x5c8, +0x5cc f | near, far |
| +0x5d0, +0x5d2 h | W − 1, H − 1 |
| +0x5d4, +0x5d8 f | sx = P00 · W / 2, sy = P11 · H / 2 |
| +0x5dc, +0x5e0 f | ox = (1 − P02) · W / 2, oy = (1 − P12) · H / 2 |
| +0x668 | the cells, 8 bytes each: f +0 depth, b +7 flags; row y at +8·W·y |
| +0x6a0 f | the nearest depth in the buffer (far when the buffer is off) |
| +0x6b0 w, +0x6b8 | the pyramid cells' count and array, 0xc bytes each: f +0 min, f +4 max, b +8 flags |
| +0x6c0 w, +0x6c8 | the level count and table, 6 bytes each: h +0 the level's width, h +2 its height, h +4 its first cell |
| +0x6da sb | the top level to start from (negative: no pyramid) |
| +0x6de b | the projection kind: 0 perspective (below), 1 `f_834bc250`, 2 `f_834bc460` (not read) |

P is the 4×4 projection at O+0x3c8 (`cull_occluder_proj_setup` 0x80823e00 writes the +0x5c0..+0x5e0 fields from it).
That "min" and "max" are the pyramid's two floats is I, from the comparisons.

1. **The rectangle** (kind 0). With n = max(O+0x5c8, d0) and f = r − v.z, take a = FRECPE(f) and b = FRECPE(n). FRECPE
   is the AArch64 `frecpe` reciprocal estimate (0x834bcab8), not a division: reproduce its table to match bit for bit.
   - xmax = max(a·(v.x + r), b·(v.x + r)); xmin = min(a·(v.x − r), b·(v.x − r));
   - ymax and ymin the same with v.y.
   - x0 = max(trunc(ox + xmin·sx), 0); x1 = min(trunc(ox + xmax·sx), W − 1);
   - y0 = max((H − 1) − trunc(oy + ymax·sy), 0); y1 = min((H − 1) − trunc(oy + ymin·sy), H − 1).
2. b0 = 1 when O+0 bit 1 is clear, else 0.
3. **The pyramid,** when O+0x6da ≥ 0. For level L from O+0x6da down to 0, with shift L + 1:
   - when (y0 >> shift) > (y1 >> shift) or (x0 >> shift) > (x1 >> shift), return b0;
   - for each cell c = first(L) + Y · width(L) + X in the shifted rectangle (cell 0 when c ≥ O+0x6b0; level 0's table
     entry when L ≥ O+0x6c0), row by row:
     - d0 < c.min: return 0 (visible);
     - (c.flags & 3) != 0 or d0 ≤ c.max: go to level L − 1, or to step 4 when L == 0;
   - when every cell passes, return b0 (occluded).
4. **The cells.** When y0 > y1 or x0 > x1, return b0. For each cell in rows y0..y1 and columns x0..x1: d0 < depth
   returns 0 (visible); otherwise its flags are ORed into a. Return b0 | (a & 3) << 1.

So an instance is occluded when every covered cell's depth is ≤ the sphere's nearest depth and no covered cell has a
flag bit.

### Recipe: per-submesh selection (C unless marked)

A shape item SI whose LOD mesh has several submeshes is not always drawn as one draw. The recorder
(`render_job_record` 0x80084de0) tests each submesh's world box against the job's cull volume and draws each run of
adjacent visible submeshes as one indexed draw. This applies to every job pass, the cascades included, unless the
job's mask turns it off (step 2). Example: the curb shape of Land_HrlField_CastleGate_A_01 has a draw of submesh 0
alone (51 indices) where the whole LOD mesh has 1584.

Notation: entry = `[model+0x100]` + 0x70·h`[SI+0x18]`, S = `[entry+0]` (the bfres FSHP), mesh(L) = `[S+0x18]` +
0x38·L, n(L) = h`[mesh(L)+0x34]` (the submesh count), base(L) = n(0) + … + n(L − 1).

**Step 1: the flags on the shape item.** `model_unit_init` 0x8051cd68..0x8051ce74, per shape:
- SI+0x54 bit 0 is set when the shape has LOD meshes (b S+0x5b != 0) and SI's vfunc +0x30(SI, 0) > 1 (the default
  returns n(0); `cull_cpu_shapes` 0x800a082c reads it the same way). It also sets model+0x2fc bit 10.
- Bit 1 is set as well when the unit's parameter byte +0x1a is nonzero.
- Bit 6 is set by `f_83861bb0` (caller `f_83861b30`; context not read, U). No writer of bit 7 was found (U).

**Step 2: the job's mask** (0x80085bac..0x80085cd8). K is the job's pass key, rec its view record (rec+0..0x70 = K),
P the render context:
- h`[P+0xc]` bit 5 set: m = 0, so every shape of the job is drawn whole.
- else m = 0xc1, or 0x80 when w`[K+0x18]` bit 29 is set; m |= 2 when b`[rec+8]` == s8 b`[P+0xb]`.
- m |= 8 when w`[K+0x18]` bit 30 is set.

f = w`[SI+0x54]` & m (0x800875ac). Which passes set K+0x18 bits 29 and 30 or P+0xc bit 5 is U (run request below).

**Step 3: the path** (0x800875b0..0x80087728), after `draw_material_bind` and before the draw:
- **f & 0x51 == 0: the whole LOD mesh**, one draw (the prebuilt list `[SR+0x638]` + 0x270·L, or `f_8029fef0`(mesh,
  …, 0, n(L)) at 0x80088478). With m = 0x80 (K+0x18 bit 29) this is always the case.
- f bit 4 goes to `occl_gating_c` (0x800885f0). The mask never has bit 4, so this is unreachable from here (I).
- **f bit 1, `[SI+0x78]` != 0 and s8 b`[[SI+0x78]` + 0x18·b`[P+8]` + 0x10] == L: the precomputed list.**
  `[[SI+0x78]` + 0x18·b`[P+8]`] is a list of 6-byte entries {h start, h count, h LOD}; each entry is one draw
  (0x80087728..0x80087808). The list is built by `cull_cpu_shapes` (0x800a0880..0x800a0920, 0x800a2bb0..0x800a2c14)
  with the same run builder (step 5) against the cull view's volume, and it stores L at +0x10 (0x800a1a90). Byte
  +0x10 is set to 0xff when the shape is culled for that view (0x800a06ec).
- **f bit 7 and an occluder** (h`[P+0xc]` bit 4 set, O = `[[P+0x18]` + 0x480·b`[rec+8]` + 0x2d0] != 0,
  0x80087e14..0x800881b0): each submesh i < n(L) on its own. It is drawn when `cull_frustum_aabb` 0x80029240 (the
  same volume as step 5) passes and, when its index count ≥ w`[camera record+0x2e8]`, the box is not occluded in
  O (the cell test of `cull_occluder_sphere_test` above, applied to the box's projected rectangle; the box-to-rect
  maths at 0x80087eb0..0x80088090 is not transcribed). Whether this path merges adjacent submeshes is not read (U).
- **Otherwise (f & 0x41 != 0): the run loop** (0x80088374..0x8008844c). V = `[P+0x18]` + 0x480·b`[rec+8]` + 0x2f0
  (the camera record of the job's view or cascade index; the index is not clamped here). Cursor c = {next 0, start,
  count}. While `cull_submesh_next_visible`(entry, &c, V, L) returns 1, draw one run:
  - T = `[mesh(L)+0]`, the submesh table, 8 bytes each: w offset (bytes into the index buffer), w index count;
  - first = c.start, last = c.start + c.count − 1;
  - indices = T[last].count + ((T[last].offset − T[first].offset) >> shift), shift = w`[mesh(L)+0x28]` & 0x3f (the
    index format's log2 size);
  - `draw_elements_instanced`(cmd, prim `[mesh(L)+0x24]`, format `[mesh(L)+0x28]`, address of buffer
    `[mesh(L)+0x10]` + T[first].offset, indices, base vertex `[mesh(L)+0x30]`, 1, 1).

  So a run is one contiguous index range, and runs come in ascending submesh order.

**Step 4: the world boxes** (`submesh_boxes_world_update` 0x800acd20 (entry, matrix buffer, L)). Box i of LOD L is at
`[entry+0x40]` + (base(L) + i)·0x20: min vec4 at +0, max vec4 at +0x10.
- It runs only when `[entry+0x40]` != 0 and b S+0x5a == 0 (a rigid shape; for a skinned shape the boxes are not
  written here, and what they hold is U).
- The local box comes from the FSHP's bounding array `[S+0x38]`, 0x18 bytes each (centre vec3, half extent vec3),
  index base(L) + L + i: each LOD has n(L) + 1 boundings, the last one being the whole mesh's.
- M = `[[mb+0x20]` + 0x40·h`[S+0x54]`] (the shape's bone matrix, the same as the sphere's): centre' = M·(c, 1);
  half' = |M|·e (the absolute values of M's 3×3 part, per row); min = centre' − half', max = centre' + half', all
  four components (w is 1 ± 0 for an affine M).
- Callers: `cull_cpu_shapes` 0x8009cad0 and 0x8009d5b8 (all LODs L < S+0x5b), `model_shape_spheres_update`
  0x835b97a0, `f_831e65d0`, `f_800ac970`. They run it next to `shape_sphere_world_update`, under the same conditions
  (model+0x12 bit 9 set), and only when SI+0x54 & 0x41 != 0. When model+0x2fc bit 8 is set they then add the cell
  offset model+0x2d0..+0x2d8 to min and max.

**Step 5: `cull_submesh_next_visible` 0x800a8120 (entry, c, V, L).** Returns 0 when L ≥ b S+0x5b.
1. c.start = c.next. From there, skip culled submeshes (c.start increases). When none is visible, c.next = n(L) + 1
   and return 0.
2. At the first visible submesh j: c.next = j + 1. Extend while c.next < n(L) and submesh c.next is visible
   (c.next++). Stop at the first culled one (c.next stays on it). c.count = c.next − c.start; return 1.

A box is culled when:
- w`[V+0xe4]` != 0 and the box is outside V's AABB (V+0 min, V+0x10 max, vec4): any box max < V min or V max < box
  min, per component, x, y, z, w; or
- for any plane k < w`[V+0xe0]` (planes at V+0x20 + 0x20·k: vec4 p at +0, float d at +0x10): p·q + d > 0, where q
  takes the box min in each component where p ≥ 0, else the box max (the point of the box most inside the plane).
  So "outside" is the positive side.

Who fills V (the camera record's +0x2f0) is not read (U); that it is the job camera's frustum, and for a cascade job
the cascade's light volume, is I.

**Can per-submesh selection change which fragment wins a pixel?** For a rigid shape, the box is a bound of the
submesh's vertices transformed by the shape's matrix (step 4), and the test is conservative (a box is dropped only
when it is entirely on the outside of one plane or outside the AABB). So a skipped submesh has no triangle inside V,
and when V is the rasterized frustum, drawing the whole mesh adds only triangles that are clipped: no pixel changes (I,
from the code above). The run order keeps the mesh's index order, so ties under equal depth and blending order
within the mesh are unchanged. The exceptions (all I):
- V is not exactly the rasterized frustum (a tighter or older volume, or a different far plane); the precomputed list
  uses the cull view's volume, not the job's.
- The job clamps depth instead of clipping at near/far (a shadow map with depth clamp): a skipped submesh behind the
  near plane would have written clamped depth.
- The boxes are stale or unset: a skinned shape (S+0x5a != 0), or a model moved without model+0x12 bit 9.
- The occluder path skips occluded submeshes, which lose the depth test anyway unless O is stale.

For the curb (a rigid static shape, main view) this means the split draw alone does not change pixels; a pixel
difference there comes from elsewhere unless the run below shows one of the exceptions.

**Run request** (not done). On a frame with the CastleGate curb in view (`verify_hf_batch19` place):
1. For the curb's SI: w`[SI+0x54]`, `[SI+0x78]` and its entry for b`[P+8]`, and the boxes `[entry+0x40]` for LOD 0.
2. For each job call that draws it: K, w`[K+0x18]`, h`[P+0xc]`, b`[P+0xb]`, b`[P+8]`, b`[rec+8]`, the mask
   (w`[sp+0xa4]`), and the volume V (V+0..+0xe8).
3. Compare V's planes with the job camera's view-projection, and the skipped submeshes' triangles against V. Tracked as A21 in [run-requests](run-requests.md).

### Recipe: the occluder build (C unless marked)

Each view has its own occluder O. It is rebuilt every frame from a GPU depth grid of an earlier frame, reprojected
into the current camera.

**Where O lives.** `job_calc_runner` 0x800998a0 handles each view's data block vd = `[L+0x138]` + 0x5548·v (L is the
model scene's list object, the one `modelwalk` logs):
- O = vd+0x608. VR = `[vd+0x18]` are the view's camera records (0x480 bytes each, vd+0x10 of them); the frustum of
  record k is F = VR + 0x480·k + 0x60.
- When L+0x3b14 bit 16 is set, the runner stores O into VR+0x2d0 of records 0..2; otherwise it stores null
  (0x80099c0c..0x80099cf0). The writer of that bit is U.
- `cull_view_setup` 0x807cd670 fills the cull's view: h view+0 = b vd+8, `[view+0x18+8k]` = F of record k, and
  view+0x818 = `[VR+0x2d0]` (0x807cda50). So every view gets its occluder while that bit is set.
- DBX = `[[L+0x1b70]+0x10]` + 0x53d8·v + 0x1c0 is the view's agl::utl::DepthBufferEx.

**The frustum class F** (0x270 bytes, vtable `g_84ca49f8`+0x10; `frustum_from_projection` 0x80360a60 and
`frustum_corners_set` 0x80361370 fill it). The camera record of the instance cull (C above) is one of these.

| F offset | Contents |
|---|---|
| +0x08..+0x44 | 4 side planes (n, d) in view space |
| +0x48, +0x54, +0x60, +0x6c | the near corners in view space: (L, B), (L, T), (R, T), (R, B), each (x·n, y·n, −n) |
| +0x78, +0x84, +0x90, +0x9c | the far corners, the same order, at −f |
| +0xa8..+0xd4 | the view matrix, 3 rows of (x, y, z, t) |
| +0xd8..+0x104 | its inverse, 3 rows |
| +0x148..+0x184 | the projection, 4 rows |
| +0x188..+0x1c4 | its inverse |
| +0x1c8, +0x1cc, +0x1d0, +0x1d4 | near n, far f, fovy, aspect |
| +0x1dc, +0x1e0, +0x1e4 | tan(fovy / 2), its reciprocal, 1 / (f − n) |
| +0x1e8, +0x1ec | the projection offset (ox, oy) |
| +0x1f0..+0x24c, +0x250..+0x264 | 6 world planes; the world AABB of the corners |

With t = tan(fovy / 2): T = t·(1 + 2·oy), B = −t·(1 − 2·oy), L = −t·aspect·(1 − 2·ox), R = t·aspect·(1 + 2·ox)
(0x80361370..0x803613dc; that the fourth float argument is t is I).

**Step 1: the grid** (`report_reader_a` 0x80365f00). DBX has two GPU result slots of 0x3970 bytes; a slot's stamp is
the word at +0x1540 and the frame counter is DBX+0x18. The reader takes slot b`[DBX+0x13]` when its stamp is
counter − 1; otherwise the other slot when its stamp is counter − 2; otherwise the grid is invalid (DBX+0x10 bit 1
clear). So the grid is one or two frames old. It copies:
- slot+0x00..+0x3f to DBX+0x2ce0: the producer's near (+0), far (+4), aspect (+8) and, at DBX+0x2d18, fovy; the
  offset pair at DBX+0x2cf0;
- slot+0x40..+0x6f to DBX+0x2d20: the producer's view matrix (3 rows); slot+0xa0.. to DBX+0x2d80: its projection;
- the cells, 8 bytes each from slot+0x240, to `[DBX+0x2cd8]`. The grid is GW × GH = w`[DBX+0x37bc]` × w`[DBX+0x37c0]`
  (32 × 18 by the pool layout). A cell's float at +4 is g: |g| is the cell's depth as a fraction of the producer's
  near..far range, and g < 0 is a flag.

`f_804e61f0` then copies the view's current frustum (VR+0x60) to DBX+0x2f50.

**Step 2: the two cameras** (`cull_grid_occluder` 0x80822260). With an invalid grid it clears O+0 bit 0 and goes
to step 3. Otherwise it sets bit 0 and builds the producer frustum A at O+0x10 from the grid's header
(`frustum_from_projection`(near, far, fovy, aspect, A, projection, offset)), with the header's view matrix and its
inverse (`mtx34_inverse`). It stores |g| in the float array `[O+0x650]` and (g < 0) in the byte array `[O+0x658]`, and
(GW, GH) at O+0x510.

**Step 3: `cull_cpu_objects` 0x808226e0 (O, DBX+0x2f50).**

1. When (O+0 & 0x21) != 1 (no valid grid, or bit 5): O+0x6a0 = O+0x6a4 = the current far, O+0x6a8 = 0, and nothing
   else changes. Every sphere test then answers "visible" (d0 < O+0x6a0).
2. The current frustum is copied to B = O+0x280.
3. Once, when O+0 bit 7 is set (then cleared): the pyramid's level table (0x808238e8..0x808239c0). pw and ph start
   as the powers of two ≥ W and ≥ H. When pw > 3 or ph > 3, repeat: (cw, ch) = (pw, ph); pw = cw / 2; ph = ch / 2;
   append the level {width pw, height ph, first cell = the sum of the earlier levels' pw·ph}; stop when cw ≤ 7 and
   ch ≤ 7. O+0x6d8 is the level count.
4. All W × H cells are zeroed (depth 0, mask 0, flags 0). Level 0's pyramid cells are set to (−1, −1, flags 0).
5. `cull_occluder_proj_setup` 0x80823e00 runs for A (the grid's GW × GH, into O+0x4f0) and for B (O's W × H, into
   O+0x5a0). For a frustum and a size (NX, NY) it makes:
   - per column i: xn0 = the near plane's x at i / NX, xn1 at (i + 1) / NX (from L to R), and xf0, xf1 the same on
     the far plane;
   - per row j (row 0 is the top): yn0 = the near plane's y at 1 − j / NY, yn1 at 1 − (j + 1) / NY (from B to T), and
     yf0, yf1 on the far plane;
   - the pixel fields of O+0x5c0..+0x5e0 (the table above).
6. The constants (0x8082296c..0x808229d8), with nB and fB the current near and far, nA and fA the producer's:
   - zgate = O+0x678 when ≥ 0, else nB;
   - zflag = O+0x674 when ≥ 0, else nB;
   - zfloor = O+0x670 when ≥ 0 and O+0 bit 14 is set, else nB;
   - thick = O+0x680 / (fA − nA) when O+0x680 ≥ 0 (the division is skipped when fA ≤ nA), else 1;
   - sub = b O+0x6dd, the subsamples per cell side; Ws = W·sub, Hs = H·sub; m = O+0x67c.
7. The transform. T = (B's view matrix) × (A's inverse view), as 3×4. X, Y and Q are rows 0, 1 and 3 of B's
   projection applied to T (rows of 4), and Z is T's row 2.
8. **Each grid cell** (column i, row j, g = `[O+0x650]`[i + GW·j]):
   - Take two fractions, u ∈ {g, g + thick}. For each, the depth is D = nA + u·(fA − nA), and the four corners are
     p = (x, y, −D) with x ∈ {xn0 + u·(xf0 − xn0), xn1 + u·(xf1 − xn1)} and y the same from the row. That gives 8
     points in the producer's view space.
   - For each point: q = Q·p, sx = X·p / q, sy = Y·p / q, z = −Z·p. Keep the min and max of sx, sy and z over the
     8 points.
   - When g ≥ 1 (0x80822bd4), sx and sy are computed the same way, but zmin = zmax = fB.
   - Skip the cell when zmin < zgate.
   - fl = ((O+0 >> 12) & 2 when zmin ≤ zflag, else 0) | ((O+0 >> 12) & 3 when the cell's g was negative).
   - dw = max(zfloor, zmax).
   - The subsample rectangle, with c(v, hi) = 0 when v < 0, else min(v, hi), truncated:
     - x0 = c(m + Ws·(sxmin + 1)/2, Ws − 1); x1 = c(−m + Ws·(sxmax + 1)/2, Ws − 1);
     - y0 = Hs − 1 − c(Hs·(symax + 1)/2 − m, Hs − 1); y1 = Hs − 1 − c(m + Hs·(symin + 1)/2, Hs − 1).
   - For every subsample (x, y) in x0..x1 × y0..y1: the O cell (x / sub, y / sub) gets mask bit
     (x mod sub) + sub·(y mod sub) (the halfword at cell+4), flags |= fl, and depth = max(depth, dw).
     (With sub > 1 and O+0 bit 11 the code fills whole cells first; the result is the same, I.)
9. **Each O cell** (0x80823548..0x80823668). full = all sub² mask bits set.
   - full: when depth ≥ 0.999·fB (the float at 0x83e60ac4), flags |= 1;
   - not full: flags |= 2 and depth = fB.

   Then O+0x6a0 and O+0x6a4 take the min and max depth over all cells, O+0x6a8 the OR of the flags, and the level 0
   pyramid cell (x >> 1, y >> 1) takes the min, the max and the OR. An entry at −1 is replaced by the first value.
10. Each higher level takes the min, max and OR of its four children in the level below; a child with a negative
    min or max is ignored (0x808236f0..0x80823838).
11. O+0x6da = min(O+0x6d8, b O+0x6d9) − 1.

So a cell's depth is the far side of the nearest-surface slab that covers it completely, a cell that the grid does
not cover completely never occludes, and flag bits 0 and 1 (far, uncovered) make the sphere test answer "visible".

**What a sample needs.** O's configuration (O+0 flags, W, H, +0x670..+0x680, +0x6d9, +0x6dd) has no writer read yet;
take it from the capture's O dump. The grid's cells and header are GPU output of an earlier frame: history state,
a captured input until the zoo runs the grid passes itself.

## Open questions

- **The terrain.** No terrain program draws into a cascade in any capture (C, the drawlogs). The codes of programs
  54, 48, 24 and terrain_zonly 2 occur only in 1920×1080 passes in sample_kokiri_day, sample_hyrulefield_child,
  sample_dekutree, s28_dekutree, sample_kakariko_child and verify_hf_batch. The code that leaves the terrain out of the
  shadow pass is not read.
- **Bakeable.** The zoo keeps Bakeable actors and the terrain out of the cascades, as the Kokiri capture shows (I).
  The Kokiri tunnel shows the rule is incomplete near the camera (see "The Kokiri tunnel" above). The code that
  applies it is not found: `f_805d7660` parses it into a local nothing reads; `f_83b12ea0` sets placement
  info +0x70 bit 0, which goes to actor creation (`f_80c1ba50` → `f_83b072b0` / `f_83b01540`). No reader in
  `f_805134c0`, `f_80511b90`, `f_805100d0`, `f_8051f560` or the cull. Next lead: the model unit's +0x88 flags
  (IsBakeCaster 0x80000) and the static-shadow bit clear at 0x80514944..0x80514b04.
- **The occluder's inputs.** The GPU passes that write the depth grid and what a cell's depth is (the max or the
  min over the cell): `pass_occlusion_depth` 0x802ad740, `job_occlusion_grid_dispatch` 0x8067c310,
  `pass_occlusion_grid_gather`. The writers of O's configuration and of L+0x3b14 bit 16. The writer of D+0x5c bit 8
  (which passes draw from the visible lists). The cull caller's flags h`[ctx+0x2a0]`. The LOD choice `f_836b82e0`.
  The orthographic branches (`f_8035bf10`, the sphere test's kinds 1 and 2).
- **Mask A over Link.** The game's A is 0 over Link's pixels; Link is not in either static map. Not read.
- **The static box fit** when `IsEnableAutoCalcSDShadowAABB` is set (SageRoom, ZoraDomain_Child).
- **Cascade raster state.** The depth compare op, polygon offset and depth clamp of the cascade draws are I. The
  drawlog does not log them.
- **Degenerate fits.** `f_80733be0` has branches for sinG near 0 (the light along the view); not read.
- **The mask's normal reconstruction** (three cross products in the IR) is the remaining error of the emulation
  (`work/handover/tools/shadow_mask_emu.py`).
- **SSAO.** The packing function of the Detect block (I: from `gsys/ModelSceneShadowParam` SSAO, visitor
  `f_83502460`); cSpiralTurns (9·2π) has no param.
- **Hyrule Field's foliage forest** never enters a cascade or the zonly pass (`foliage_forest_draw` 0x82c01af0 returns
  in passes 1 and 8, C). The Blade drawer draws in cascades 0 and 1 but not 2 (0x801a3d88).
