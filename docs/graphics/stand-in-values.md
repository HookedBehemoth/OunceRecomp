# Stand-in values: the STOPGAP ids

The old renderer (hr, the zoo and its sample files; deleted at `526ab61ce`) filled every value it did not compute the
game's way with a hard-coded or captured stand-in, tagged `STOPGAP(<id>)`. No stand-in is left in code: the game now
runs with libs' code and its own, so each value below comes from the code that makes it. The ids stay because other
pages, `games/oot/labels.txt` and `tools/dump` cite them.

Each row gives the game code that makes the value, a captured value where it is a useful check, and what is still
unread. "libs:" names the port. Marks: C read in the code; I inferred. `f_<addr>` is a function without a label.

## Environment and camera words

| ID | Game producer (captured value) | Not read yet |
|---|---|---|
| `env-b68-words` | env `0x240..0x25c` = the fluid's grid words `[scene+0xb68]+0x2860..+0x287c`, written by `fluid_update` (libs: `EnvFluid::gridWords`, `gsys::UpdateFluid`) | – |
| `env-eb4` | env `0x2a0` / `0x2a4` = `scene+0xeb4` and it / 24, stored by `scene_env_procedural_update` (12 in all seven samples) | the writer of `scene+0xeb4` |
| `player-g2ac` | env `0x2ac` = G`+0x2ac`, from `f_832c4c40`'s local `sp+0x220` (0 in all samples) | the local's writers |
| `player-param-word` | env `0x23c` = G`+0x2a8`: `player_param_env_words_set` 0x80a634d0, word 0 of the `game__player__PlayerGameParam` sub-struct at `+0x3d0` (1.17 child, 1.68 adult) | the field's key name |
| `wind-direction` | env `0x264..0x26c` = `scene+0xdec..+0xdf4`, written by the wind object W's vfunc `+0x140` (W = `[[[g_84c9e898]]+0x578]`, `f_803e9130`) | W's vfuncs `+0x138` / `+0x140` |
| `light-palette-intensity` | env `0x540`, `0x560`, `0x470`: the palette's FieldObjCharaLightIntensity, SubCharaLightIntensity and AddSpecLightIntensity replace the Intensity of `dir_chara_field_obj`, `dir_chara_sub` and `dir_add_spec` (four captures match to the bit) | the writer of the light objects' `+0x178` |
| `add-spec-blend` | env `0x480` = normalise(lerp(d_main, d_add, `[scene+0x1530]`)), or d_add alone when the rendering mode byte `[g_84e5e258]+0x2e5` is 1 or 6 (`scene_env_procedural_lights` 0x80493714..0x8049384c). Field captures: weight 0; Deku: d_add | the writer of `[scene+0x1530]` (run request G3) |
| `rain-exposure-weather` | `scene_env_wm_apply` stores `scene_env_value_get` value 0x5e at `[scene+0xdcc]` (0x803de1d4). The Kokiri capture's 0.4 matches `Kokiri.game__wm__ResWeatherInfluenceParam` (I) | how a weather influence enters `scene_env_value_get` |
| `cam-range-sign` | −1, or 0 once the graphics system's range flag is set (libs: `gsys::ViewBlockDepth::rangeSign`; the old note read it as `g_84e9f6c0`) | the flag's writer |
| `m19-default` | c3 m19 words 0..15 (zeros and a 3x4 identity in the Sage Room): `ubo_model_scene_view_write` 0x80364ee0's default, overwritten by `f_8007b3c0` for some views (I) | – |
| `m20-zero` | captured {1/w, 1/h', 1, 1, 1, h'/h, 0, 1}, h' = 1088 | m20's writer |
| `world-offset-full` | `f_80828170` puts the whole translation in c4 `+0x40` when `[[model+0x48]+0x70]` bit 0 is set ([gsys: models](../../libs/docs/gsys-models.md)) | that byte's writer |
| `world-wind-affect-ratio` | `p_world_wind_affect_ratio` (c5 `+0x35c`): `f_82dfa8a0` 0x82dfc08c..0x82dfc258 writes it per actor to every material of `[actor+0x270]`'s model through `f_809856a0` (the files have 0, the game 1) | – |
| `mirror-rendering-mode` | the rendering mode byte `[[g_84c9e740]]+0x2e5` (libs: `EnvPlayer::renderingMode`), written by `scene_rendering_mode_apply` from `gfx_system_update` | – |

## Frame order and models

| ID | Game producer | Not read yet |
|---|---|---|
| `xlu-order` | the order of the Xlu job list (key `0x1a`) | the list's sort ([frame-passes](frame-passes.md)) |
| `half-copy` | `pass_half_color` (step kind 5 of `layer_scene_layers`; libs: `gsys_SceneColor.h`, `gsys_Layer3D.h`) | – |
| `skeleton-calculator` | a skeleton with a calculator object (h`[SK+0x4a]` != 0xffff, `[SK+0x50]` != 0) runs the calculator's virtual `+0x10` at bone h`[SK+0x4a]`; its matrices come from game logic (Player_Child, Enemy_ReDead, Enemy_Peahat, Obj_TBox_A_01, Obj_Plant_MagicBeanLeaf) | – |
| `lod-table` | `model_lod_table_write` 0x80516d50 and the scene LOD rule (libs: `gsys_ModelUnit.h`, `gsys::EvalSceneLodRule`; [gsys: models](../../libs/docs/gsys-models.md)). The owner's S`+0x1510` is the height (1080), `+0x1514` 1, `+0x1518..` the scale per kind (5, 1.5, 1, −1) (`mirror_draw_46` at present 1500) | the start LOD (`[x23+0x2c]`, 0x8009e2b0); the writers of Q`+0x38`, `+0x3c`, b`+0x84`, Q`+0x88` bit 5, `[mgr+0xe20]` bit 22 and S`+0x1510..+0x1524` (`f_80b49ce0` / `f_80b49ee0` store an object's +0x1510 / +0x1514 / +0x1518, not yet tied to S) |
| `bake-stream-base` | `bake_scene_stream_update` 0x8083fba0 names the bkres files from its own scene name (libs: `gsys_BakeStream.h`) | – |
| `bake-load-order` | on a fresh scene the files load in request order: slot i holds the i-th wanted file (`verify_hf_batch15`'s slots 0..10 and 12 agree; [light-probes](light-probes.md) "The slots") | the loader's completion order when the player crosses a cell edge |

## Sky, palette and exposure

| ID | Game producer (captured value) | Not read yet |
|---|---|---|
| `weather` | the weather state and the blend between time-table entries ([palette-chain](palette-chain.md); libs: `gsys_WorldEnv.h`) | libs: `WorldEnv::SelectPalettes` (`gsys_WorldEnvPalette.cpp`) |
| `worldparam-defaults` | the `WorldParam` constructor's defaults for absent fields (`VolumeFogStartDistance` 1, `VolumeFogEndDistance` 200 from the Deku Tree capture) | the constructor |
| `palette-defaults` | the `ResEnvPalette` constructor's defaults (SfParam_far 15000, SfParam_density 0.85, SfParam_oppositionscale 3, the ambient probe scales 1, RainExposureRate and HumidityWetRatio 0) | the constructor |
| `ev-adapted` | EV' = `scene_env_value_adjusted` `f_803d94b0` (index 0xd) from `exposure_light_readback` 0x80357060's moving averages of the GPU sums (libs: `gsys_SceneShadingAnalyzer.h`, `gsys_LightExposure.h`) | – |
| `exposure-tint` | the exposure object's `+0x3a8` (1, 1, 1, 1 in both captures) = palette colour 0x52, stored by `scene_env_wm_apply` 0x803dab48 (I) | confirm colour 0x52 |
| `tonemap-kp` | `HdrComposeParam`.cBaseParam k = p = 1 (Sage Room) | the writer |

## Terrain

| ID | Game producer (captured value) | Not read yet |
|---|---|---|
| `terrain-lod` | the ranges and `gsys_user0` rows (libs: `tera::SceneViewSetup`, `tera::GroundSelect`; [tera](../../libs/docs/tera.md)); f10 = 0.75 from `[g_84e5e258]+0x2e9` | the writer of byte `0x2e9` |
| `terrain-occluder` | `tera_view_mask_build` 0x8043d720 tests each record against the occluder O = `[entry0]+0xd0` (set at 0x80b0d2dc) with the box test (libs: `tera::ViewMaskBuild`) | – |
| `terrain-class` | view`+0x39` = clamp(data+7 − view`+0x37`, 0, 2), view`+0x37` from `tera_view_select`'s eye-height loop 0x80a3c444..0x80a3c45c; the corner samples `f_83ab6580` / `f_83ab6450` | the NormalFar material's program per pass |
| `terrain-deformer-y` | `tera_view_mask_build` widens a record's y range by the scene's deformer list at `scene+0x2d58` | the list's writer |
| `terrain-material` | the colour programs' c5 words that differ from the archive defaults (the same in four samples; not in the files) | the material block's writer |
| `terrain-fade` | the bake-to-probe fade: sat(d/55 − 5/55) in the Deku Tree, sat(d/27 − 5/27) elsewhere (captured) | the per-scene source of the distances |
| `terrain-morph-y` | the corner heights of the morph distance equal the eye's y (captured) | the tile block's writer |
| `terrain-bake-category` | the adult / child bake file is picked by a category hash per map | the selection code |

## Shadows

| ID | Game producer (captured value) | Not read yet |
|---|---|---|
| `shadow-mode` | `pass_opaque_xlu` 0x80a47660 calls `pass_sun_shadow` at one of three points by `[[x21+0x168]+0x1eb8]` and `+0x1e98` bit 0 | the writers of `+0x1eb8` and `+0x1e98` bit 0 |
| `rendering-mode-links` | `scene_rendering_mode_apply` 0x80ea2840 sets `+0x4e0` and `[env+0xdc8]` from the mode byte b`[[g_84c9e740]+0x2e5]`: no cascades in modes 1, 4 and 6; env `0x4cc` = (mode == 1) ? 0 : 1 ([gsys: shadows](../../libs/docs/gsys-shadows.md)) | the read through the env's vfunc `+0x180`, the store of L`+0xae8`, the writers of `+0xa40`, `+0x19f8` and `[mod+0x360]` |
| `shadow-env-words` | `scene_env_procedural_update` from `ModelSceneEnvParam` Default.bgyml and the shadow quality object (env`+0xb30`): `0x700..0x70c` (0.01, 0.005, 3, 1), `0x430..0x43c` (0.001, 0.0005, 2, 0), `0x410` margins 1, `0x420` fade (0.0125, 1), `0x428` 0.4 (libs: `gsys_Env.h`) | – |
| `shadow-focus` | the per-view entry's `+0`: the depth grid's depth, eased by `view_focus_smooth` `f_8035d270`, read by `sun_shadow_split_update` (libs: `gsys_View.h`, `gsys_Env.h`) | – |
| `shadow-sampler` | the sampler the game binds with the system shadow textures | all of it |
| `static-shadow-gate` | the static depth shadow and env `0x3e0..0x3ec` follow `[env+0xfa8+0x22d]` == 1 and `[env+0xe35]` & 0x60 == 0 (`gsys::ApplySceneBancShadowSetting`) | the writer of the 0x60 bits |
| `static-fade-words` | `0x404` = `0x400` + 5 (`[sobj+0xc24]`, a `LocalShadowManager` constructor default); X = `[[scene+0xcf8]+0x528]` (25 in every capture): `0x3c8` = max(X − SsaoDistDampWidth, 0), `0x3cc` = max(X, 0.01) | the writer of `[[scene+0xcf8]+0x528]` |
| `static-bias` | the coarse static map's depth bias; fitted to the Kokiri capture's #3655: constant 1000 r, slope 5, clamp 0.005. The static map's passes: `gsys_StaticShadowDraw.cpp` | where the coarse map's bias is set |

## Foliage

| ID | Game producer | Not read yet |
|---|---|---|
| `foliage-ctx` | `vegetation_ctx_update` 0x80587c80 (libs: `gsys::FoliageCullContext::UpdateCtxBlocks`) | – |
| `foliage-blocks` | the manager's blocks `[[g_84e42540]+0x120]` +0x18 / +0xa8 / +0x130 / +0x1b8 / +0x250 / +0x2d8 / +0x3e8 (moss) / +0x4f8 (forest): `vegetation_shoot_param_register`, `f_80cabe50`, `f_80cae3f0`, `vegetation_flower_params` (libs: `gsys_FoliageParam.cpp`) | – |
| `moss-user3` | the moss and forest stages' `gsys_user3` (0x1840) is the gather list `b+0x1b0`: `actor_records_read_a` 0x82c1d750 resets its counters, the GPU gather writes the rest (libs: `gsys_FoliageGather*.cpp`) | – |
| `forest-params` | the forest's 0x5400 block: `vegetation_tex_param_block_pack` 0x80cb3c40 (libs: `gsys_FoliageParam.cpp`) | – |

## Probes and the env cube

| ID | Game producer (captured value) | Not read yet |
|---|---|---|
| `volume-flags` | `scene_env_procedural_update` 0x8049815c / 0x80498180 from the Volume0..7 flags (`f_80b021e0`, a hash map at `[[obj+0x30]+0xb0]`): `0x440` = Volume3 ? 0 : Volume1 ? 1 : scene`+0x1178` bit 5; `0x444` = Volume0 and not Volume2 (1, 1 in all six captures) | what fills the map |
| `probe-slot-owner` | `model_probe_point_update` 0x8050d9f0 (libs: `gsys_ModelComponent.h`) takes the slot and stamps the point: the centre of the model box `+0x3b8` / `+0x3c4` through the world matrix `+0x31c` | the box's writer; the two other owners `f_80984c60`, `f_831f6210` |
| `lpi-view` | mgr `+0x2a0`, bound by `cull_gpu_dispatch` 0x80364080; captured: the view 3x4 and projection of `gsys_context` +0 / +0x70, then (−1, 0.5) | its writer |
| `lpi-inner-mask` | `f_802a67c0` binds `[[scene+0xb60]+0x10]` + idx × 0x318 and that + 0xf8 | the pass that draws them |
| `probe-reference` | the game binds `0x823c0580` (its C copy at base + 0x140, `gpu_calc_block_create` 0x80c5c5a0); the table at `0x823c0540` (C at + 0x80) has the same contents | – |
| `cube-eye` | `env_cube_frame_setup` 0x8035dbb0 reads unit `+0x278` = `[[scene]+0xbf0]+0x20` (`env_cube_unit_position` 0x8034d910); in the captures it is the camera's look-at point (I) | that object's writer |
| `cube-near-far` | the face camera blocks' near / far, entry `+0x184` / `+0x188` (0.1 / 10000 captured) | their writer |
| `sky-light-w` | the light block's `+0x0c` (P`+0xaf0`), 1 in every capture | P`+0xaf0`'s writer |

## Volume fog

| ID | Game producer | Not read yet |
|---|---|---|
| `fog-state`, `mirror-fog-state` | the `SceneContext` clock `+0x188`, frame `+0x1c4`, wind `+0x1f0`, z power `+0x18c` / `+0x1ac` and height-map layer `+0x1ec`, summed over frames by `volume_fog_update` 0x80491580 (libs: `gsys_VolumeFog.h`) | – |
| `mirror-fog-areas` | the VolumeFogArea records (the area component's record sets, `f_80df8aa0`) and the height map (`scene_env_height_map_params_b`; libs: `gsys_VolumeFog.h`, `gsys_HeightMap.h`) | – |
| `fog-history` | the froxel volumes kept across frames; the history word is 1 in every capture | – |
| `fog-water-sets` | the five water sets: `scene_env_procedural_update` 0x80498024..0x804980dc from stack sets at 0x804960e4.. | the stack sets |
| `fog-static-shadow` | the static depth shadow map | – |
| `fog-projection` | `ubo_projection_tex_write` 0x80426710's projection B texture | – |
| `fog-height-map-tex` | the `GameBancParam` height map texture | – |

## Effects

| ID | Game producer (captured value) | Not read yet |
|---|---|---|
| `vfx-cb3` | `NnVfx3CustomShaderConstantBuffer3` (u7, 0x200 bytes); its name is bound by `vfx_custom_shader_slot_names` 0x801a2530 ([vfx.md](vfx.md)) | its writer |
| `vfx-wind` | `[sys+0xea0]` (libs: `nn::vfx::System::SetWind`), set by `f_832c4c40` at 0x832c7234 from the world's wind object (direction × speed) | – |
| `vfx-camera-area` | the Camera user's area properties ([vfx-sim.md](vfx-sim.md) "The Camera user") | their writers |
| `vfx-tie` | the engine's `std::sort` of the draw entries; libs keeps it step for step (`vfx_DrawEntrySort.cpp`), so equal keys end in the engine's order | – |
| `vfx-c13-30` | `[[sys+0x1030]+0x22d0]` (libs: `VfxSystem::unk22d0`; 1.57 in the HF capture) | its writer |

## Water

| ID | Game producer | Not read yet |
|---|---|---|
| `water-view-test` | `water_volume_view_list_build` 0x8034cea0: the instance's view bits and its sphere against the frustum (libs: `gsys_Water.h`) | – |
| `water-volume-index` | idx = item`+8` + 0x40 for a model item | item`+8`'s writer |
| `water-sim` | `view_system_slots_env_write` at 0x803504ac binds the water surface sim `[scene+0xc58]` record view × 0x8b8 + 0x718 while `+0x1e4` > 0, else `[g_84ea1ba8+0x18]` (libs: `gsys::WriteViewSystemSlotsEnv`) | – |

## Post chain

| ID | Game producer (captured value) | Not read yet |
|---|---|---|
| `dof-params` | `pass_dof_stage` 0x8027f550's parameters (Sage Room: cParam0 (0.75, 2^0.75, 5600, 0), the far ramp 550.75..3006.75) | the writer |
| `bloom-near-far` | the camera's near and far (libs: `gsys_Bloom.cpp`) | – |
| `post-sampler` | the post passes' samplers | their descriptors |

## Textures

| ID | Game producer | Not read yet |
|---|---|---|
| `missing-texture` | `g3d_res_bind_textures` `f_80380230` -> `texres_request_retry_dummy` `f_831ded30`: `DummyTextureForEvent` when `[bindarg+0x1d]` is set, else none ([texture-fallback](texture-fallback.md)) | the setter of `[bindarg+0x1d]` |
| `lightmap-slots` | the lightmap samplers (slots 30, 31) | their binder |
