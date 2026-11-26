# Zoo inputs: the STOPGAP register

The zoo reproduces the game's renderer from the game's code. Where the zoo does not yet compute a value the way the
game does, the value is hard-coded, captured from a game frame, or a stand-in. Each such value carries a
`STOPGAP(<id>)` tag at its point of use in `zoo/`. This page lists every id.

Each entry gives:

- **Zoo location:** the file and function or block that holds the value.
- **Now:** what the value is and where it comes from today.
- **Game producer:** the game function or store that writes the real value, or "untraced".
- **To replace:** the reverse-engineering (RE) work or zoo code that removes the stopgap.

Markers in the entries: *I* means inferred (from captures or naming, not read in code); *C* means confirmed in the
game's code. Addresses are guest addresses in `games/oot`; `f_<addr>` is a function without a label.

## Keep the register in sync

1. When you add a stand-in value to `zoo/`, tag it `STOPGAP(<id>)` and add a row here under its topic.
2. When you replace one with the game's computation, remove the tag and the row in the same change.
3. Check that the tags and the rows match:

   ```sh
   grep -rhoE 'STOPGAP\([a-z0-9-]+\)' zoo/ | sort -u
   ```

Values that change the goldens when replaced say so in **To replace**. Regenerate the goldens only for such a change.

Test inputs are not stopgaps: a sample's camera, clock and captured comparison values in
`games/oot/zoo/samples/*.toml`, and the A/B substitution switches in `zoo/captured.h` (`--captured-systex`,
`--captured-shape`, `--captured-material`). Values a sample supplies in place of game code (for example the volume
fog's run-time state) are tagged like any other stopgap.

Capture-timed inputs are test inputs too. A sample captured with `debug.seed`
(`games/oot/patches/determinism.c`) carries a `timed_inputs` sidecar (`<sample>.timed.tsv`, written by
`tools/dump/sample_from_run.py`): the seed, each eset and emitter's creation present and seed, each fluid's first
update and its update count at the dumped present, and the frame-start images of the water simulation. The zoo
replays that one run from them; they are not stopgaps. Two runs with the same seed differ in these presents, because
the world streams in on wall-clock time, so each sample is matched to its own run. A sample's adapted exposure
(`[environment] exposure_value_adapted`, env 0x38c) is the same kind of input: history state that the adaptation's
moving averages leave at the present (`STOPGAP(ev-adapted)` covers the chain itself). Any input that depends on streamed
state at a creation (for example an emitter's ground rays against the collision tiles loaded then) can still differ
from the zoo's; note such an input in its row.

## Frame order

| ID | Zoo location | Now | Game producer | To replace |
|---|---|---|---|---|
| `env-b68-words` | `hr/scene_inputs.h` (`PlayerWind::b68`), `zoo/scene.cpp` (`[player_wind] b68`) | env `0x240..0x25c`: the sample's captured words | `[scene+0xb68]` `+0x2860..+0x287c`, stored by `scene_env_procedural_update` `0x80494700`; the producer is not read (source: [blocks-environment.md](blocks-environment.md) "Recipe: the player and wind words") | RE: the producer of `[scene+0xb68]+0x2860` |
| `env-eb4` | `hr/scene_inputs.h` (`PlayerWind::eb4`) | env `0x2a0` / `0x2a4`: the sample's captured `scene+0xeb4` (12 in all seven samples) and it / 24 | `scene+0xeb4`, stored by `scene_env_procedural_update`; its writer is not read (source: [blocks-environment.md](blocks-environment.md) "Recipe: the player and wind words") | RE: the writer of `scene+0xeb4` |
| `player-g2ac` | `hr/scene_inputs.h` (`PlayerWind::g2ac`) | env `0x2ac`: the sample's captured G`+0x2ac` (0 in all seven samples) | G`+0x2ac`, from `f_832c4c40`'s local `sp+0x220` (several writers, not read) (source: [blocks-environment.md](blocks-environment.md) "Recipe: the player and wind words") | RE: the local's writers |
| `player-param-word` | `hr/scene_inputs.h` (`PlayerWind::player_param`) | env `0x23c`: the sample's captured G`+0x2a8` (1.17, or 1.68 adult) | `player_param_env_words_set` `0x80a634d0`: word 0 of the `game__player__PlayerGameParam` sub-struct at `+0x3d0`; the field's key name is not read (source: [blocks-environment.md](blocks-environment.md) "Recipe: the player and wind words") | RE: the key name, then read it from the player's PlayerGameParam file |
| `wind-direction` | `hr/scene_inputs.h` (`PlayerWind::wind_direction`) | env `0x264..0x26c`: the sample's captured `scene+0xdec..+0xdf4` | written by the wind object W's vfunc `+0x140` (W = `[[[g_84c9e898]]+0x578]`, `f_803e9130`); the target is not read (source: [blocks-environment.md](blocks-environment.md) "Recipe: the player and wind words") | RE: W's vfuncs `+0x138` / `+0x140` |
| `xlu-order` | `hr/renderer.cpp` Renderer::render (Item sort) | Translucent draws sorted back to front by draw centre; equal distances keep instance order | Untraced (key `0x1a` Xlu job list order) (source: [frame-passes.md](frame-passes.md) `STOPGAP(xlu-order)`) | RE: the Xlu job list's sort |
| `half-copy` | `hr/renderer.cpp` `copy_half` | The half colour copy runs before the first water or translucent draw | `pass_half_color` (step kind 5, `layer_scene_layers`); placement untraced (source: [frame-passes.md](frame-passes.md) `STOPGAP(half-copy)`) | RE: the layer step's order |

## Camera block

| ID | Zoo location | Now | Game producer | To replace |
|---|---|---|---|---|
| `capture-camera` | `zoo/main.cpp`, `hr/scene_inputs.cpp` (`captured_camera`, `sage_capture_camera`) | A --scene without a sample: the Sage Room capture's m0 / m1 / m22 (near 0.1, far 25000, fovy 50 degrees, 16:9) | `ubo_view_camera_write` `0x806dc520` from the game's camera | More zoo code: a sample for the Sage Room, or a camera rig |
| `cam-range-sign` | `hr/scene_inputs.cpp` context() m1 `+0x28` | -1 (`g_84e9f6c0` taken as 0) | -1 when `g_84e9f6c0` == 0, else 1 / (f - n); the global's writer is untraced (source: [blocks-camera.md](blocks-camera.md) `STOPGAP(cam-range-sign)`) | RE: `g_84e9f6c0`'s writer |
| `proj-a-off` | `hr/scene_inputs.cpp` context() m5 / m6 | Projection A (the cloud shadow) off: m6.x = 0 | `ubo_projection_tex_write` `0x80426710` from the `ShadowClouds` projector; captured m6 = (0, 1, 0, 0) (source: [blocks-camera.md](blocks-camera.md) `STOPGAP(proj-a-off)`) | More zoo code: the cloud projector (`cloud_proj`) |
| `m19-default` | `hr/scene_inputs.cpp` context() m19 | The Sage Room's captured m19 words 0..15 (zeros and a 3x4 identity) | I: `f_80364ee0`'s default, overwritten by `f_8007b3c0` for some views (source: [palette-chain.md](palette-chain.md) `STOPGAP(m19-default)`) | RE: confirm `f_80364ee0`'s words; then write them from code |
| `occlusion-divide` | `hr/renderer.cpp` (AglDepthBufferExView `+0x300`) | `mOcclusionDivideNum` (32, 18), then 1/32, 1/18, as captured (s30) | Untraced | RE: the AglDepthBufferExView writer's `+0x300` store |
| `m20-zero` | `hr/scene_inputs.cpp` context() m20 | 0 | No writer found; captured {1/w, 1/h', 1, 1, 1, h'/h, 0, 1}, h' = 1088 (source: [blocks-camera.md](blocks-camera.md) `STOPGAP(m20-zero)`) | RE: m20's writer |
| `world-offset-full` | `zoo/main.cpp` (an instance's `world_offset`) | A model with bit 7 (no material entry flag `0x200`): the full translation when the sample's `[world_offset]` says `full`, else the 10-unit cell split; an instance the capture did not draw: the cell split | `f_80828170` puts the whole translation in c4 `+0x40` when `[[model+0x48]+0x70]` bit 0 is set; that byte's writer is untraced (source: [blocks-camera.md](blocks-camera.md) "Recipe: the shape block's world offset") | RE: the `[[model+0x48]+0x70]` writer, or a per-model dump from the model list root |
| `world-wind-affect-ratio` | `hr/model.cpp` (`material_block`) | `p_world_wind_affect_ratio` (gsys_material, c5 +0x35c in the HF tree and flag programs) is the bfres material's value (0 on Tree_A_01 and FlagEmblem_A_01; the game has 1) | `f_82dfa8a0` 0x82dfc08c..0x82dfc258 writes it per actor to every material of `[actor+0x270]`'s model through `f_809856a0`: the `+0x64` of the node chain at `[[component+0x28]+0x150]`, times `[[actor+0x270]+0x460]+0x11c4` when that `+0xa8` has bit 14, 0 when `[[actor+0x270]+0x1b0]+0x154 & 2` | RE: the node chain and the scale; then compute it per actor |
| `rain-exposure-weather` | `hr/scene_inputs.cpp` `BlankScene::environment` (env 0x370) | The palette's RainExposureRate (0 in the Kokiri palettes; the Kokiri capture has 0.4). The Model FS does not read 0x370 | `scene_env_wm_apply` stores `scene_env_value_get` value 0x5e at `[scene+0xdcc]` (0x803de1d4); 0.4 matches `Kokiri.game__wm__ResWeatherInfluenceParam` (I) | RE: how a weather influence enters `scene_env_value_get` |
| `rain-fall-intensity` | `hr/scene_inputs.cpp` `BlankScene::environment` (env 0x378) | 0.2 (all captures) | `scene_env_procedural_update` 0x80494cc0..0x80494d3c: ModelSceneEnvParam RainFallIntensity (+0x15c, not in Default.bgyml: the class default) × clamp(`[scene+0xe58]` × `[scene+0xe5c]` / 1080, 0.5, 1) | RE: the ModelSceneEnvParam constructor's default for +0x15c; `[scene+0xe5c]`'s writer is traced (`scene_resolution_update` 0x831f3f48, blocks-environment.md), its inputs `[scene+0xe20]`, `[scene+0xe2c]` and `[scene+0xe50]` are not |

## Sky and palette

| ID | Zoo location | Now | Game producer | To replace |
|---|---|---|---|---|
| `wm-global-defaults` | `hr/sky.cpp` `load_sky_param` (`wm_mie_scattering_coeff`) | 0.0018 when no WmGlobalParam file of the chain sets `Mie_scatteringCoeff` (`Default` sets only `Rayleigh_baseHeigh`) | The WmGlobalParam struct's default; its constructor is not found; 0.0018 is the watch run's value of both skies' `+0x638` (source: [sky.md](sky.md) "Recipe: `WmGlobalParam` writes the static fields of both skies") | RE: the WmGlobalParam constructor |
| `weather` | `hr/palette.h` `world_palette` | Blue-sky time table only; no Cloudy table, no weather, no blending between entries | The weather / palette transition code, untraced (source: [palette-chain.md](palette-chain.md) `STOPGAP(weather)`) | RE: the weather state and the time-table blend |
| `worldparam-defaults` | `hr/palette.cpp` `volume_fog_scene` | `WorldParam` defaults when a field is absent (`VolumeFogStartDistance` 1, `VolumeFogEndDistance` 200, ...); 200 from the Deku Tree capture | The `WorldParam` constructor, untraced (source: [fog.md](fog.md) `STOPGAP(worldparam-defaults)`) | RE: read the constructor's defaults |
| `palette-defaults` | `hr/palette.cpp` `palette_scene`, `hr/sky.cpp` `sky_frame` | `ResEnvPalette` defaults when no palette of the chain has a field (SfParam_far 15000, SfParam_density 0.85, SfParam_oppositionscale 3, the ambient probe scales 1, RainExposureRate and HumidityWetRatio 0); captured env words | The `ResEnvPalette` constructor, untraced (source: [sky.md](sky.md) `STOPGAP(palette-defaults)`) | RE: read the constructor's defaults |

## Exposure and tonemap

| ID | Zoo location | Now | Game producer | To replace |
|---|---|---|---|---|
| `ev-adapted` | `hr/palette.cpp` `palette_scene` (`ev_adapted`) | A sample's captured EV' (`[environment] exposure_value_adapted`, env 0x38c; a captured state input, as the timed inputs); else EV' = EV, exact for palettes without adaptation, an approximation with `ExposureBakeLightCorrect` / `ShadowCorrect` | `scene_env_value_adjusted` `f_803d94b0` (index `0xd`) from `exposure_light_readback` `0x80357060`'s moving averages of the GPU sums (`exposure_pass_sum_a`/b/c, `light_visibility_pass` `0x80658660`) (source: [palette-chain.md](palette-chain.md) `STOPGAP(ev-adapted)`) | More zoo code: the exposure sum passes and the CPU averages; RE: the exposure param struct |
| `exposure-tint` | `hr/scene_inputs.cpp` storage (`gsys_user1` `+0x10..``+0x2c`) | The exposure object's `+0x3a8` tint = (1, 1, 1, 1), as both captures hold | I: `scene_env_wm_apply` `0x803dab48` (`+0x3a8` = palette colour `0x52`) (source: [palette-chain.md](palette-chain.md) `STOPGAP(exposure-tint)`) | More zoo code: read palette colour `0x52` once confirmed |
| `tonemap-kp` | `hr/scene_inputs.h` `exposure_k`, `bloom_p` | `HdrComposeParam`.cBaseParam k = p = 1, the Sage Room capture's | Untraced (the post step's tonemap writer) (source: [palette-chain.md](palette-chain.md) `STOPGAP(tonemap-kp)`) | RE: the `HdrComposeParam` writer |

## Terrain

| ID | Zoo location | Now | Game producer | To replace |
|---|---|---|---|---|
| `terrain-lod` | `hr/terrain.cpp` (the LOD ranges, select) | The ranges and `gsys_user0` rows are computed as the game computes them (all 16 rows equal the five captures' bit for bit), with f × f10 = 0.75 (f10 = 0.75, f = 1). The leaf and cull tests are the game's, with the context's minimum and maximum levels taken as 0 and none. The child walk is the zoo's CDLOD model (a node past end_L is drawn by its parent with the 16 grid), with the distance to the node's box and no frustum test | f10 from `[g_84e5e258]+0x2e9` (`tera_scene_view_setup` `0x80a39c40`; the byte's writer is not found) and f, the view entry's +0x18 (`f_8079d830`); the child walk, the quarters, the frustum test and the node distance in `tera_ground_select` `0x807f75e0` / `tera_ground_node_test` `0x807fb000` are not read (source: [terrain.md](terrain.md) `STOPGAP(terrain-lod)`) | RE: the 0x2e9 byte's writer; the rest of the node walk |
| `terrain-material` | `hr/terrain.cpp` kMaterialLod0 / kMaterialLod1 | The colour programs' c5 material words that differ from the archive defaults, captured (the same in four samples) | Untraced (not in the files) (source: [terrain.md](terrain.md) `STOPGAP(terrain-material)`) | RE: the terrain material block's writer |
| `terrain-fade` | `hr/terrain.cpp` (user1 `+0x48` / `+0x4c`) | The bake-to-probe fade: sat(d/55 - 5/55) for the Deku Tree, sat(d/27 - 5/27) otherwise, captured | Untraced (source: [terrain.md](terrain.md) `STOPGAP(terrain-fade)`) | RE: the per-scene source of the fade distances |
| `terrain-morph-y` | `hr/terrain.cpp` (user1 `+0x30`) | The corner heights of the morph distance = the eye's y, as captured | Untraced (source: [terrain.md](terrain.md) `STOPGAP(terrain-morph-y)`) | RE: the tile block's writer |
| `terrain-bake-category` | `hr/terrain.h` (`terrain_bake_variants`), `hr/map.h` (`TerrainSceneCategoryForBake`) | The adult / child bake file pick from the category hash seen per map | Untraced (source: [terrain.md](terrain.md) `STOPGAP(terrain-bake-category)`) | RE: the bake file selection |
| `terrain-normal-k` | `hr/terrain.cpp` `terrain_normal_map` | k = 1/1040, fitted against five captured normal maps | k = 2 × cTextureInfo.z = 2 / (s × N): `tera_normalmap_draw` 0x809f1e80, s = 1 (scene +0x2c; tscb +0x40 is 0), N = input +0x40 (read as the width); the capture's 260² heights need s × N = 2080, so one reading is wrong (source: [terrain.md](terrain.md) `STOPGAP(terrain-normal-k)`) | RE: the input object's +0x40 (its writer), or another writer of NormalMapResource +8 |

## Shadows

| ID | Zoo location | Now | Game producer | To replace |
|---|---|---|---|---|
| `cascade-cull-instanced` | `hr/renderer.cpp` depth_pass (the per-cascade cull) | Every shape is tested with its record through the placed matrix buffer (`GpuModel::shape_rec`, `shape_sphere_world_update` 0x800a8400 ported; all 665 records of the walk's named models in `verify_hf_batch15` equal the zoo's at the log's 6 digits). For an instanced model the game's buffer is the template's, so its record is in model space; testing that record drops shapes the game draws in that run's cascades (ShadowBoard_A_01, RockGround_A_01, Fence_A_01 and others: 131 matched cascade draws lost) and keeps MiddleMountain_A_03_UnBake's instances, which the game leaves out | `cull_cpu_shapes` 0x800a0464..0x800a06a0 (source: [shadows.md](shadows.md) "Recipe: the per-cascade CPU cull" step 2) | RE: how an instanced model's instances get their cascade bits (the per-view instance cull on the cascade views, or a path that bypasses the shape's bits) |
| `preactor-single-instanced` | `hr/map.cpp` (Placed::preactor_single) | A pre-actor type's model has an instance set unless its row has IsSinglePreActorRender (info+0xbc bit 16). This is a data match: of the walk's 215 named models in `verify_hf_batch15`, the 128 with the bit have placed matrices and no instance set, and the 87 without it have instance sets and the template's matrices | [pre-actor.md](pre-actor.md) open item "What IsSinglePreActorRender changes" | RE: the code that reads info+0xbc bit 16 on the pre-actor path |
| `cascade-cull-skip` | `hr/renderer.cpp` depth_pass (the per-cascade cull) | Never skipped | Cascade k is skipped when the float `[V+0xd88 + 8k]` >= 1.0; its meaning and writer are U (source: [shadows.md](shadows.md) "Recipe: the per-cascade CPU cull") | RE: `[V+0xd88]`'s writer |
| `shadow-mode` | `hr/renderer.cpp` Renderer::render (step 9) | Sun shadow mode 2 (cascades after the prepass) whenever the scene gives a shadow | `pass_sun_shadow` `0x80668fc0`'s mode: `[[x21+0x168]+0x1eb8]` and `+0x1e98` bit 0; the bit's writer is untraced (source: [shadows.md](shadows.md) `STOPGAP(shadow-mode)`) | RE: the writer of `+0x1e98` bit 0; then gate on it |
| `shadow-env-words` | `hr/shadows.cpp` `sun_shadow_setup` (margin, fade, `offset_light`, `offset_scale`) | env `0x410` margins 1, `0x420` fade (0.0125, 1), `0x428` 0.4, `0x700` (0.01, 0.005, 3): the captures' values | `scene_env_procedural_update` `f_80494700` from `ModelSceneEnvParam` Default.bgyml and the shadow quality object (env`+0xb30`) (source: [shadows.md](shadows.md) `STOPGAP(shadow-env-words)`) | More zoo code: read Default.bgyml and the quality object's constants |
| `shadow-strength` | `hr/shadows.cpp` `sun_shadow_setup` (strength, env `0x4cc`) | 1.0, captured | min(`[env+0xdc4]`, `[env+0xdc8]`): `[env+0xdc4]` is palette value `0x39` `CausticsShadowAffectedRatio` (I), stored at `0x803dd0f8`; `[env+0xdc8]`'s writer (a caustics weight) is untraced (source: [shadows.md](shadows.md) `STOPGAP(shadow-strength)`) | RE: `[env+0xdc8]`'s writer; more zoo code: read palette value `0x39` |
| `shadow-focus` | `hr/scene_inputs.cpp` `prepare_shadow` | A sample's captured focus (`[camera] shadow_focus`, c3 +0x3a0 − 6: a captured state input, as EV'); without one, the Sage Room focus 3.5 recovered from the captures, or the eye -> look-at distance along the forward | The per-view entry's +0 (`sun_shadow_split_update` `f_80492370` reads it): the depth grid's measured depth, eased over frames by `view_focus_smooth` `f_8035d270` (source: [shadows.md](shadows.md) "Recipe: the focus distance") | Zoo code for scenes without a capture: the depth grid's measurement and the smoothing |
| `shadow-sampler` | `hr/pool.cpp` (default sampler) | System shadow textures are read through the pool's default sampler; its compare twin compares ALWAYS | Untraced (source: [shadows.md](shadows.md) `STOPGAP(shadow-sampler)`) | RE: the sampler the game binds with the system shadow textures |
| `static-shadow-gate` | `zoo/main.cpp` (static depth shadow gate) | The static depth shadow and the env `0x3e0..0x3ec` fades follow `GameBancParam`'s flag | `[env+0xfa8+0x22d]` == 1 and `[env+0xe35]` & `0x60` == 0; writers not found (source: [shadows.md](shadows.md) `STOPGAP(static-shadow-gate)`) | RE: the gate byte's writer |
| `static-fade-words` | `zoo/main.cpp` (static depth shadow setup: env `0x404`, `0x3cc`) | `0x404` = `0x400` + 5 (`[sobj+0xc24]`); `0x3cc` = X = 25 (`[[scene+0xcf8]+0x528]`); the Kokiri capture values | Untraced: the writers of `[sobj+0xc24]` and `[[scene+0xcf8]+0x528]` (source: [shadows.md](shadows.md) `STOPGAP(static-fade-words)`) | RE: those two writers |
| `static-off-words` | `hr/scene_inputs.cpp` environment (`0x3c8..0x3d4`) | Without the static depth shadow: start 1e30, scale 0 | Untraced (what the game writes when the static shadow is off) | RE: `scene_env_procedural_update`'s branch for the static shadow off |
| `static-bias` | `hr/renderer.cpp` `depth_pass` (coarse static map) | Depth bias constant 1000 r, slope 5, clamp 0.005, fitted to the Kokiri capture's #3655 | Untraced (how the coarse map is made from the fine one) (source: [shadows.md](shadows.md) `STOPGAP(static-bias)`) | RE: the coarse static map's pass |

## Foliage

| ID | Zoo location | Now | Game producer | To replace |
|---|---|---|---|---|
| `foliage-ctx` | `hr/foliage.cpp` Foliage::uboctx (`ctx_base`), `zoo/captured.h` `load_captured_foliage` | `UboCtx`'s untraced words (debug flag, frame count / step rate, wind, near-player boxes, interaction records, view planes and others), copied from the same map's capture; without one, zeros and the main frustum's planes | `vegetation_ctx_update` `0x80587c80`; each word's source is listed at the copy (most untraced) (source: [foliage.md](foliage.md) `STOPGAP(foliage-ctx)`) | RE: each listed word's writer; then build it in uboctx() |
| `foliage-blocks` | `zoo/captured.h`, `hr/foliage.cpp` (Moss `gsys_user2`, `UboShootLeafParam`, `ShootBranch`, the node pool, the leaf / flower blocks) | The foliage blocks not derived from the Res files, from the same map's capture; Undergrowth4 and the impostors are not drawn without one | `vegetation_shoot_param_register` (`0x40` / `0x90`), `f_80cabe50` (`ShootBranch` `0x30`), `f_80cae3f0` (`0x4000`), `f_80caf250` (`0x6000`); the moss parameters and node pool slot order untraced (source: [foliage.md](foliage.md) `STOPGAP(foliage-blocks)`) | RE: the record packing in those functions |
| `moss-user3` | `hr/foliage.h` Foliage::user3 | The moss and forest mesh stages' `gsys_user3` (`0x1840`) is zeros | Untraced (source: [foliage.md](foliage.md) `STOPGAP(moss-user3)`) | RE: the moss draw's user3 writer |
| `forest-params` | `zoo/captured.h` `load_captured_foliage`, `hr/foliage.cpp` (Forest `gsys_user2`) | The forest draws' `0x5400` block, from the same map's capture; the forest is not drawn without one | `vegetation_tex_param_block_pack` `0x80cb3c40` (mgr `+0x4f8`): member 0, `0x40` records of `0x50` from the list `[mgr+0xbd8]`; member 1, up to `0x80` records of `0x80` from `f_80cae3f0` (not read) (source: [foliage.md](foliage.md) `STOPGAP(forest-params)`) | RE: `vegetation_tex_param_block_pack` and its list (ResForestList); then build the block from the files |

## Probes and the env cube

| ID | Zoo location | Now | Game producer | To replace |
|---|---|---|---|---|
| `volume-flags` | `hr/scene_inputs.cpp` environment (env `0x440` / `0x444`, procedural__ambient_blend) | 1, 1, as all six captures hold | `scene_env_procedural_update` `0x8049815c` / `0x80498180` from the Volume0..7 flags (`f_80b021e0`, a hash map at `[[obj+0x30]+0xb0]`): `0x440` = Volume3 ? 0 : Volume1 ? 1 : scene`+0x1178` bit 5; `0x444` = Volume0 and not Volume2. What fills the map is untraced (source: [ambient-probe.md](ambient-probe.md) `STOPGAP(volume-flags)`) | RE: the flag map's filler; then compute both words |
| `probe-slot-owner` | `hr/renderer.cpp` render (the probe-light slots and points) | Every instance whose draws read storage `gsys_user6` gets a slot 1, 2, … in instance order; its point is the centre of the model's drawn box through the instance's world matrix | The actor model component's update `model_probe_point_update` `0x8050d9f0` allocates the slot and stamps the point: the centre of the model's box `+0x3b8` / `+0x3c4` through its world matrix `+0x31c`; the box's writer is untraced, and two other owners exist (`f_80984c60`, `f_831f6210`) (source: [light-probes.md](light-probes.md) `STOPGAP(probe-slot-owner)`) | RE: the writer of the model box `+0x3b8`; the actor components that own slots |
| `lpi-view` | `hr/renderer.cpp` render (`light_probe_interpolator` uniform 1 `cViewUBO`) | The view 3x4 and projection 4x4 from `gsys_context` `+0x0` / `+0x70`, then (−1, 0.5), as the Deku capture holds | mgr `+0x2a0`, bound by `cull_gpu_dispatch` `0x80364080`; its writer is not found (source: [light-probes.md](light-probes.md) `STOPGAP(lpi-view)`) | RE: the writer of mgr `+0x2a0` |
| `lpi-inner-mask` | `hr/renderer.cpp` render (`light_probe_interpolator` textures `cInnerMaskLinear`, `cInnerMaskNearest`) | Black2D for both | `f_802a67c0` binds `[[scene+0xb60]+0x10]` + idx × `0x318` and that + `0xf8`; what draws them is untraced (source: [light-probes.md](light-probes.md) `STOPGAP(lpi-inner-mask)`) | RE: the inner mask's pass; then draw and bind it |
| `probe-reference` | `hr/renderer.cpp` (volume fog 879 s1 and `light_probe_interpolator` s2 `ProbeReference`) | `gsys_user5`'s pointer table `0x823c0540` (C at base + `0x80`) | The game binds `0x823c0580` (C copy at base + `0x140`, `gpu_calc_block_create` `0x80c5c5a0`); same contents (source: [light-probes.md](light-probes.md) `STOPGAP(probe-reference)`) | More zoo code: a second table with its own C copy |
| `cube-eye` | `hr/scene_inputs.cpp` `BlankScene`::`cube_eye` | The face cameras' eye = the camera's look-at point as the shadow focus finds it (I, the six captures) | `env_cube_frame_setup` `0x8035dbb0` reads unit `+0x278` = `[[scene]+0xbf0]``+0x20` (`env_cube_unit_position` `0x8034d910`); that object's writer is untraced (source: [ambient-probe.md](ambient-probe.md) `STOPGAP(cube-eye)`) | RE: the env cube unit's position writer |
| `cube-near-far` | `zoo/main.cpp` (env cube face cameras) | near / far 0.1 / 10000, the captures' face camera blocks (entry `+0x184` / `+0x188`) | Untraced (source: [ambient-probe.md](ambient-probe.md) `STOPGAP(cube-near-far)`) | RE: the writer of entry `+0x184` / `+0x188` |
| `sky-light-w` | `hr/ambient.cpp` `sky_light_block` | The light block's `+0x0c` (P`+0xaf0`) = 1, as every capture holds | Untraced (source: [ambient-probe.md](ambient-probe.md) `STOPGAP(sky-light-w)`) | RE: the writer of P`+0xaf0` |

## Volume fog

| ID | Zoo location | Now | Game producer | To replace |
|---|---|---|---|---|
| `fog-state` | `zoo/scene.h`, `hr/scene_inputs.h` (`VolumeFogState`) | The `SceneContext` clock `+0x188`, frame `+0x1c4`, wind `+0x1f0`, z power `+0x18c` / `+0x1ac`, height-map layer `+0x1ec`: the sample's captured values, or a first frame's | `volume_fog_update` `0x80491580` sums them across frames (source: [fog.md](fog.md) `STOPGAP(fog-state)`) | More zoo code: run the frames (a clock and wind source) |
| `fog-history` | `hr/scene_inputs.cpp` `volume_fog` (`+0x1c8`) | History bit 0 and cleared volumes: one fog frame | The game's word is 1 in every capture, with a running history (source: [fog.md](fog.md) `STOPGAP(fog-history)`) | More zoo code: keep the froxel volumes across frames |
| `fog-water-sets` | `hr/scene_inputs.cpp` `volume_fog` (`+0x3b0` + `0x70` i) | The five water sets: zeros | `scene_env_procedural_update` `0x80498024..0x804980dc` from stack sets `0x804960e4..` (untraced) (source: [fog.md](fog.md) `STOPGAP(fog-water-sets)`) | RE: the stack sets; more zoo code: a water volume |
| `fog-static-shadow` | `hr/renderer.cpp` froxel chain 879 / 882 t1 | The static shadow: White2D | The static depth shadow map (source: [fog.md](fog.md) `STOPGAP(fog-static-shadow)`) | More zoo code: bind the static map when it is on |
| `fog-projection` | `hr/renderer.cpp` froxel chain 882 t3 | Projection 1: White2D | `ubo_projection_tex_write` `0x80426710`'s projection B texture (source: [fog.md](fog.md) `STOPGAP(fog-projection)`) | More zoo code: bind the projection |
| `fog-height-map-tex` | `hr/renderer.cpp` froxel chain 882 t4 | The height map: Black2DArray | The `GameBancParam` height map texture (source: [fog.md](fog.md) `STOPGAP(fog-height-map-tex)`) | More zoo code: load the height map texture |

## Visual effects

| ID | Zoo location | Now | Game producer | To replace |
|---|---|---|---|---|
| `vfx-cb3` | `hr/vfx_stopgap.h` kVfxU7Stopgap | `NnVfx3CustomShaderConstantBuffer3` (u7, `0x200` bytes) of the HF sample's `DrawPass` 3 draws, captured; every scene's vfx draws get it | Untraced (the name is bound by `f_801a2530` from `vfx_particle_renderer_res_init` `0x8128e0c0`) (source: [vfx.md](vfx.md) `STOPGAP(vfx-cb3)`) | RE: the buffer's writer |
| `vfx-time` | `zoo/main.cpp` `vfx_time` (`--vfx-time`, to `vfx_single_particle_blocks`) | Every scene's emitter time is the HF capture's 1144.35 | The calc job's accumulated step since the eset's creation (`e+0xe8`); the creation frame per scene is untraced (source: [vfx.md](vfx.md) "The emitter time") | RE: the eset's creation frame per scene; then accumulate the step |
| `vfx-wind` | `zoo/main.cpp`, `hr/vfx.cpp` (c14 `+0x1c0`), `zoo/scene.h` (`[vfx] wind`) | The sample's `[vfx] wind` (`tools/dump/sample_from_run.py`: the first captured c14 `+0x1c0`); without one, the old HF capture's (-4.82764, 0, -2.53643, 0) | `[sys+0xea0]`, set by `f_832c4c40` at `0x832c7234` from the world manager's wind object (direction x speed) (source: [vfx.md](vfx.md) `STOPGAP(vfx-wind)`) | More zoo code: model the wind state |
| `vfx-camera-area` | `zoo/main.cpp` (the Camera user's esets) | The area values (環境エフェクトの種類 / 雲環境の種類) per map, weather clear, rate -1, 天候 Bluesky: I from the captures' draws | Untraced (source: [vfx.md](vfx.md) `STOPGAP(vfx-camera-area)`) | RE: the area values' writers |
| `vfx-tie` | `zoo/main.cpp` kTie | Equal draw keys keep the HF capture's rt 44 eset order | The order the esets entered the system's group lists (a0`+0x20`, ranges a0`+0x38`) (source: [vfx.md](vfx.md) `STOPGAP(vfx-tie)`) | More zoo code: model the eset creation order |
| `vfx-u16` | `zoo/main.cpp` (the clouds' u16 `+0x20..+0x3c`) | (0, 0, 0, 1, 0, 0, 0, 0), as every cloud draw of the seeded HF capture holds | Untraced (the writer of `NnVfx3CustomShaderConstantBuffer2`'s second half; `+0x00..+0x1c` are ShaderParam0..7 from the ELink curves) | RE: that writer |
| `vfx-c13-30` | `hr/renderer.cpp` (vfx c13 `+0x30`) | The HF capture's `0x3fc8f5c3` (1.57) | `[[sys+0x1030]+0x22d0]`, untraced (source: [vfx.md](vfx.md) `STOPGAP(vfx-c13-30)`) | RE: its writer |

## Water

| ID | Zoo location | Now | Game producer | To replace |
|---|---|---|---|---|
| `water-view-test` | `hr/renderer.cpp` (water-volume pass) | Every instance with water-volume shapes is drawn (14 in the HF view; the game draws 2) | `f_8034cea0`'s per-view list: the instance's view bits and its sphere against the frustum (source: [water.md](water.md) `STOPGAP(water-view-test)`) | More zoo code: the view test (changes the goldens) |
| `water-volume-index` | `hr/renderer.cpp` (water-volume block row 6) | idx = `0x40` + the zoo's volume order (I) | item+8 + `0x40` for a model item; item+8's writer is untraced (source: [water.md](water.md) `STOPGAP(water-volume-index)`) | RE: item+8's writer |
| `water-sim` | `hr/scene_inputs.cpp` `system_texture` (`gsys_gbuffer_shadow`) | The `BlackOpaque` dummy | `f_803503c0` at `0x803504ac`: the water surface sim `[scene+0xc58]` record view·`0x8b8` + `0x718` while `+0x1e4` > 0, else `[g_84ea1ba8+0x18]` (source: [water.md](water.md) `STOPGAP(water-sim)`) | More zoo code: the water surface sim and its compute chain |

## Post chain

| ID | Zoo location | Now | Game producer | To replace |
|---|---|---|---|---|
| `dof-params` | `hr/renderer.cpp` present (`dof_final` RegisterUBO) | cParam0 (0.75, 2^0.75, 5600, 0), cMulParam / cAddParam the far ramp (550.75..3006.75), the triangle z -0.9996448: the Sage Room capture | `pass_dof_stage` `0x8027f550`'s register writer, untraced (source: [post-chain.md](post-chain.md) `STOPGAP(dof-params)`) | RE: the DOF parameter writer |
| `bloom-near-far` | `hr/renderer.cpp` present (bloom mask cNearFarTexSize) | n 0.1, f 25000 as captured, whatever the camera | `pass_bloom_stage` `0x8027e6c0`'s register writer, untraced (source: [post-chain.md](post-chain.md) `STOPGAP(bloom-near-far)`) | RE: the writer; more zoo code: use the camera's planes |
| `post-sampler` | `hr/renderer.cpp` (the post passes' sampler) | Linear, clamped | Untraced (the game's sampler is not decoded) (source: [post-chain.md](post-chain.md) `STOPGAP(post-sampler)`) | RE: decode the post passes' sampler descriptors |

## Scene loading and textures

| ID | Zoo location | Now | Game producer | To replace |
|---|---|---|---|---|
| `euler-order` | `hr/map.h` (`srt_matrix`: an actor's rotation) | R = Rz Ry Rx; checked only for rotations about y | Untraced (the actor's matrix build) | RE: the actor matrix builder |
| `save-flags` | `hr/map.cpp` (Presence flags; the flags come from `MapQuery::flags`) | The description's flags, Sequence_IsChildhood from a _Child map; the rest unset (a new save's) | The save's flags | More zoo code: a save state per sample |
| `judge-point-look-at` | `zoo/scene.cpp` (the pre-actor rule's reference points; the precomputed culling's player position M+0xac) | A sample without `[placement]`: point 0 = the camera's look-at point (env `0x230`), points 1..6 unset. A sample without `[placement]` `player`: the precomputed culling's player position M+0xac = the same look-at point. In the HF capture, point 0 equals it bit for bit | `f_832c4c40` writes point 0 (the player position) at `0x832c6524` through `actor_judge_point_set`; the rule reads the last 'trav' snapshot (source: [pre-actor.md](pre-actor.md) "The reference points") | A capture with the `[[84eb1888]]+10:64`, `+50:64`, `+90:44` guestlog items (`sample_from_run.py` writes `[placement]`) |
| `preactor-slot-state` | `hr/map.cpp` (the pre-actor rule) | Every placement of a type with UsePreActorRenderer and a ModelProjectName: eligible (the PreActorRenderInfo taken as loaded, info+0xbc bit 18 clear); info+0xbc bit 0 clear, slot+0x10 NaN, no early-out flags (slot+0x9c bit 6, +0x14 / +0x98, bit 15), no Reference parent, and none of the collect mask's bits 0, 7, 9, 10, 23. A row without ModelProjectName: placed as before. A placement the rule keeps is still drawn with the plain model path (no real-actor rule: the HF drawbridge, kept by the rule, is drawn with the cell split, not `f_80828170`'s full offset). The instance's draw bit (I+0x86 bit 0, `zoo/main.cpp`) is therefore always set: slot+0x98 bits 0, 1, 7, 8, 9, 10 and 23 clear and no Reference link. In `verify_hf_batch15`, 5 instances have it clear (FlagEmblem_A_01, HidingHoleCover_A_01; the latter has a created actor in that run), which bit is set is not traced | `actor_slot_preactor_bind`, `actor_display_judge`, `actor_preactor_render_update` (source: [pre-actor.md](pre-actor.md)) | RE: the slot flag writers (the real-actor presence judge), info+0xbc bits 0 / 18, slot+0x10 |
| `preactor-info-scale` | `zoo/main.cpp` (a pre-actor instance's world sphere for the main view's per-instance cull) | The instance's scale I+0x60 is the banc Scale: the ActorInfo factor info+0xb0..+0xb8 taken as 1, and the rows are `srt_matrix`'s (the slot 3x4's rounding is not reproduced). Every sphere of the 796 instances matched in `verify_hf_batch15` equals the game's at the log's 6 digits | `actor_preactor_render_update` writes +0x60..+0x68 = the slot scale × info+0xb0..+0xb8 (source: [pre-actor.md](pre-actor.md) step 4) | RE: the ActorInfo field that fills info+0xb0..+0xb8; the slot 3x4 builder (`euler-order`) |
| `pcc-gate-state` | `hr/map.cpp` (the precomputed culling gate) | The gate is on: no event runs (so the second base position's event test and the two events that switch the feature off do not apply), M+0x48 & 0x1003 == 0x1003, M+0x4c bit 6 set, M+0x50 == 5, and every active box's list is loaded (M+0x4c bit 7 clear, a settled frame) | `cull_precomputed` 0x82bde830 and the gate in `actor_display_judge` 0x8036e9d8..0x8036eab8 (source: [pre-actor.md](pre-actor.md) "Recipe: precomputed culling") | RE: the writers of M+0x48 and of M+0x4c bit 6; a capture with the event pointer `[[g_84c9e090]+0x68]` |
| `pcc-player-base-tests` | `hr/map.cpp` (the second base position (e.x, p.y, e.z)) | The two tests before it at 0x82bdf3d0 pass: the game flag with name hash 0xdca9ed78 and the bytes +0x9bc / +0x9bd of a player component. In `verify_hf_batch15` the position adds no box for any p.y from 142 up, so the HF result does not depend on it | `cull_precomputed` 0x82bdf3d0..0x82bdf434 (source: [pre-actor.md](pre-actor.md) "Recipe: precomputed culling") | RE: the flag and the player component's bytes |
| `missing-texture` | `hr/model.cpp` (a texture the zoo has not got) | The engine's Gray2D (I) | `g3d_res_bind_textures` `f_80380230` -> `texres_request_retry_dummy` `f_831ded30`: `DummyTextureForEvent` when `[bindarg+0x1d]` is set, else none; the setter of `+0x1d` is untraced (source: [texture-fallback.md](texture-fallback.md) `STOPGAP(missing-texture)`) | RE: the setter of `[bindarg+0x1d]` |
| `lightmap-slots` | `hr/scene_inputs.cpp` `system_texture` | Black for a sampler name the table lacks (slots 30, 31: the lightmaps) | Untraced (source: [water.md](water.md) `STOPGAP(lightmap-slots)`) | RE: the lightmap slots' binder |
