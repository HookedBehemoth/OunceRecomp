# Remaining engine code

What `libs/` still lacks of the engine is listed per area in the "Still engine code" section of each page in `libs/docs/`.
This page keeps what those sections do not name, and the count of what the effect files use.

- Read at `1c2ddf63` (2026-12-02), rechecked against libs at the trim. **Size** is the number of instructions from the call
  data of `tools/re/re`. **Guess** marks what was not checked in the code.
- What libs still calls in the game each frame is in [remaining-calls](remaining-calls.md); libs' weak stand-ins are found with
  `rg '__attribute__\(\(weak\)\)' libs` (the weak check of the build, `ounce/builder/src/weakcheck.rs`, checks the ones the module uses).

## Functions not in libs

| Function | Size | What it does | Note |
|---|---|---|---|
| `0x8045fd50` | 89 | Looks an entry up by name and queues the object | Likely an event, not a palette or parameter; called once, from `scene_env_wm_apply` |
| `0x803d4840` | 1,759 | Player side of the environment (called by `actor_player_calc`) | Game logic |
| `0x832c4c40`, `0x803e9130`, `player_param_env_words_set` 0x80a634d0 | 6,387, 525, 33 | Player and wind words, and their writers | Game logic: keep as input |
| `bake_stream_candidates_sort` 0x80842640 | 1,173 | Sort of the bake candidates (std::sort) | A std::sort in libs is enough |
| `0x80845540`, `0x80841fb0`, `probe_stream_level_update` 0x80841840 | 526, 213, 159 | Bake file loading steps, light probe level update | With `bake_scene_stream_update` ([gsys-lights](../../../libs/docs/gsys-lights.md)) |
| `gpu_calc_block_create` 0x80c5c5a0 | 1,082 | Creates the light probe blocks | Set-up |
| `scene_banc_shadow_setting_apply` 0x80839fc0 | 361 | Applies a stage's shadow settings | 25 tiny getters |
| `terrain_scene_load` 0x80b0c4e0, `tera_scene_init` 0x80a38800, `tera_scene_ctor` 0x80a31e80, `0x80a320e0`, `tera_residency_nodes_change` 0x80a3a6a0 | 585, 1,065, 152, 1,104, 333 | Terrain scene set-up and the residency's node requests | Not found in libs by address; libs has the end of `terrain_scene_load` (`tera_SceneList.h`). See [tera](../../../libs/docs/tera.md) |
| `0x801a7a60`, `0x801a5d00` | 1,625, 250 | Bind a foliage mesh draw record and its draw settings | Empty weak stand-ins in `gsys_Foliage.cpp` (`BindMeshDrawRecord`, `BindMeshDrawSettings`) |
| `cull_gpu_lists_reset` 0x80361c80, `report_reader_b` 0x80362ff0 | 1,241, 435 | Reset every GPU cull list and read the counts | `games/oot/patches/cull_lists.c` puts the records in Vulkan's layout here |
| `cull_object_b_frame` 0x80586fd0 | 639 | Cull object b's frame step (the grass cut read) | The grass cut goes back to game logic ([answers](answers.md)) |
| `foliage_actor_contacts_update` 0x8058cb20 | 2,468 | Player and actor contacts pushed to the foliage | Game logic, called from `player_movement` |
| `job_list_build_b` 0x80c7bd00 and its callees `0x809ca980`, `0x808269d0`, `0x809cf1d0`, `0x80ddd1b0`, `scene_stages_init` 0x80ec3c70, `model_group_create` 0x809dcd00 | 2,420 and about 2,100 | Build of the render jobs, the pipeline and its modules | Set-up, 54 calls in many modules |
| `0x80520a20` | 638 | An effect module's per-frame step: reads an actor's models, writes tables of its own | Its only pointer (0x84b3a180) is in the effect library's tables; it writes no material. Whether an effect file uses the module is not checked |
| `texres_request` 0x805c5ca0, `texres_register_file` 0x83ad27c0, `0x809ef1e0`, `texres_release` 0x80517d80, `texdata_create` 0x80798d00, the name locks 0x8079b260 and 0x8079cbd0 | 1,322, 462, 385, 380, 470, 572, 592 | Texture resources by name | They stay the game's; the renderer takes the textures through `texdata.c` and `assets.c` |
| `0x803fbc80`, `0x8071fa60` | 591, 1,676 | Build a resource's file path (string tables, guess) | libs has its own `ResolveParamPath` (`gsys_ResourcePath.cpp`) |
| `0x83bb56e0` | 467 | Loads animation event files (strings "AnimationEvent/%s.baev") | Not picture code (guess) |
| `0x83b06a60`, `0x83b0d8c0`, `0x83b0ea10`, `0x83b0ef50` | 187, 211, 334, 168 | Pre-actor: are the resources loaded, the model side, its bake entry bind | Callees of `actor_preactor_render_update` (`game_PreActorRenderer.cpp`) |
| `0x83bf4030`, `0x83bf3ad0`, `0x80715430` | 435, 342, 328 | Pre-actor load steps | Resource loading |
| `0x800b34d0` | 514 | Game expressions (operators) | Game logic: script values |
| `dynres_a` 0x8034dac0, `view_bias_table_update` 0x807ce270, `job_calc_once_a` 0x800ad2b0, `0x807f6960` | 1,255, 238, 356, 572 | The frame's jobs, the view bias table, the effects' single calc, the dynamic resolution update | `dynres_a` is one of the 7 copies of the view block update ([hooks](hooks.md)) |
| `dynres_gpu_timing_read` 0x8034f440 | 285 | Reads the GPU timing | Dead: no reads at 60 fps in Kokiri or the market |
| `group_calc_job` 0x835afcb0 | 28 | Group calc job: animations, nodes | Game logic: the pose crosses the seam here ([models](models.md)) |

Ported but run by no test: `gsys_SceneActors.cpp`, `gsys_SceneActorFades.cpp`, `gsys_WaterVolumeUpdate.cpp`,
`0x803521d0` with `0x8034bb40` (`gsys_LightElements.cpp`), `0x83572370` (`gsys_GpuDebug.cpp`), `0x831e4400`
(`gsys_ShadowBoxes.cpp`).

The environment update has a bigger parent: `scene_env_wm_apply` (5,272) reads what `scene_env_wm_update` (4,120) wrote.
Both read palettes. Whether the second is game logic is a choice, not a fact in the code.

## What the effect files use

Counted on 2026-12-02 by reading all 1,432 `Effect/*.vsetb.byml.zs` files with `tools/dump/ptcl.py` (none failed): every
channel and every module or renderer name in 6,888 effect sets with 23,797 emitters. A count is the number of uses, then
(of files).

**Channel kinds.** The owners' 10.9 million channels are all constants. Of the 125 kinds the engine has, files use:

- constants: kinds 0 to 2, 3 to 12, 13 to 34, 40 and 47 to 49, and 50 (empty);
- curves, only for values of an emitter or a particle: 69 (float, 23,608), 75 (float2, 141), 81 (float3, 51,203),
  108 (int, 73);
- 80 (pick from a list with a random number, 1,598).

Curves read the emitter's time (input 3), the particle's age (5) or its life (8). Int curves read only the time. Every
used curve has 2 to 21 keys. **The other kinds are not needed.**

Curve functions: the files name 61 of them for the emitter's time, and libs has all 61. They name more for the particle's
age (40), its life (51) and for picking (6). libs only finds those that are also used for time. A curve by age or life is
never in the list that the CPU updates each frame (`IsAnimated`). Not checked: whether other CPU code calls one.

**Renderers.** Vfx2Particle 21,723 (1,397), LightRenderer 1,758 (525), HistoricalStripe2 184 (43), VolumeRenderer 68 (33),
RadialBlur 48 (25), HistoricalStripe1 16 (11). StripeConnection: none.

**Modules.** Every emitter has: Acceleration, BasicChannels, CustomParticleChannels, EmitterMatrixPerParticle,
EmitterTransform, FadeIn, FadeOut, InitialVelocitySetting, ParticleFollowType, ParticleLifetime, RandomMomentum, Randomness,
SimulationSettings, Vfx2Physics. All but one have UserDefinedChannel. 21,257 have InheritEmitterVelocity. The other modules
that the files use:

| Module | Emitters (files) | Module | Emitters (files) |
|---|---|---|---|
| EmissionTimeBased | 22,521 (1,411) | EmissionDistanceBased | 1,276 (308) |
| EmitterShapePoint | 9,513 (1,032) | EmitterShapeCircleEvenlyDivided | 3,906 (636) |
| EmitterShapeSphereVolume | 1,964 (452) | EmitterShapeCircleVolume | 1,682 (367) |
| EmitterShapeSphereEvenlyDivided64 | 1,387 (308) | EmitterShapeMesh | 1,229 (251) |
| EmitterShapeLineEvenlyDivided | 807 (218) | EmitterShapeSphere | 727 (259) |
| EmitterShapeCylinderVolume | 586 (109) | EmitterShapeCubeVolume | 560 (131) |
| EmitterShapeLine | 347 (107) | EmitterShapeCircle | 311 (127) |
| EmitterShapeSphereEvenlyDivided | 261 (107) | EmitterShapeCylinder | 255 (45) |
| EmitterShapeRectangle | 150 (55) | EmitterShapeCube | 112 (39) |
| EmissionSettings | 2,468 (317) | GpuNoise | 2,004 (503) |
| GlobalWind | 1,330 (440) | CurlNoise | 1,037 (308) |
| Spin | 963 (186) | WindWaterSurfaceInteraction | 299 (113) |
| AddToPosition | 270 (44) | Convergence | 250 (83) |
| WaterFlow | 139 (15) | FluidInteraction | 123 (82) |
| MagneticForce | 81 (17) | Vfx2Random | 68 (8) |
| ParticleDirection | 49 (5) | Confetti | 34 (18) |
| WeaponBlurEmitter | 26 (19) | SimpleCollision | 18 (13) |
| Accumulation | 17 (3) | AttachParticlesOnCrowd | 4 (4) |

Not checked: which of these also have work on the CPU (a module can be pure shader input).
