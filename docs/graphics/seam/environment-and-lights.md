# Environment and lights at the seam

Game logic picks the env set, keeps the clock and the weather, and blends the palettes. The engine side:
[gsys: environment](../../../libs/docs/gsys-environment.md), [gsys: lights](../../../libs/docs/gsys-lights.md). Marks:
[overview](README.md#conventions).

## The env set: loading and switching

An env set is a row of a scene's env file. `model_scenes_boot_create` 0x80e55a50 makes the scenes Main (`GameScene`, first
set `Master_Field`) and UI (set `UI`). `env_set_apply` 0x80c7b590 is the one place that applies a set (C):

| Caller | When |
|---|---|
| `model_scene_create` 0x80c7aa20 | scene creation, the first set |
| `gsys::World::Apply` 0x803eda78 | first apply after a WorldParam is selected; by a name whose field is U |
| `seq_apply_env_set_exec` 0x832db150, `seq_apply_env_set_ui_exec` | the event command SeqExecuteApplyEnvSet |
| `env_file_reload_poll` 0x8035cdec | development (I) |

## Time of day, weather and the palette blend

Once per frame, in `wm_mgr_update_job` 0x803ec2a0 (C): game logic's wishes (HoldWmSet*, ExecuteWmSet*, OneShotWmSet*) are
read from a double-buffered block; `gsys::WorldEnv::UpdateOfGame` 0x803ce120 steps the palettes, the clock, the sun and the wind;
`scene_env_wm_apply` 0x803da7d0 writes the engine's scene.

- libs runs the frame around them (`gsys::WorldMgr::Update`, `gsys::World::UpdateEnv`). It has both (`gsys::WorldEnv::Update`,
  `Apply`) as well, but neither is connected: the game runs them.
- No palette is stored blended: every reader calls the getters, which blend and take the mutex P+0x28 themselves. The value
  indices are in `gsys_EnvValues.h`.
- Open: which request field is the weather.

## Lights from game logic

Light rigs are data: env object sets (`aglenv` files) and an actor's `LocationalLightRigSetting`. Game logic switches a
light with `light_component_set_on` 0x82dfa2c0 (ExecuteChemicalSetLightSourceOn). Open: who creates an actor's lights and
makes them follow the bone (start from `f_80fba4f0`).
