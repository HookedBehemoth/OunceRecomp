# Environment and lights at the seam

Game logic picks the env set, keeps the clock and the weather, and blends the palettes. hr makes the environment words and
the adapted exposure itself ([responsibility](../responsibility.md)). How the engine code works is in
[gsys: environment](../../../libs/docs/gsys-environment.md) and [gsys: lights](../../../libs/docs/gsys-lights.md). Marks
are in the [seam overview](README.md#conventions).

## The env set: loading and switching

An env set is one row of a scene's env file: a name and one parameter object per type (`gsys::EnvSetParam`).

**Loading (C).** `model_scenes_boot_create` 0x80e55a50 makes two model scenes: Main (index 0, file `GameScene`, first set
`Master_Field`) and UI (index 1, no file, set `UI`). `model_scene_create` 0x80c7aa20 loads
`Env/GameScene.Nin_Ounce_NVN2.genvb`, builds the sets into E = S+0x1c8, finds the first by name
(`env_set_find_by_name` 0x80c7b0c0) and applies it.

**Apply (C).** `env_set_apply` 0x80c7b590(E, set, reset, data set d): D = `[E+0x670]` + 0x6e0·d; row R = `[D+0x538]` + 0x278·set
(R+0 used, R+8 name). Each of the 64 env objects `[D+0x300+8k]` takes `[R+0x60+8k]` (virtuals +0x70, +0x80, +0x90,
+0x78). A transition object `[R+0x260]` may run instead (U). D+0x588 = set. With reset, `f_80c7b330` runs before and
`f_80c7b510` after.

| Caller | When | Scene, set |
|---|---|---|
| `model_scene_create` 0x80c7aebc | scene creation | the first set |
| `wm_env_scene_apply` 0x803eda78 | first apply after a WorldParam is selected | Main, by name from virtual +0x178 (U which field), reset |
| `seq_apply_env_set_exec` 0x832db328 | event command SeqExecuteApplyEnvSet | by name, no reset; releases 64 env objects first |
| `seq_apply_env_set_ui_exec` 0x83bcbe84 | the second class | UI, reset when the name changes |
| `env_file_reload_poll` 0x8035cdec | a timer (I: development) | the active set |

`wm_mgr_update` 0x803ec480 selects the WorldParam first (`wm_world_param_select` 0x803edb40: `[wm+0x9a8]`, or the override at
wm+0x3898). It applies the environment at 0x803ecf78 when bit 2 of b`[wm+0x4d1]` is set.

**Where hr takes it (C):** at 0x80c7b624 in `env_set_apply` (x21 = E, w20 = set, w23 = reset, w19 = d, x26 = R): the set's name and
its 64 parameter objects. Equivalent for Main: look the name up in hr's own copy of `GameScene.genvb`.
STOPGAP(shadow-prepass-host) is the ShadowPrePass object's four words.

## Time of day, weather and the palette blend

Once per frame, in the job `wm_mgr_update_job` 0x803ec2a0 (C unless marked):

1. **Requests.** Game logic writes wishes (HoldWmSet*, ExecuteWmSet*, OneShotWmSet*) into the block wm+0xde8 +
   0x11a0·w`[wm+0x3128]` under wm+0x490. The update flips the index and reads the other block.
2. **Input.** `scene_env_wm_input_build` 0x803eb170 takes the clock (`[env+0xd48]`) and the WorldParam's sun fields.
3. **Blend state.** `scene_env_wm_update` 0x803ce120 hands a palette request to `wm_palette_select_update` 0x803d2930
   (P = W+0x60): loads the next palette into P+0x18 (base P+0x10), steps the weight P+0x28c by request +0x710 × a rate
   (table 0x83f382ec), and keeps a second request at P+0x170. I: which field is the weather. It also writes the clock
   W+0x864, the sun W+0xb2c, EV, the cloud scroll and the wind W+0x12ac.
4. **Values.** No palette is stored blended: every reader calls the getter (`gsys::SceneEnvValues::Get`).
5. **Hand-over.** `scene_env_wm_apply` 0x803da7d0(W, Q) writes the engine scene: exposure, white balance, sun, hour, fog.

**Whose:** the game's are the palette values, the clock and the sun vector. Ours are EV' and everything the apply derives.

**hr runs it** (`hr/world_env_port.cpp`). Block `EB_WORLD_ENV_IN` carries the update's inputs and the palettes' values. hr runs
`gsys::WorldEnv::Update` each frame and `gsys::WorldEnv::Apply` on its scene copy; the engine's results are check values. Still the
game's: the palettes' values (the getters' results), the input build 0x803eb170 and the palette resources.

## The palette getters

**Where hr takes the environment (C).** The entry of `scene_env_wm_apply` 0x803da7d0, x0 = W, once a frame on the game thread;
hr calls the game's getters on W+0x60. They take the mutex P+0x28 themselves and need that thread. The getters are
+0x38 scalar (`env_palette_value_get` 0x80478a60), +0x48 colour (0x803e3ca0), +0x30 flag (0x803e7840). The field names come
from the visitor `scene_env_palette_fields_visit` 0x834552c0 (inherit byte palette+0x24d + k). Modes: 0 linear, 4 log.

| Value index | Field | Offset | Mode |
|---|---|---|---|
| 0, 1, 2 | ExposureValue, ExposureShadowCorrect, ExposureBakeLightCorrect | +0x10c, +0x108, +0xfc | 0 |
| 3, 4 | ExposureBakeLightMin / MaxLuminance | | |
| 6 | BgDifIntensity | +0x70 | 4 |
| 7–0xa | CharaLightIntensity, SubCharaLightIntensity, FieldObjCharaLightIntensity, AddSpecLightIntensity | | |
| 0xb | SpecularIntensity | | |
| 0xc, 0xd, 0xe | DirectionalLightBounceScale, SkyLightBounceScale, SkyLightAdhocScale | +0xb8, +0x1f4, +0x1f0 | 0 |
| 0xf, 0x12–0x17 | SkyCubeMapCoef (mode 5), VolumeFogMainLightScale, ProbeBakeLight, ProbeSkyLight, ProbeBounce, DynamicLightScale, another VolumeFog light scale | | 0 |
| 0x2e, 0x2f | WhiteBalanceTemperature (clamped), Tint | +0x23c, +0x240 | 0 |
| 0x30, 0x31, 0x32 | BloomClampedLuminance, BloomThreshold, BloomIntensity | +0x78, +0x84, +0x80 | 0 |
| 0x37–0x3a | Caustics* (0x39 CausticsShadowAffectedRatio), SSRIntensityScale | | |
| 0x3c–0x3e | SkyRParam rayleigh_amplifier, mie_symmetrical, mie_amplifier | +0x200, +0x1fc, +0x1f8 | 4, 0, 0 |
| 0x43–0x47 | SfParam near, far, density, attenuation, horizontal | | 0 |
| 0x48, 0x49, 0x4b | CloudShadowRate, DepthShdowStrength, LocalDepthShadowBlurWidth | | |
| 0x4d, 0x4e, 0x53 | FogStart, FogEnd, CubeMapFogDensityScale | | 0 |
| 0x4f, 0x50, 0x51 | AfParam_attenuationForGrd, ForSky, AmbientIntensity | +0x54, +0x58 | 0 |
| 0x5e, 0x74, 0x7e, 0x81 | RainExposureRate, HemiLightIntensity, HumidityWetRatio, SfParam_oppositionscale | +0x160, +0x14c, +0x150, +0x178 | 0, 4, 0, 0 |
| 0x7f, 0x80 | LocalDepthShadowDgnAoRatio, PlayerAoScale | | |

0x1b..0x2c read the fog layers (inherit bytes +0x26d, +0x26f).

| Colour or flag | Field |
|---|---|
| colour 5 | BgDifColor, or the colour of BgDifTemperature when BgDifUseTemperature (+0x60, +0x74) |
| 0x3b | SkySunColor × SkySunColorIntensity, or the sun's with SkySunColorNoUse (+0x204) |
| 0x4c, 0x52 | FogColor (+0x114), CubeMapAmbientColor (+0x9c; also the exposure object +0x3a8, env 0x460) |
| 0x6b–0x71, 0x72, 0x73, 0x76–0x79 | SkyArbitraryColor*, HemiLightColorTop / Bottom (+0x13c, +0x12c), EffectCloudColor0..3 |
| flag 0x75 | HemiLightIsEnableExposureLink (+0x245): ambient × 2^−EV' |
| 0x10, 0x11, 0x18, 0x19 | VolumeFogIsEnabled (+0x249), DisableScatterFog, EnableFog1, EnableFog2 |
| 0x4a, 0x7a | LocalDepthShadowOverwrite, IsExposureLow |

**Words (C).** W+0x6b0 EV', +0x6b4 EV, +0x6bc 2^−EV', +0xb2c..+0xb34 the light vector, +0x8a4 its least elevation, +0x2ec
the weight, +0x2f0 the cloud scroll, +0x12ac the wind, +0x864 the clock, +0xb5c the sky's clock blend. The rendering mode is
`[[g_84c9e740]]`+0x2e5 (STOPGAP(mirror-rendering-mode)). hr's sun travel is −normalize(W+0xb2c, max(W+0xb30, sin W+0x8a4),
W+0xb34). Fog sets: for each flag on, `env_volume_fog_set_fill` 0x803da300 (0x803db7f4, 0x803db84c). WorldParam: the entry
of `wm_world_param_select` gets the path `Work/WorldMgr/WorldParam/<name>.game__wm__WorldParam.gyml`.

Not handed over: the volume fog's run-time state (STOPGAP(mirror-fog-state)), its areas and the height map
(STOPGAP(mirror-fog-areas)).

## Lights from game logic

| Producer | What sets it | Entry point | What hr needs | Mark |
|---|---|---|---|---|
| Light classes | data: PointLightRig, SpotLightRig, MaskedSpotLightRig, PlaneLightRig, LocationalLightRig, Projector, registered by `f_80fba530` (0x80fba140..) | env object sets (`aglenv` files, EnvSetName) | the scene's env set file and the object set | C, I for files |
| A light on an actor | ActorInfo HasLightRigBone (byte +0x69), `LocationalLightRigSetting` (0x8068b470) | a game component lists the actor's lights at +0x40 | per light: object, bone | I |
| Switched by game logic | ExecuteChemicalSetLightSourceOn | `light_component_set_on` | the on bit | C |
| Colour over the day | `LightTimeTable` (0x80d83d30) | not read | the table and the clock | I |
| Cloud shadow projector | palette CloudShadowOnOff; ExecuteWmSetCloudShadowPos, ...OffForTimeline | the request block: `f_834723b0`(x, y, wm) (bit 1, +0x18, +0x1c); `f_83474560` (bit 22: off; `f_834745c0` its opposite) | flags and position | C |

- **On / off.** `light_component_set_on` 0x82dfa2c0(component, on, index or −1) sets bit 0 of b`[O+0x2f0]` and bit 1 of
  w`[O+0x48]`. Callers: `f_82685250` and `f_82750f10`. hr takes (O, on) at 0x82dfa31c.
- **Per frame, the player.** `light_component_player_update` 0x82dfa480 sets bit 4 of w`[O+0x268]` (I: visibility or shadow).
- **Creation and bone follow (U).** `LocationalLightRigSetting`: LocationalLightRigName +0x30, IsDrive +0x28, Color +0x40.
  Find the creator from `f_80fba4f0`. Until then hr loads the rigs as data and treats every actor rig as on.

## Model lighting inputs

| Input | Where | What hr takes |
|---|---|---|
| The probe folder | `f_80fd2c00` entry, from `f_80845540` at 0x80845bd4 | `[x1]` = `Bake/Probe/Scene/<map>` |
| The probe position | 0x80840638 (`[[g_84c9f3e0]]` +0x98, +0x30(0)) | x0 (x, y), x1 (z); NaN is none |
| The bake grid's position | 0x8083fc9c, the same call | the bake files' reference (x, z) |
| A shape user param | `shape_user_param_write` 0x800a8ae0 entry | index 6: the probe slot; index n = `[[g_84ca75f0]+0x120]`: the bake words |
| A probe point | `probe_points_set` 0x82d03360 entry | the slot's point, from `model_probe_point_update` 0x8050e1d4 |
| A pre-actor's bake words | `f_83b0dcd0` entry | `[x1]`, `[x1+4]` for record I |

Stand-ins: STOPGAP(probe-slot-owner), STOPGAP(bake-stream-base), STOPGAP(bake-load-order): hr's slot order must match the
game's. A unit is the ModelUnit itself; an instance takes its unit's slot, point and words.

## Open questions

- Which WorldParam field virtual +0x178 gives, and the env set switch on entering a building.
- Which palette request field is the weather; the palettes' name field.
- A light rig's fields beyond the on bit (constructor 0x836c2170), and `f_82750f10`.
