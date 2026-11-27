# Environment and lights at the seam

Game logic owns the env set choice, the clock, the weather and the blended palette values. hr derives the
environment words and the adapted exposure itself ([responsibility](../responsibility.md)). This page lists where
game logic hands each over. Marks are in the [seam overview](README.md#conventions).

## The env set: loading and switching

An env set is one row of a scene's env file: a name and one parameter object per environment type (the
`gsys::EnvSetParam` field visitor `f_8357e250` names them: AreaEnv, Bloom, DoF, ColorCorrect, LightMap, Shadow,
ShadowPrePass, Light, Sky, Cloud, AutoExposure, HDRCompose and others). The env sets live on the scene, not on a
global.

**Loading (C).** `model_scenes_boot_create` 0x80e55a50 makes the two model scenes at boot, each through
`model_scene_create` 0x80c7aa20(mgr = `[g_84c9e880]`, args); `model_scene_create_args_init` 0x8338f5a0 fills args.

| Scene | Index args+0xc | Name args+0x48 | Env file args+0x78 | First env set args+0xa8 |
|---|---|---|---|---|
| Main | 0 | `Main` | `GameScene` | `Master_Field` |
| UI | 1 | `UI` | empty (no file) | `UI` |

`model_scene_create` makes the scene S (`f_80c7bbb0`, stored at entry +0 of `[mgr+0x58]`, 0x60 bytes per index). With
a file name it loads `Env/GameScene.Nin_Ounce_NVN2.genvb` (formats `%s.%s.genvb`, `Env/%s`; `f_80c7b180`) and builds
the env sets into the env manager E = S+0x1c8 (`f_80c772a0`, `f_80c7b220`). It then finds the first set by name
(`env_set_find_by_name` 0x80c7b0c0) and applies it (`env_set_apply`(E, index, 1, 0), 0x80c7aebc).

**The apply call (C).** `env_set_apply` 0x80c7b590(E, set, reset, data set d):

- The data set D = `[E+0x670]` + 0x6e0·d (count `[E+0x668]`, out of range takes 0); the set row R = `[D+0x538]` +
  0x278·set (count `[D+0x530]`, out of range takes 0). Byte R+0 marks a used row; R+8 is its name.
- Unless the row has a transition object `[R+0x260]` with b`[R+0x270]` ≠ 1 (then that object's virtual +0 runs
  instead; U), each of the 64 env object slots k takes the row's parameters: the object O = `[D+0x300+8k]` gets P =
  `[R+0x60+8k]` through its virtuals +0x70, +0x80, +0x90(O, P, D+0x6b0) and +0x78, and E+0x688+8k = P.
- With `[R+0x140]` set, the engine scene's `[[E+0x18]+0x3b68]`+0xb80 virtual +0x50 takes a value from it (U).
- D+0x588 = set: the active set index. `[E+0x890]`'s listener is called with (`[E+0x18]`, set, d); E+0x898 counts the
  applies. `[E+0x18]` is `[S+0x1e0]`, the engine scene.
- With reset bit 0 set, `f_80c7b330` runs before and `f_80c7b510`(S) after.

**Who switches the set (C unless marked).** `env_set_apply` has five callers:

| Caller | When | Scene | Set |
|---|---|---|---|
| `model_scene_create` 0x80c7aebc | scene creation | the new scene | args+0xa8 by name, reset 1 |
| `wm_env_scene_apply` 0x803eda78 | the WorldMgr's first apply after it selects a WorldParam (wm env +0xd60 == 1, +8 bits 4 and 8) | Main (`[[g_84eb50a8]+0x58]` entry 0) | by name, from the wm env's virtual +0x178 (U: which WorldParam field), reset 1 |
| `seq_apply_env_set_exec` 0x832db328 | the event command SeqExecuteApplyEnvSet (params: ModelSceneType +0x28, EnvSetName +0x30; `f_80bda7c0`) | the scene of ModelSceneType | by name, reset 0; first it releases the scene's 64 env objects at S+0x850 and sets bit 0 of w`[[S+0x1e0]+0x3580]` and h`[[S+0x1e0]+0x33bc]` |
| `seq_apply_env_set_ui_exec` 0x83bcbe84 | the same command's second class (EnvSetName +0x28) | UI (`[[g_84c9e880]+0x58]`) | by name, reset = the name differs from the active set's |
| `env_file_reload_poll` 0x8035cdec | a timer: reloads the env file and re-applies the active index | that scene | D+0x588 (I: a development reload) |

`wm_mgr_update` 0x803ec480 (the WorldMgr's update, run by the job `wm_mgr_update_job` 0x803ec2a0 that `f_80b24350`
installs; thread and stage U) selects the WorldParam first: `wm_world_param_select` 0x803edb40(wm, name = wm+0x9a8,
or the override at wm+0x3898 when w`[wm+0x38d4]` ≥ 0) loads
`Work/WorldMgr/WorldParam/<name>.game__wm__WorldParam.gyml` when the name changes and makes the wm env object
`[wm+0x578]`. `wm_env_scene_apply` 0x803ed930(`[wm+0x578]`, frame input) is called at 0x803ecf78 when bit 2 of
b`[wm+0x4d1]` is set.

**Where hr takes it (C).** `env_set_apply` at 0x80c7b624 (the store of D+0x588): x21 = E, w20 = set, w23 = reset, w19
= d, x24 = D, x26 = R. hr takes the scene (S = E − 0x1c8; Main is entry 0 of `[[g_84eb50a8]+0x58]`), the set's name
(R+8) and its row R. From R, hr reads the 64 parameter objects (R+0x60+8k) by type: ShadowPrePass gives the four
`aglshpp` parameters (`STOPGAP(shadow-prepass-host)`), Sky the sky file, Light the `aglenv` light set. Simpler and
equivalent for the Main scene: hr keeps the name and looks the row up in its own copy of `GameScene.genvb` (Ours to
load per [responsibility](../responsibility.md)).

## Time of day, weather and the palette blend

The WorldMgr (`game::wm`, game code) blends the palettes, keeps the clock and the sun, and writes the results into
the engine scene once per frame. The engine does not blend (C unless marked).

The chain, once per frame, in `wm_mgr_update` 0x803ec480(wm = `[g_84c9e898]` (`[g_84e9eab0]` in the cloud shadow
row below), frame), in the job `wm_mgr_update_job`:

1. **The request block.** Game logic writes its wishes into the request block wm+0xde8 + 0x11a0·w`[wm+0x3128]`, under
   the mutex wm+0x490. The writers are the timeline and flowchart actions (the `HoldWmSet*`, `ExecuteWmSet*` and
   `OneShotWmSet*` strings: EnvPalette, FixedEnvPalette, EnvPaletteAreaUnique, Weather, the transitions, the cloud
   shadow; `world_set_time` 0x834722d0 is in the same family). `wm_mgr_update` flips w`[wm+0x3128]` (0x803ec5d0) and
   reads the other block, Q = wm+0xde8 + 0x11a0·(1 − w`[wm+0x3128]`).
2. **The input.** `scene_env_wm_input_build` 0x803eb170(`[wm+0x578]`, frame input, Q) builds the wm input on its
   stack. It takes the clock t (seconds, input +0x14) from the clock object `[env+0xd48]` (word +0x28, or +0x58)
   ([palette-chain](../palette-chain.md)) and the WorldParam's sun fields. It then calls `scene_env_wm_update`(W =
   `[wm+0x578]`+0x10, input, Q).
3. **The blend state.** `scene_env_wm_update` 0x803ce120 builds a palette request (sp+0x178) from Q and the input,
   and hands it to `wm_palette_select_update` 0x803d2930(P = W+0x60, request) at 0x803ce6a0, which:
   - loads the requested palette by name (`f_81209810`; name at request +0x18, its hash at +0x10) into P+0x18, with
     P+0x10 the base;
   - keeps a second requested palette (request +0x130 / +0x138) at P+0x170..;
   - steps the weight P+0x28c towards 1 by request +0x710 × a rate from the table 0x83f382ec (index request +0x248,
     or the constant 0x83e60fb4 when bit 0 of request +0x71c is set);
   - resets the weight to 0 or 1 when the name is unchanged or the transition is off (request +0x714 < 0).

   I: which request field is the weather and which the time table's palette. The strings name a Bluesky / Cloudy
   time table per world (`ResEnvPaletteTimeTable`) and weather influence params (`ResWeatherInfluenceParam`).
   `scene_env_wm_update` also writes the clock W+0x864 (from input +0x14), the sun vector W+0xb2c..+0xb34
   ([palette-chain](../palette-chain.md)), EV and 2^−EV (W+0x6b4, +0x6c0), the cloud scroll
   (`env_cloud_scroll_update`, W+0x2f0) and the wind (W+0x12ac.., that is `[wm+0x578]`+0x12bc, 8 words, read by
   `vegetation_ctx_update`).
4. **The blended value.** No pass stores a blended palette. Every reader calls `scene_env_value_get` 0x803da5b0(P,
   index, 0) or `scene_env_color_get` 0x803e2380 under the mutex P+0x28. It reads palette A = `[P+0x20]` (else
   `[P+0x10]`) and palette B = `[P+0x18]`, each through the palette's virtual +0x38, and mixes them by w = P+0x28c.
   The mix depends on the index (`f_803e7020`): mode 0 is A + w·(B − A), mode 2 steps at w > 0.5, and mode 4 mixes in
   log space. Indices 0x56, 0x57, 0x65 and 0x66 read B only; 0x5b reads the base only.
5. **The hand-over to the engine.** `wm_env_scene_apply` → `scene_env_wm_apply` 0x803da7d0(W, Q), under the mutex W+8,
   writes the engine scene E = `[[g_84c9e740]]+0x1e8`: the exposure words (`exposure_env_set`); the white balance
   (`[E+0xc68]`+0xc0/+0xc4); `[E+0xca8]`+0x208 / +0x248 from palette values 0x7c / 0x7d; the main light direction
   `[E+0xc98]`+0x6c0 = −normalize(W+0xb2c..); the hour E+0xeb4; the global fog param set and the volume fog bytes.
   `sky_static_param_from_wm` 0x83470d00(W) fills the sky's static parameters from palette values. These four
   functions are the readers of the blend: `scene_env_wm_apply`, `scene_env_wm_update`, `env_volume_fog_set_fill`
   and `sky_static_param_from_wm`.

**What is whose** ([responsibility](../responsibility.md)):

- **The Game's:** the palette values (the getters above), the clock (W+0x864) and the sun vector (W+0xb2c).
- **Ours:** EV' (W+0x6b0, the adapted exposure) and everything `scene_env_wm_apply` derives into E (the block
  words). EV' is computed in `scene_env_wm_update` (`scene_env_value_adjusted` index 0xd), on the game side of the
  line.

## The palette getters

**Where hr takes the environment (C for the site).** The entry of `scene_env_wm_apply` 0x803da7d0, x0 = W, in the
WorldMgr job, once a frame on the game thread. At that point the frame's blend state is final. hr calls the game's
getters on W+0x60 itself, and the flag the way the apply reads it, and copies the words of the wm update. The getters
take the mutex P+0x28 themselves; hr must call them on that thread, or copy the values out there. That thread is also
the only one that changes the palettes, so the flag call at 0x75 does not take the mutex W+0x88 that the apply takes
around it.

**Index to field (C).** The getters are the palette class's virtuals: +0x38 the scalar `env_palette_value_get`
0x80478a60, +0x48 the colour `env_palette_color_get` 0x803e3ca0, and +0x30 the flag `env_palette_flag_get` 0x803e7840.
Each case of their switches tests one field's inherit byte (palette+0x24d + k) before it reads the field. The field
visitor `scene_env_palette_fields_visit` 0x834552c0 names each field's getter, and that getter tests the same byte, so
the byte joins the index to the name. The mix mode is the value `f_803e7020`(index) returns, read from the game's own
mode table. In the mode column, 0 is A + w·(B − A) and 4 mixes in log2 space.

| Kind | Index | Field | Offset | Mode | hr's use |
|---|---|---|---|---|---|
| value | 0 | ExposureValue | +0x10c | 0 | `ev` (the log only; EV and EV' come from W) |
| value | 1 | ExposureShadowCorrect | +0x108 | 0 | `adaptation` |
| value | 2 | ExposureBakeLightCorrect | +0xfc | 0 | `adaptation` |
| value | 6 | BgDifIntensity | +0x70 | 4 | `sun_intensity` |
| value | 7 / 8 / 9 / 0xa | CharaLightIntensity / SubCharaLightIntensity / FieldObjCharaLightIntensity / AddSpecLightIntensity (inherit bytes +0x257..+0x25a; the visitor's getters `f_83457540`, `f_834576f0`, `f_834578a0`, `f_83457a50`) | | | the light set (`apply_lights`; HF: 0, 0, 0.5, 0.4) |
| value | 0xc | DirectionalLightBounceScale | +0xb8 | 0 | env 0x220 |
| value | 0xd | SkyLightBounceScale | +0x1f4 | 0 | env 0x224 |
| value | 0xe | SkyLightAdhocScale | +0x1f0 | 0 | `sky_adhoc` |
| value | 0x2e | WhiteBalanceTemperature (clamped by the getter) | +0x23c | 0 | tonemap rows |
| value | 0x2f | WhiteBalanceTint | +0x240 | 0 | tonemap rows |
| value | 0x30 | BloomClampedLuminance | +0x78 | 0 | bloom |
| value | 0x31 | BloomThreshold | +0x84 | 0 | bloom |
| value | 0x32 | BloomIntensity | +0x80 | 0 | bloom |
| value | 0xf | SkyCubeMapCoef | | 5 | the sky (`SkyValues`) |
| value | 0x12 | VolumeFogMainLightScale | | 0 | the volume fog |
| value | 0x13..0x16 | VolumeFogProbeBakeLightScale, ProbeSkyLightScale, ProbeBounceLightScale, DynamicLightScale | | 0 | the volume fog |
| value | 0x3c / 0x3d / 0x3e | SkyRParam_rayleigh_amplifier / mie_symmetrical / mie_amplifier | +0x200 / +0x1fc / +0x1f8 | 4 / 0 / 0 | the sky |
| value | 0x43..0x47 | SfParam_near / far / density / attenuation / horizontal | | 0 | the sky |
| value | 0x4d / 0x4e | FogStart / FogEnd | | 0 | the sky |
| value | 0x53 | CubeMapFogDensityScale | | 0 | the sky |
| value | 0x81 | SfParam_oppositionscale | +0x178 | 0 | the sky |
| value | 0x4f / 0x50 | AfParam_attenuationForGrd / ForSky | +0x54 / +0x58 | 0 | `af_grd`, `af_sky` |
| value | 0x5e | RainExposureRate | +0x160 | 0 | env 0x370 |
| value | 0x74 | HemiLightIntensity | +0x14c | 4 | the hemisphere ambient |
| value | 0x7e | HumidityWetRatio | +0x150 | 0 | env 0x374 |
| colour | 5 | BgDifColor, or the colour of BgDifTemperature (`math_color_temperature_to_rgb`) when BgDifUseTemperature | +0x60 / +0x74 | | `sun_color` |
| colour | 0x3b | SkySunColor × SkySunColorIntensity (BgDifColor × BgDifIntensity with SkySunColorNoUse) | +0x204 | | the sky's sun |
| colour | 0x6b..0x71 | SkyArbitraryColor* | | | the sky |
| colour | 0x4c | FogColor | +0x114 | | `fog_color` |
| colour | 0x52 | CubeMapAmbientColor | +0x9c | | env 0x460 (`cube_ambient`; the apply also stores it in the exposure object +0x3a8) |
| colour | 0x72 / 0x73 | HemiLightColorTop / Bottom | +0x13c / +0x12c | | the hemisphere ambient |
| flag | 0x75 | HemiLightIsEnableExposureLink | +0x245 | B only | the ambient × 2^−EV' (W+0x6bc), 0x803dac1c |
| flag | 0x10 / 0x11 | VolumeFogIsEnabled / VolumeFogDisableScatterFog | +0x249 (0x11) | | the volume fog; the sky fog's clear flags |
| flag | 0x18 / 0x19 | VolumeFogEnableFog1 / 2 | | | the volume fog's two sets |

Other indices, for later work:

- Scalars: 3 / 4 ExposureBakeLightMin / MaxLuminance, 0xb SpecularIntensity, 0x17 (a VolumeFog* light scale), 0x37 /
  0x38 / 0x39 Caustics*, 0x3a SSRIntensityScale, 0x48 CloudShadowRate, 0x49 DepthShdowStrength, 0x4b
  LocalDepthShadowBlurWidth, 0x51 AmbientIntensity and 0x7f / 0x80 LocalDepthShadowDgnAoRatio / PlayerAoScale.
  Indices 0x1b..0x2c read the fog layer objects (inherit bytes +0x26d / +0x26f).
- Colours: 0x76..0x79 EffectCloudColor0..3.
- Flags: 0x4a LocalDepthShadowOverwrite and 0x7a IsExposureLow.

**The words (C).** W+0x6b0 EV', W+0x6b4 EV, W+0x6bc 2^−EV' (`scene_env_wm_update`'s), W+0xb2c..+0xb34 the light
vector, W+0x8a4 its least elevation, W+0x2ec the weight, W+0x2f0 the cloud scroll, W+0x12ac the wind, W+0x864 the
clock and W+0xb5c the sky's clock blend (the sky's +0x860). The rendering mode is the engine scene's byte
`[[g_84c9e740]]`+0x2e5 (`STOPGAP(mirror-rendering-mode)`). hr's sun travel is −normalize(W+0xb2c, max(W+0xb30, sin
W+0x8a4), W+0xb34), the apply's main light direction.

**The fog sets (C).** For each set whose flag (0x18, 0x19) is on, the apply calls `env_volume_fog_set_fill`
0x803da300 (W, set, index) at 0x803db7f4 / 0x803db84c. The set starts from the apply's stack defaults
(`hr::VolumeFogSet`). The 0x74 bytes of both sets follow the words.

**The WorldParam (C).** The entry of `wm_world_param_select` 0x803edb40 gets the file's path,
`Work/WorldMgr/WorldParam/<name>.game__wm__WorldParam.gyml`, once a frame. hr loads that WorldParam once per name for
the volume fog's distances, noise and resolution scale.

**Not handed over yet:** the volume fog's run-time state (`STOPGAP(mirror-fog-state)`), the VolumeFogArea records and
the height map (`STOPGAP(mirror-fog-areas)`).

## Lights from game logic

C unless marked.

| Producer | What sets it | Entry point | What hr needs | Mark |
|---|---|---|---|---|
| Light classes | Data. The classes are registered by name with a constructor and a size through `f_80fba530`: PointLightRig (0x570 bytes) and its LightObj (0x360), SpotLightRig, MaskedSpotLightRig, PlaneLightRig, LocationalLightRig, Projector (0x80fba140..0x80fba7f0) | the env object sets: `gsys__EnvObjSetParam` (0x80db2610), files of type "aglenv" / "aglenvset" (0x80cf6440, 0x80cf7eb0), named per scene by "EnvSetName" / "UIEnvSetName" (0x8083b770); the object names come from `agl/EnvObjMgrParam/Main` ([blocks-environment](../blocks-environment.md)) | the scene's env set file and the object set: hr can load both itself | C for the registration, I for the files |
| A light that follows an actor | the actor's data: ActorInfo "HasLightRigBone" (0x805ca930), `game__gfx__LocationalLightRigSetting` (0x8068b470) with "LocationalLightRigName" (0x80c6d210) | a game component holds the actor's light objects in a list at component+0x40 | per light: its object, the bone it follows | I |
| A light switched by game logic | the AI action "ExecuteChemicalSetLightSourceOn" (input "Active") | `light_component_set_on` (below) | the on / off bit per light object | C |
| A light's colour over the day | `game__gfx__LightTimeTable` (0x80d83d30, 0x80b373d0) | not read | the table (a parameter file) and the clock | I |
| The cloud shadow projector | the world manager, by time and weather (palette "CloudShadowOnOff"); timeline actions "ExecuteWmSetCloudShadowPos" and "ExecuteWmSetCloudShadowOffForTimeline" | the world manager's request block: wm = `[g_84e9eab0]`, block wm+0xde8 + 0x11a0·w`[wm+0x3128]` under the mutex wm+0x490. `f_834723b0`(x, y, wm) sets flag bit 1 and the position at +0x18 / +0x1c; `f_83474560` sets flag bit 22 (off), `f_834745c0` is its counterpart | the request block's cloud shadow flags and position; the projection maths is in [shadows](../shadows.md) | C |

- **On / off.** `light_component_set_on` 0x82dfa2c0(component, on, index or −1) sets bit 0 of b`[O+0x2f0]` and bit 1
  of w`[O+0x48]` (dirty) for each light object O of the component's list (component+0x40, node +0x10 = O). It has two
  callers: the AI action ExecuteChemicalSetLightSourceOn (`f_82685250`) and `f_82750f10` (via `f_82750ec0`). hr takes
  (O, on) at the store at 0x82dfa31c (x8 = O, w9 = the new byte).
- **Per frame, the player.** `light_component_player_update` 0x82dfa480 (from `actor_player_calc` at +0x1184) sets
  bit 4 of w`[O+0x268]` on every light of the player's list when the player state asks for it, and marks them dirty.
  I: a visibility or shadow flag, from the state bits it tests (`[[actor+0x270]+0x460]`, +0x2b0).
- **Creation (U).** The rig classes are registered by name (`f_80fba530`; LocationalLightRig at `f_80fba4f0`). An
  actor names its rig in `game__gfx__LocationalLightRigSetting` (LocationalLightRigName +0x30, IsDrive +0x28, Color
  +0x40; field visitor `f_80c6d210`). Its ActorInfo has HasLightRigBone (byte +0x69 of the row,
  `actor_info_row_parse` 0x805cae4c). The call that creates the rig's objects into component+0x40 is not found.
- **Bone follow (U).** The update that writes a light's position from the bone is not found. The world position of O
  and its reader are U. Find it from the LocationalLightRig class's constructor (registered at `f_80fba4f0`) and its
  vtable. Until then, hr loads the rigs as data (Ours by [responsibility](../responsibility.md) row 11) and treats
  every actor rig as on unless the store above says otherwise.

## Model lighting inputs

The baked light probes, each model's probe point and the model bakes come from these calls (C). hr streams the probe
and bake files itself; the positions and the per-model words are the game's.

| Input | Where | What hr takes |
|---|---|---|
| The probe folder | `f_80fd2c00` entry, from `f_80845540` under `bake_scene_stream_update` 0x8083fba0 (at 0x80845bd4) | `[x1]`, the path `Bake/Probe/Scene/<map>`; hr loads the map's probes once per folder (`hr::Probes`) |
| The probe streaming's position | 0x80840638 in `bake_scene_stream_update`, after MapQuery `[[g_84c9f3e0]]` vfunc +0x98, then +0x30(0) | x0 (x, y), x1 (z); NaN x is none. The probes load for it |
| The bake grid's position | 0x8083fc9c, the same call in the grid mode | The bake files' reference (x, z) (`hr::Bake::Stream`); hr loads the files again when its 125-unit cell changes |
| A shape user param | `shape_user_param_write` 0x800a8ae0 entry (unit, index, 16 bytes) | Index 6 is the probe slot {slot, 0, 0, 0} (`model_probe_point_update` 0x8050d9f0). Index n = `[[g_84ca75f0]+0x120]` is the bake words {0, c4 +0x84, c4 +0x88, 0} (`shape_bake_words_set` 0x83b0e050, `shape_bake_words_reset` 0x83b0dc10) |
| A probe point | `probe_points_set` 0x82d03360 entry (manager, slot, point) | The slot's point (x, y, z), stamped each frame by `model_probe_point_update` at 0x8050e1d4 |
| A pre-actor instance's bake words | `f_83b0dcd0` entry (I, words) | The two words `[x1]`, `[x1+4]` for the instance record I, written at index n of its buffer |

The unit of `shape_user_param_write` is the ModelUnit itself (the RTTI cast of `model_probe_point_update` returns the
object). An instance takes its unit's slot, the slot's point and its unit's bake words; a pre-actor instance takes the
words of its record. Related stand-ins: `STOPGAP(probe-slot-owner)`, `STOPGAP(bake-stream-base)` and
`STOPGAP(bake-load-order)`: the words select records by the game's slots, so hr's slot order must match the game's.
The bake's WorldAabbMin / Max and IsEnableBakeTextureLOD come from the GameBancParam chain (`load_map`).

## Open questions

- Which WorldParam field `wm_env_scene_apply` reads through virtual +0x178, and the env set switches on entering a
  building.
- Which palette request field is the weather; the palettes' name field.
- A light rig's fields beyond the on bit (one rig class: constructor 0x836c2170), its creation and bone-follow
  update; `f_82750f10`.
