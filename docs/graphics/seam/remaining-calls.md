# Game functions libs still calls in a frame

Which game functions libs calls while it draws a frame, and what each one does. Made by reading the code and the `call back` lines of
two logs (Hyrule Field and Deku Tree, 67% render scale, frame 800). The game was not run for it.

## Totals

| Kind | Functions | Own instructions |
|---|---|---|
| draws (its code reaches a draw, dispatch, clear or copy) | 13 | 2460 |
| records other commands (state, barriers, submits) | 15 | 2858 |
| writes GPU memory only | 2 | 111 |
| leads back to our code | 21 | 16190 |
| helper: none of these found | 78 | 4856 |

- A function called through its address is counted once.
- "With its callees" follows direct calls only and stops at functions we already replaced. Calls through tables or objects are not
  followed. So "none found" does not prove that a function draws nothing. The delegates (`f_8028f3b0`, `f_8047c620`, `f_802abdf0`) call
  a stored function that the log does not name.
- Functions that libs calls but that no call reached in these two scenes are not in the tables. There are about 80 in engine_CallList.h.

## They draw

| Function | Calls a frame | Own size | With its callees | What |
|---|---|---|---|---|
| `layer3d_frame_output` 0x8027aa60 | 1.00 | 291 | 10671 | end of the 3D layer: output and debug draws |
| `vfx_particle_renderer_inst_draw` 0x81291e00 | 157.23 | 177 | 5477 | draws the particles; libs has `ParticleRenderer::Draw` (virtual) |
| `sky_bake_on_demand_gate` 0x80291850 | 1.74 | 62 | 4317 | bakes the sky when asked |
| `pass_shadow_after_ao` 0x80656e30 | 1.00 | 322 | 4161 | shadow pass after the ambient occlusion |
| `color_copy_last_draw` 0x80697ce0 | 0.87 | 76 | 3776 |  |
| `noise_gen_holder_render` 0x80291c60 | 0.87 | 214 | 3714 | noise textures |
| `map_frame_hook` 0x8048d2f0 | 0.87 | 402 | 2828 | map texture |
| `color_copy_end_draw` 0x80696dd0 | 0.87 | 231 | 2540 |  |
| `f_80291950` 0x80291950 | 0.87 | 87 | 2334 |  |
| `occl_grid_item_callback` 0x8067c110 | 3.00 | 128 | 1260 | occlusion grid dispatch, as a queue item (virtual) |
| `sky_model_draw` 0x802b9490 | 0.02 | 277 | 772 | sky model |
| `pass_silhouette` 0x8360dcd0 | 1.00 | 99 | 372 | silhouettes |
| `cull_geometry_draw_view` 0x8006fc90 | 1.00 | 94 | 296 | debug geometry of the culling |

## They record other commands

| Function | Calls a frame | Own size | With its callees | What |
|---|---|---|---|---|
| `color_copy_draw` 0x806986e0 | 0.87 | 462 | 2529 | the effects with a copy of the color (and the next two) |
| `post_pass_at` 0x8027f2b0 | 2.00 | 57 | 1997 | the passes at a point of the post effects |
| `dynres_gpu_timestamps` 0x8074b190 | 2.00 | 182 | 1252 | GPU time stamps (virtual) |
| `probe_capture_step4` 0x83620810 | 1.00 | 111 | 1163 | light probe capture |
| `grid_occluder_draw` 0x834bd0e0 | 1.00 | 240 | 1072 | occluder grid draw state |
| `depth_buffer_frame_end` 0x80272ae0 | 1.00 | 63 | 1040 | submits with the last depth work |
| `depth_buffer_last_end` 0x80270700 | 1.00 | 44 | 1021 | submits with the last depth work |
| `output_object_begin` 0x809ef7f0 | 1.00 | 768 | 902 | output image set-up |
| `frame_list_end_submit` 0x806668b0 | 4.61 | 282 | 845 | end, submit, wait |
| `job_gpu_sync` 0x8007de00 | 2.61 | 251 | 814 | submit and wait in a list |
| `shading_rate_set` 0x8065f690 | 0.87 | 114 | 407 | shading rate |
| `vfx_compute_program_bind` 0x81269c40 | 144.91 | 75 | 345 | effects' compute binds; libs has `EmitterOwner::BindComputeProgram` |
| `pass_depth_copy_gate` 0x8028c510 | 1.00 | 96 | 168 | depth copy set-up |
| `job_sync_water_wait` 0x831fa4a0 | 1.00 | 63 | 63 | waits for the water job (virtual) |
| `shading_rate_finish` 0x806638b0 | 0.87 | 50 | 50 | shading rate |

## They write GPU memory

| Function | Calls a frame | Own size | With its callees | What |
|---|---|---|---|---|
| `f_836229c0` 0x836229c0 | 1.00 | 30 | 919 |  (virtual) |
| `f_80b19210` 0x80b19210 | 1.00 | 81 | 470 |  (virtual) |

## Lens flares and the effects' own functions

| What | Who draws it today | Size |
|---|---|---|
| Lens flares | libs draws them (`LensFlare::Draw`). Its call of the flare's draw function goes to the hooked `f_809d0690`, so it leads back. `lens_flare_parameters` 0x8356dd10 is a class cast, a helper. | 39 |
| `vfx_item_draw_3` 0x836d3430 | calls two optional callbacks around the hooked `vfx_draw_scene_method` (not reached in the two scenes) | 47 |
| `vfx_item_draw_6` 0x80279c60 | the same for the reduced-size effects, 3 a frame in Hyrule Field | 105 |
| Particles | `vfx_particle_renderer_inst_draw` 0x81291e00 (game), 157 a frame. With the sort, the modules and the draw call it is 5,477 instructions. libs has the code (`vfx_Renderer.cpp`), not connected | 177 |
| Volumes | `vfx_volume_renderer_draw` 0x805e5a20 to `vfx_renderer_draw_setup` 0x805e5a30 (game), 1.7 a frame | 275 |
| Checks around each draw | `vfx_gsys_renderer_pass_switch`, `vfx_renderer_modules_340/348/350`, `vfx_gsys_renderer_draw_check`, `vfx_gsys_eset_cull` (game), 94 to 183 a frame; libs has the code | 273, 31, 37, 38, 107, 356 |

## 2D and text: who draws it

The game does all of it. libs calls none of it. It is not planned until the user decides.

| Function | Own size | With its callees |
|---|---|---|
| `ui_layer_draw` 0x81557ca0 (walks the draw list) | 104 | 6,621 |
| `ui_picture_draw` 0x81550720 | 147 | 1,332 |
| `ui_text_draw` 0x8155cd80 | 162 | 1,335 |
| `ui_capture_draw` 0x8154ee50 | 86 | 1,183 |

The pane draws are reached through objects, so they come on top of `ui_layer_draw`. Their shared parts are counted in each. The glyph writing
(`font_glyph_cell_write_b`, text layout) is not in these numbers.

## Order

1. The particles: `vfx_particle_renderer_inst_draw` and the checks around it. Called most often, and libs has the code.
2. `vfx_compute_program_bind`: 145 a frame, libs has the code.
3. `vfx_renderer_draw_setup` with the volumes; `vfx_item_draw_3` and `_6`.
4. The other drawing functions, largest gain first: `color_copy_*`, `pass_shadow_after_ao`, `pass_silhouette`, sky bake, noise, map, `layer3d_frame_output`.
5. The state setters (shading rate, depth copy, output image).
6. Submits and waits: last, because every list depends on them.
