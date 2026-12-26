# The pass functions

The engine's drawing passes (the functions named `pass_*` or `layer_*`, and those [pass-manifest](../pass-manifest.md)
names as a pass's owner: 205 functions, 129,631 instructions) are translated into libs, with the few exceptions below. Where
each one is now: search its label or address in `libs/`, or read the area's page in `libs/docs/` (`gsys-post.md`,
`gsys-shadows.md`, `gsys-environment.md`, `gsys-frame.md`, `agl.md`, ...). The game functions the passes still call are in
[the plan of libs](../../libs-cpp-plan.md#the-calls-into-the-game-that-are-left).

## Open

| Function | Size | Why it is left |
|---|---|---|
| `camera_view_loop` 0x804e48c0 | 1,469 | draws nothing; our field of view and picture shape settings patch it (`graphics.c`, `oot_probes.c`) |
| `lyr_hook_30_gpu_timing` 0x80350b40 | 1,049 | draws nothing; reads the GPU's time for the resolution code. One of the 7 copies of the view block update ([hooks](hooks.md)) |
| `pass_shadow_copy` 0x83572be0 | 365 | written (`gsys_DebugColorDraw.cpp`), not tested: the debug draw that changes the picture's colours |

## Stays the game's

Nothing to translate in these: they draw nothing, or run on the game's side before the hand-over.

- Set-up only: `layer_suspend_apply` 0x80528d80, `layer_suspend_by_id` 0x80e9f810, `layer_3d_ctor` 0x80f8ef70,
  `layer_base_create` 0x80f8f010, `layer_register` 0x80f8f5b0, `layer_3d_create_named` 0x81194420, `layer_enable_set`
  0x811945c0, `layer_3d_create` 0x81194640, `layer_2d_create` 0x831e0b40, `pass_viewport_block_init` 0x834a7d10,
  `layer_camera_get` 0x83b17390, `layer_suspend_mask_collect` 0x83b70320.
- Choose the layers' jobs before recording, no NVN call: `layer_jobs_build` 0x80072960, `layer_jobs_collect` 0x80072f80.
- Per frame on the game's side, before the hand-over (libs has `RenderPipeline::CreateViewPasses`; the game's is not hooked):
  `pass_view_passes_create` 0x80553cd0 and the pass keys it makes: `pass_key_target_channels` 0x805559f0,
  `pass_key_depth_shadow_cascade` 0x80555a90, `pass_key_zprepass` 0x80555c30, `pass_key_static_depth_shadow` 0x80555e40,
  `pass_key_base_static` 0x80555f00, `pass_key_base` 0x80b659c0, `pass_key_outline` 0x8360e4d0, `pass_key_gbuffer_opa`
  0x8360e5f0, `pass_key_gbuffer_xlu_seal` 0x8360e740, `pass_key_gbuffer_opa_blend` 0x8360e870, `pass_key_gbuffer_xlu_to_opa`
  0x8360e9a0; `pass_shading_set_flag` 0x836c2ce0 (a flag read).
- `pass_scene_pipeline_entry` 0x806602e0: only chooses by the event's kind; `pass_scene_pipeline` itself is libs'.
- `layer_display_update` 0x806731c0: the game side of the display, no NVN call.
- `pass_weather_copy` 0x81199f00: only checks an object's type, no NVN call.

## Paths no run has reached

The translated passes were compared with the game's calls in Hyrule Field and the Deku Tree (a check, gone since). What those
two scenes do not reach is untested, or was only run with its setting forced or with test objects:

- Snapshots: `pass_snapshot` (`gsys_Snapshot.cpp`; the list is filled when an actor with a Snapshot component is made,
  `game__component__SnapshotParam`, 0x82ed7500, `texdata_snapshot_textures`, 0x831f93a0; no such actor in either scene) and
  `pass_snapshot_models` (`gsys_SnapshotModels.cpp`). The light clusters of the snapshot were not compared.
- Local shadows (`gsys_LocalShadowResolve.cpp`, `gsys_LocalShadowMap.cpp`): no scene has a local shadow light. Run with test
  objects only: the casters' effect draw, the stored maps' draw `f_831e5990`, a map made anew, the dynamic texture of a map,
  `pass_local_shadow_updatable`, `pass_local_shadow_static`. The half depth variant was not run.
- Sun shadow (`gsys_SunShadow*.cpp`): the variance shadow map, `pass_static_shadow_depth`, the reduced depth and the shadow
  mask were compared with their settings forced in Hyrule Field. Not run: the other filters of the reduced depth, the shadow
  mask at half size, the static shadow in its own memory, the shadows of other lights drawn by this pass. Both places that end
  a view's shadow release everything, so the game never reduces.
- Forced only: `pass_bilateral_grid` and its compute (`gsys_BilateralGrid.cpp`; a given mask texture untested),
  `pass_ao_bilateral` (`gsys_ScreenSpaceOcclusion.cpp`; another depth target size, other depth modes and showing the
  result are untested), the second event kind of `pass_vrs_bilateral` and the radial blur texture
  (`ColorCopyPass::EndTargets::Draw`, `gsys_SceneEnd.cpp`).
- Test input only: `pass_motion_blur`, `pass_radial_blur`.
- Not run: `pass_stars` (`gsys_Stars.cpp`); the debug passes `pass_visualize_debug`, `pass_visualize_opa_debug`,
  `pass_pick_debug` (`gsys_DebugPasses.cpp`; the shape draw 0x83613d40 is still the game's); `pass_pause_texture`
  (`Layer::PreDraw`: it makes no NVN call in either scene or when the pause menu opens; its copies, dither and capture
  were never reached).
- SMAA (`gsys_Smaa.cpp`): runs with `render_scale` below 100%. Network kinds 1 and 2 have no network in this game and are
  untested. `pass_smaa_edge` has a compute and a graphics version; which one the scenes run was not looked up.
- `dynres_config_update` (`gsys_ResolutionControl.cpp`): equal at 100%, 50% and over 2,801 faked updates. Not reached: two
  camera angle branches that an earlier test always catches; the flag that makes no level the first.
- Depth: `depth_buffer_effects_end` from the linear depth and in a compute list; `pass_depth_buffer`'s drawing of the last
  frame's textures (`f_8351d020`, only the clears ran); `pass_occlusion_depth`'s colour target and queries with virtual
  functions of their own; the G-buffer's merge in `pass_linear_depth_grid`; `pass_compute_12x1`'s copy of the colour drawn
  before, its debug colour and block ranges; `pass_soft_edge_depth`'s copy within the list; `pass_scene_depth_helper`'s
  motion buffer and the second camera kind.
- `f_802a81e0`: the rectangles (values, texture, mesh draw). No scene asked for one.
- `pass_decal_ao` and its layer draw (`gsys_DecalAo.cpp`): neither scene draws one.
- Water volumes (`gsys_WaterVolumeDraw.cpp`): cylinders, volumes that are one of a model's instances, and a frame that draws
  the pass with no volume in its list.
- Foliage: the dispatches without the unified draw list (`DispatchDrawLists`, `DispatchGridDrawLists`) and the objects'
  own dispatches; `pass_vegetation_compute`'s foliage in the frame's own list and the view that skips it.
  `pass_camera_alpha` draws in the Deku Tree (which shapes is not known); in Hyrule Field only its compute runs.
- `pass_sky_lut`: the second and third tables and the fill. The sky (`gsys_SkyDraw.cpp`): options of the program the two
  scenes do not use.
- Cubes: `pass_env_cubemap`'s copy of all six faces and the array of cubes; `CubeTarget` faces at double size or with a
  depth texture; bake lights in the faces, cube arrays, `ClearFaces`; clearing a block compressed cube (`f_8353c990`); the
  light sums of a finished cube (`CubeTarget::GatherSums`), the pool's filter listener, the Gaussian blur
  (`CubeTarget::BlurLevels`, `CopyBlurred`), `FilterCube`, and the copy back into the cube (`CubeTargetRef::CopyTo`,
  `OutputObject::Draw`). What the scene adds to a face (`gsys_CubeFaceDraw.cpp`): the effects, the sky models, the cube
  with one model and the second event kind.
- The cubes' filter (`agl_CubeFilter.cpp`): both scenes use only the filter object, in the cube itself. Cube arrays and a
  roughness curve that is on are untested. When too few samples lie above the surface, the game's loop in `MakeSamples`
  seems not to end; libs stops.
- Bake lights (`gsys_BakeLightDraw.cpp`): the main view (its flag is off in both scenes) and infinitely long vectors.
- Fluid (`gsys_FluidSim.cpp`): the change of layer, the event's programs, the last step of flag 21; the clear and first step of
  a new area ran but were not compared. The fluid's depth and fog (`gsys_FluidFog.cpp`) were compared in the Deku Tree only.
- Fog: which options of the volume fog's program (`gsys_VolumeFogDraw.cpp`) the scenes use was not looked up (area storages,
  occlusion data, the option of flag 0); `gsys_FogPrepass.cpp` without a half depth or without the fluid's depth; the small
  fog effects (`SceneDispatchSource::DrawReduced`) were compared by calls only.
- Exposure: Hyrule Field makes all three sums, the Deku Tree one. Whether a parent's value is ever used (`GetParent`) was not
  looked up.
- Effects' draws on the scene's side (`sysbind_system`, `gsys_VfxSystemBind.cpp`): the named view, the third view and the
  clouds in a cube map's face were not checked for being reached.
- The record draws (`gsys_RenderJob.cpp`, `gsys_MaterialBind.cpp`): no scene was seen to draw an index stream or blended
  vertex buffers.
- An unexplained difference seen with the check: `BindTexture` of textures 0x10 and 0x11 in a few jobs of some runs; libs
  against libs showed it too. Inherited blocks of the cube's jobs are not proven on the console.
