# Responsibility: what our renderer owns and what the game hands over

Use this page to classify any part, input or stand-in. It applies the user's decisions; it does not re-argue them.
The seam itself, with the entry points named here, is in [the seam pages](seam/README.md).

Marks: C = read in the code; I = inferred; U = unknown, with what would settle it.

## The rule

| Class | Meaning | Who implements it |
|---|---|---|
| **Files** | Read from the game's files (romfs). | hr loads it. |
| **Ours** | Computed by the renderer, including history that the renderer keeps across frames. | hr computes it. |
| **Game** | Game-logic state. | A captured sample input now; the live game supplies it later, at the entry point named. |

Decided:

- **Ours:** culling (frustum, depth, occlusion; occlusion only has to be correct, not the game's), LOD choice, list
  building and sorting, every uniform block (camera, environment, shape, material, model, per-view, light), the pass
  order, all passes and draws, render targets, GPU resources and their loading, and the readbacks (exposure, depth
  analysis, cull counts, light visibility, SH, gather).
- **Game:** which models exist (create, show, hide, destroy), their world matrices, bone poses, visibility bits,
  material parameter sets and per-actor parameters; time, weather and wind requests; the player; lights switched by
  logic; filters such as the game-over filter; cut requests.
- **Handed back to game logic:** the grass-cut event only, plus two interface points that hr answers (depth picks,
  occlusion query nodes).
- **The UI** stays the game's: it is drawn by the game's 2D layer, not by hr.

A value in the **Files** or **Ours** class never becomes a sample input for good: a captured stand-in there is a
STOPGAP to implement in hr. A value in the **Game** class is correctly supplied by the sample.

## Subsystems

Every pass is ours except the UI. "Rows" are the rows of [pass-manifest.md](pass-manifest.md) "The frame's passes".

| Subsystem | Rows | From files | Ours to compute | Handed over by the game |
|---|---|---|---|---|
| Culling and lists | 1-8, 12, 20, 24, 29 | model bounds, placements | every cull, the LOD choice, the draw lists and their order, our own occlusion | the model set and its matrices and visibility bits (`model_group_create`, `model_unit_init`, `cull_group_node_add`, the ModelUnit setters; C) |
| Depth prepass, G-buffer | 25, 27, 28 | models, materials, programs | the camera, shape, material and skeleton blocks; program selection | world matrices, bone poses, material parameters (ModelUnit vfuncs +0x50..+0x180, +0x298; C) |
| Sun shadow cascades | 33 | ModelSceneShadowParam, `ModelSceneEnvParam` | the splits, the shadow focus and its smoothing (history), the cascade cull | the sun direction, through the palette (see the grey zone) |
| Static depth shadow | (key 0) | the static maps, GameBancParam flags | the gate, the fades, the coarse map | none known |
| Projection shadows (clouds, leaves) | 40 | `gsys__ProjectionShadowParam`, the projector textures | the scroll, rotation and swing (history) | the cloud shadow weight and position: the world manager's request block wm+0xde8.. (`f_834723b0`, `f_83474560`; C) |
| Local light shadows | 37 | the light objects' parameters | the shadow maps, the mask | a light's on / off bit (`f_82dfa2c0`; C) |
| Decals | (not drawn yet) | decal parameters | the decal passes | decal creation requests (I: "CreateDecal", "Footprint"; the entry point is U) |
| SSAO | 31 | `SSAO` fields of ModelSceneShadowParam | all of it | none |
| Lighting, light probes, bake | 35, 36, 40, 41, 43 | bake files, bake lights, probe data | the light lists and clusters, light visibility, probe slots and points, the interpolator, the deferred passes | which bake data a model uses follows the model handed over; the bake reference position is the player's (I) |
| Env cube and ambient | 11, 13, 19 | none | the capture, the copy, the SH and the exposure of the cube | the capture position (U: `cube-eye`) |
| Sky and clouds | 9, 10, 38, and the cloud draws in 46 | SkyParam, skybin, WmGlobalParam, the cloud effect files | the LUT bake, `sky_analyze`, the sky draw, the cloud draws | the sun and the palette values; the cloud esets' parameters (ShaderParam0..7, rotation, alpha) from the ELink (C for the source, [vfx-sim.md](vfx-sim.md)) |
| Fog and haze | 34, 42, 44-47, 50, 60 | WorldParam, VolumeFogArea placements, the height map, the fog effect files | the froxel chain and its history, the clocks and the wind sum, the pre-pass pair and its composite | the palette's fog values; the wind; the player's height (the height-map layer, I); the fog esets (ELink) |
| Water | 14, 18, 32, 39, 53, 54 | water models and materials | the water-volume pass, the surface simulation and its history, the wet mask | disturbances of the surface by actors (U: the entry point is not read) |
| Fluid (ground fog) | 21, 46 | fluid area placements | the simulation, the fluid depth and fog draws, the grid origin | the player position; area actors' records ([fluid.md](fluid.md) "Area registration"; C) |
| Foliage | 1-4, and its draws in 25, 33, 48 | placements, `game__foliage__Res*` parameters, models | placement, culling, the parameter blocks, the draws, the cut state, the gather | cut requests (queue b+0x20; C); the wind; the player position; interaction records of actors (U). Back to the game: `grass_cut_task_notify` 0x82c23d00 |
| Terrain | its draws in 25, 33, 48 | tiles, heights, materials, bake files | the LOD selection, the tile blocks, the normal map | the map and its scene category; an event's LOD centre (I). Game code keeps reading heights from the tera library on the CPU |
| Vfx | 16, 17, 22, 45, 46, 53, 57, 61 | the effect files (emitters, programs, textures) | the view block, the draw list and its sort, the draws, the GPU update | emitter sets: creation, transform, parameters, kill (the ELink, `elink_instance_build` 0x83bf29b0; C). The simulation is in the grey zone |
| Exposure | 35 | the exposure parameters of the palette | the sums, the moving averages (history), the adapted EV' | the palette's exposure value |
| Post chain | 52, 56, 58-65 | post parameters | DOF, bloom, the tonemap, SMAA | the game-over filter (`[scene+0xb88]`: enable bit +0x11, three floats; C); fades (the trigger is U); white balance override (I) |
| Present | 66 | none | the final blit | none |
| UI | (`pass_draw_main_screen`) | | not ours | the game draws it; hr gives it a target to draw into |

## Stand-in values

The class of each stand-in id is the Owner column of [zoo-inputs.md](zoo-inputs.md).

## The grey zone

Parts whose owner was not obvious. Rows 1, 2, 9 and 10 are the user's decisions (2026-11-26). The others follow from the
rule above. Addresses below 0x81240000 cannot be classed ([why](seam/README.md#how-engine-code-and-game-code-are-told-apart)).

| # | Part | Where the code lives, who calls it | Owner | Would change it |
|---|---|---|---|---|
| 1 | Pre-actor placements and their display judge | `actor_slot_preactor_bind` 0x83b044d0, `actor_preactor_model_build` 0x83b08450 and `actor_preactor_render_update` 0x83b0a9e0 are in the engine:: module framework (the actor base); the manager is `[g_84eb1940]+8`. It builds ModelUnits and instance records itself, through the same entry points as actors (C) | **Game.** It is the actor framework's placement list and reaches us as model groups and instance records. The per-view cull of its instances is ours. | Whether hr should set its own display distances: then the display test (slot+0x98 bit 12) becomes ours and must be patched out of the framework |
| 2 | Precomputed culling | `cull_precomputed` 0x82bde830 is in the game's range; `actor_display_judge` reads its result (0x8036e9d8..0x8036eab8). It reads the player position, the event state and a game flag (C) | **Game**, as part of item 1's judge: it hides placements before they become models. | It is occlusion data baked per map. If hr's own occlusion must replace it, the gate has to be patched out of the judge; correctness does not need that |
| 3 | The presence judge (real actors) | `actor_presence_judge` 0x800bca80, `actor_slot_create_update` 0x800b6c20, the deletion rule in `actor_calc_one` 0x800b3ce0: hot code, called by the actor framework (C) | **Game.** Actor creation and deletion are game logic | Forced by "which models exist" |
| 4 | Bake file streaming | `bake_scene_stream_update` 0x8083fba0 (hot, unclassed); the bake models are built by `f_83b36330` in the engine:: module. The reference position comes from `[[g_84c9f3e0]]` vfunc +0x98 (I: the player) | **Ours**: a GPU resource and its loading. The reference position is Game | Forced by "GPU resources and their loading", unless game logic reads the bake state. No such reader is known (U) |
| 5 | Skeletal animation | The pose setters are ModelUnit vfuncs +0x50..+0x80. Their callers are outside agl and gsys: animation components of the engine:: module, phive's bone modifiers, the player's calc (I: by strings; the trace run is pending) | **Game** for the poses. The world-matrix pass over the skeleton and the palette are ours | Forced by "bone poses" |
| 6 | Material animation | The advance is in gsys: ModelUnit vfunc +0x2a0 `f_835b6d70` steps the object at `[mu+0x168]` by the scene's step (C). Who binds an animation and sets its frame is U | **Ours** to advance and evaluate; **Game** for which animation is bound and its frame. Open until the watch on `[mu+0x168]` | If game logic sets the frame every frame, the whole value is Game and hr only evaluates |
| 7 | Foliage placement and cut state | FoliageModule (vtable 0x84b44800) and its drawers are in the game's range but are render code: they record draws themselves (C) | **Ours**: placement, culling, the cut state on the GPU. **Game**: cut requests, the loaded unit set, wind, player | Forced for the drawing. Who owns regrowth and whether cut grass persists across loads is U: read the writer of the cut ring's reset |
| 8 | The terrain LOD centre | `tera_scene_view_setup` 0x80a39c40 and `tera_scene_view_update` 0x80a3ba20 (hot); the event data class `game__event__TerrainCalcCenterInfo` (vtable 0x84b411e8, game) | **Ours** from the camera; an event's override of the centre is **Game** (I) | Read the consumer of TerrainCalcCenterInfo |
| 9 | Vfx emitter simulation | Vfx3 is a library of its own (0x81240000..0x814f8000), neither agl / gsys nor game. The ELink (engine:: module) creates and moves emitter sets; the CPU emission and the GPU update run inside Vfx3 | Emitter set lifetime, transforms and parameters: **Game**. The simulation: ours in the end (the GPU update already must be), with Vfx3's CPU particle arrays as a first-stage hand-over | Whether game logic reads particle state (U: no reader known), and whether hr needs frame-exact particles |
| 10 | Environment palette blending | The world manager is game code: `world_set_time` 0x834722d0, `sky_static_param_from_wm` 0x83470d00 and the cloud shadow requests are in the game's range, and its files are `game__wm__*`. `scene_env_wm_update` 0x803ce850 and `scene_env_wm_apply` are hot (unclassed) | **Game**: the blended palette values, as `scene_env_value_get` returns them, are the time-and-weather state. **Ours**: every environment word derived from them, and the adapted exposure. | The decisions name time and weather *requests* as Game. If the time-of-day interpolation should be ours, hr must reproduce the manager's blend and take only the clock and the weather request |
| 11 | Light creation from data | The light classes are registered by name through `f_80fba530` (0x80fba140..0x80fba7f0, hot); the sets are `aglenv` / `aglenvset` files named per scene (I for the files) | **Ours** to load and create. **Game**: the on / off bit and a light that follows an actor's bone | Read which file a scene names ("EnvSetName") |
| 12 | Water and fluid disturbances | The simulations are render passes (ours). What actors inject into them is not read | **Ours** for the simulation; **Game** for the disturbance requests | Read the writers of the water sim's disturbance bits (0x1c0) and of the fluid sources |
| 13 | The env cube's capture position | `env_cube_unit_position` 0x8034d910 reads `[[scene]+0xbf0]+0x20`; its writer is U | **Ours** (I: it follows the camera) | The writer of that object |

For the zoo, which runs without the game, every **Game** input is a sample input or a file-driven stand-in for the
game's logic (the placement rules of [pre-actor.md](pre-actor.md), the palette chain). Such a stand-in keeps its
STOPGAP tag, but it is not work for hr.
