# gsys: environment

This part turns the world's state (time, weather, palette) into the numbers that the shaders read: the environment
block, the sky, the exposure and the volume fog. Game logic picks the state; that side is described in
[docs/graphics/seam/environment-and-lights.md](../../docs/graphics/seam/environment-and-lights.md). Lights, probes and
environment cubes are in [gsys-lights.md](gsys-lights.md).

Marks are explained in the [index](README.md#marks-and-addresses). "env 0x..." is an offset in the environment block.

## Types and entry points

- `UpdateSceneEnv` ([gsys_Env.h](../include/gsys/gsys_Env.h)): the main update, once per view and frame. `RmScene` is
  the scene's state. `RmItem` is one view's copy of what the shaders read: item +X is env +X + 0x1f0.
- `ModelSceneEnvParam`, `GameBancParam`, `SceneShadowSetting`: the parameter files it reads.
- `ApplySceneRenderingMode`, `ApplySceneBancShadowSetting`: the stage's settings ([shadows](gsys-shadows.md)).
- `SetExposureEnv`: stores the exposure and the words made from it.
- `SceneEnvValues`, `EnvOverrideValues`, `EnvWorldParams` ([gsys_EnvValues.h](../include/gsys/gsys_EnvValues.h)): reads one
  palette value by its index and blends two palettes.
- `SceneEnvValues::GetColor` and `GetVector`, `EnvOverrideValues` (the override settings), `FillVolumeFogSet`,
  `CalcColorTemperature` and `CharaLightUpdater` ([gsys_EnvPalette.h](../include/gsys/gsys_EnvPalette.h)): what the
  scene takes from its palette.
- `SceneShadingAnalyzer` ([gsys_SceneShadingAnalyzer.h](../include/gsys/gsys_SceneShadingAnalyzer.h)): reads back the
  light sums that the GPU made, and averages them for the exposure.
- `WriteSkyDimsBlock`, `UpdateSkyAtmosphere` ([gsys_SkyAtmosphere.h](../include/gsys/gsys_SkyAtmosphere.h)): the sky's
  blocks.
- `UpdateVolumeFog`, `PackVolumeFogRecord` ([gsys_VolumeFog.h](../include/gsys/gsys_VolumeFog.h)) and `VolumeFogArea`:
  the fog's blocks.
- `EnvUniformBlock`: the environment block of a pipeline. `GraphicsVolume`
  ([gsys_VolumeFlags.h](../include/gsys/gsys_VolumeFlags.h)): a volume's eight flags and its lead sound directivity.
- `CalcHeightMapWords` ([gsys_HeightMap.h](../include/gsys/gsys_HeightMap.h)): the height map's two words per layer.
- `EnvClusterViewBlocks` ([gsys_EnvViewBlocks.h](../include/gsys/gsys_EnvViewBlocks.h)): cameras of small views (mirrors
  and others). `WorldMgr::SelectStageWorld`: the world that the stage names.

## What runs in a frame

1. `wm_mgr_update` 0x803ec480 (game code) picks the palettes, moves the clock and writes the result into `RmScene`
   (`scene_env_wm_apply` 0x803da7d0). Values come from `SceneEnvValues::Get`.
2. `SceneShadingAnalyzer::Update` averages the last frames' light sums. `EnvWorldParams::GetExposure` makes the adapted
   exposure EV' from them.
3. `UpdateSceneEnv` fills each view's item, the shadow words, the sky copy, the height map words, the light clusters'
   blocks and the water's blocks.
4. `UpdateVolumeFog` fills the fog's scene context.
5. The first draw that binds the environment block copies the item into it (`ubo_env_block_write` 0x808a3050).
6. GPU passes make the sky table, the fog volumes and the light sums (engine code).

Steps 2 and 4 against 3: the order is I. The rest is C from the calls.

## Facts the code does not show

**Two exposures.** EV comes from the palette. EV' follows what the GPU measured. Env 0x380..0x38c hold 2^−EV, 2^−EV',
their ratio and EV'. The light is scaled by 2^−EV'. The ratio is fed back into sum B, so the game needs several frames
to settle.

**What the three sums measure.** Each is 16 × 16 samples of the screen. A: how much of the picture the sun reaches.
B: the brightness of the baked light. C: how many samples a depth mask marks. The average lengths are the three
`...RatioSmoothingFrameNum` of `SceneShadingAnalyzerParam` (15 frames in the file).

**Scale of sum A.** `scaleA` is min(main light intensity, 1), written by `UpdateSceneEnv`. While lightning flickers,
the main light's intensity gets a random term (game code).

**The ground colour never reaches the sky.** SkyParam's `GroundColor` is overwritten with black by
`ApplySceneRenderingMode`. Its alpha is 1 in modes 1 and 6, else 0. The main sky and the cube sky both get it.

**The sky's static values come from another file.** `sky_static_param_from_wm` 0x83470d00 (game code) sets both skies'
base heights, Mie coefficient and Mie symmetry from `WmGlobalParam` (palette indices 0x3f..0x42), not from SkyParam.
The cube sky takes the main sky's Rayleigh coefficients. Only the main sky is bound to the SkyParam file.

**Water fog colours.** Env 0x350 is the fog of one water type. The captures hold the `Fishing` entry of
`Default.game__gfx__ModelSceneEnvParam`. Why that entry is used is U. Env 0x2d0 is a table of two words per water type
(`RmItem::lightSlots`).

**Rain.** `RainFallIntensity` is in no file, so it takes the class default 0.2 (C).

**Caustics clock.** It adds about one per frame and is reset at 9e7 with the default file, so it never wraps in play.
The stage can replace the cycle and the direction (`GameBancParam::GetCausticsOverride`).

**The wind clock** adds speed × step / 120 and starts over at 10000.

**Cloud shadow fade.** A stage that sets neither field gets 0 and 0, so env 0x3d4 is infinite (the Deku Tree).

**The hour.** Env 0x2a0 is the clock in hours, 0x2a4 in days. All seven samples were taken at noon.

**Light blend.** Env 0x480 is a direction between the main light's and `dir_add_spec`'s. `lightDirectionBlend`
(scene +0x1530) has no known writer; the fields have 0 and the Deku Tree is in the mode that skips the blend.

**Fog wind and clock** are sums over all earlier frames. A capture must carry them. So is the z power: it steps by a
rate each frame unless WorldParam gives a constant one.

**Fog history.** The history bit is off when the camera moved more than 5 units, when words +0x200 changed, or on the
first frame.

**Fog values without a file.** VolumeFogEndDistance is 200 by default (C, the Deku Tree). Start 1 is I.

**Volume flags.** The eight flags are named `Volume0` to `Volume7` and found by hash. Env 0x440 is 0 with Volume3, else
1 with Volume1, else a scene bit. Env 0x444 is Volume0 and not Volume2. Both were 1 in every capture.

**System textures** are bound by slot, not by sampler name. Slot 26 (`gsys_user2`) is the scene's height map for far
models and for the water, or a black texture when the stage has none.

## Still engine code

| Function | Job |
|---|---|
| `scene_env_wm_update` 0x803ce120, `scene_env_wm_apply` 0x803da7d0, `scene_env_wm_input_build` 0x803eb170 | the world manager's update (game code) |
| `env_palette_value_get` 0x80478a60, `env_palette_color_get` 0x803e3ca0, `env_palette_flag_get` 0x803e7840, the mixed palettes' color getters 0x803e2a70 and 0x803e1d90 | a palette's values |
| 0x83431d30, 0x83440f80, 0x8064a130 | an override setting's number and blend type, a curve's value |
| `f_803e9130` | the wind into the scene |
| `ubo_env_block_write` 0x808a3050, `env_light_set_fill` 0x8049c200 | the block's light members, the light set |
| `exposure_pass_sum_a` 0x80293f10, `_b` 0x80294720, `_c` 0x802b69c0 | the GPU sums |
| `sky_lut_set_construct` 0x80cfc060, `sky_param_list_apply` 0x80f04250, the sky passes, `sky_bake_on_demand` 0x83519420, `sky_model_draw` 0x802b9490, | the sky (tests: Zora's Domain, the Water Temple, rain, dawn) |
| `pass_fog_water` 0x8028b110, `pass_fluid_fog` 0x80295650, `pass_fog_type3` 0x802a54e0, the fog volumes | fog drawing |
| `scene_height_map_load` 0x80843bd0, `system_texture_table_write` 0x80667d20 | textures |

What these do is in [blocks-environment](../../docs/graphics/blocks-environment.md),
[palette-chain](../../docs/graphics/palette-chain.md), [sky](../../docs/graphics/sky.md) and
[fog](../../docs/graphics/fog.md).

## Addresses

- `scene_env_procedural_update` 0x80494700, `scene_env_procedural_lights` 0x80493480, rendering mode 0x80ea2840,
  stage settings 0x80839fc0, exposure 0x803e16a0.
- Values 0x803da5b0 and 0x803e57d0, adjusted 0x803d94b0, blend types 0x803e7020. Colors 0x803e2380 and 0x803f1e40, vectors
  0x83440280 and 0x803ccba0, the override settings' vectors of two 0x803ccd70 and integers 0x803d3db0, one setting's flags
  0x803dfcd0, integers 0x83431a50, values 0x83431d30, vectors 0x83434450 and 0x83434840, colors 0x803f2130, fog set 0x803da300, temperature 0x831fa050, character lights 0x803dfa90
  and 0x803e5420. Analyzer 0x80357060.
- Sky blocks 0x8049a0c0. Fog 0x80491580, 0x803b1910, 0x803b1a20. Volume 0x80b021e0.
