# Game functions libs still calls in a frame

Which game functions libs can still call while it draws, and what each one does. From the code of wt/agent-views3 with the
reduced target, with the calls a frame. Hyrule Field (walking) and the Deku Tree are from an earlier build's logs, the market, Kokiri and the
pause menu from l92_walk, l92_kk and l92_menu. Virtual calls (71 in engine_CallList.h) are not in the tables yet.

| Kind | Functions | Own instructions | Of them reached in the five logs |
|---|---|---|---|
| leads to a draw | 25 | 4158 | 10, 2263 instructions |
| records other commands | 18 | 3333 | 6, 1782 instructions |
| writes GPU memory only | 3 | 465 | 0, 0 instructions |
| leads back to our code only | 45 | 11586 | 16, 9111 instructions |
| helper: none of these found | 25 | 2036 | 7, 704 instructions |
| called through a stored address, not classified | 18 | 0 | 9, 0 instructions |

- "With its callees" follows direct calls only and stops at functions we replaced. Calls through tables or objects are not followed: "none
  found" does not prove that a function draws nothing.
- "–" in a scene: not called in that log. Many of these are debug draws, other modes of the game, or other scenes.

## They lead to draws

A draw, dispatch, clear or texture copy is in the function or in a function it calls directly.

| Function | Hyrule Field | Deku Tree | Market | Kokiri | Pause menu | Own size | With its callees | Draws itself | Held by |
|---|---|---|---|---|---|---|---|---|---|
| `layer3d_frame_output` 0x8027aa60 | 1.0 | 1.0 | 1.0 | 1.0 | 1.0 | 291 | 10671 | – | – |
| `sky_bake_on_demand_gate` 0x80291850 | 2.0 | 2.0 | – | – | – | 62 | 4577 | – | – |
| `pass_shadow_after_ao` 0x80656e30 | 1.0 | 1.0 | 1.0 | 1.0 | 1.0 | 322 | 4161 | – | – |
| `color_copy_last_draw` 0x80697ce0 | 1.0 | 1.0 | – | – | – | 76 | 3776 | – | – |
| `noise_gen_holder_render` 0x80291c60 | 1.0 | 1.0 | – | – | – | 214 | 3714 | – | – |
| `map_frame_hook` 0x8048d2f0 | 1.0 | 1.0 | – | – | – | 402 | 2828 | – | – |
| `color_copy_end_draw` 0x80696dd0 | 1.0 | 1.0 | – | – | – | 231 | 2540 | – | – |
| `vfx_star_ctx` 0x806559e0 | 1.0 | – | 1.0 | – | – | 301 | 2366 | yes | effects |
| `pass_end_view_images` 0x80291950 | 1.0 | 1.0 | – | – | – | 87 | 2334 | – | – |
| `sky_model_draw` 0x802b9490 | – | – | – | – | 6.0 | 277 | 772 | yes | – |
| `pass_cubemap_filter_caller` 0x8086e790 | – | – | – | – | – | 231 | 12917 | – | – |
| `layer_display_draw` 0x835632e0 | – | – | – | – | – | 91 | 4179 | – | – |
| `layer_dither_draw` 0x835a2090 | – | – | – | – | – | 175 | 4133 | – | – |
| `texture_copy_levels` 0x80939bd0 | – | – | – | – | – | 109 | 3444 | – | – |
| `view_helper_object78_draw` 0x83579320 | – | – | – | – | – | 63 | 3401 | – | – |
| `layer_debug_draw` 0x83562810 | – | – | – | – | – | 220 | 3278 | – | – |
| `pass_static_shadow_end` 0x81002bd0 | – | – | – | – | – | 26 | 3207 | – | – |
| `blit_overlay` 0x83539e90 | – | – | – | – | – | 221 | 2744 | – | – |
| `debug_object_draw_a` 0x835725b0 | – | – | – | – | – | 8 | 2090 | – | – |
| `shadow_cascade_debug_draw` 0x835666b0 | – | – | – | – | – | 376 | 2009 | – | – |
| `star_field_draw` 0x834c0e00 | – | – | – | – | – | 145 | 1683 | yes | effects |
| `smaa_graphics` 0x815020a0 | – | – | – | – | – | 89 | 653 | – | – |
| `probe_objects_draw` 0x835bc620 | – | – | – | – | – | 47 | 531 | – | – |
| `ndsr_network_run_kind2` 0x815022c0 | – | – | – | – | – | 50 | 190 | – | – |
| `ndsr_network_run_kind1` 0x81502210 | – | – | – | – | – | 44 | 179 | – | – |

## They record other commands

State, barriers, submits; no draw found.

| Function | Hyrule Field | Deku Tree | Market | Kokiri | Pause menu | Own size | With its callees | Draws itself | Held by |
|---|---|---|---|---|---|---|---|---|---|
| `vfx_item_draw_6` 0x80279c60 | 3.0 | – | 3.0 | 3.0 | 1.0 | 105 | 9324 | – | effects |
| `color_copy_draw` 0x806986e0 | 1.0 | 1.0 | – | – | – | 462 | 2529 | – | – |
| `probe_capture_step4` 0x83620810 | 1.0 | 1.0 | 1.0 | 1.0 | 1.0 | 111 | 1163 | – | – |
| `grid_occluder_draw` 0x834bd0e0 | 1.0 | 1.0 | 1.0 | 1.0 | 1.0 | 240 | 1072 | – | – |
| `output_object_begin` 0x809ef7f0 | 1.0 | 1.0 | 1.0 | 1.0 | 1.0 | 768 | 902 | – | – |
| `pass_depth_copy_gate` 0x8028c510 | 1.0 | 1.0 | 1.0 | 1.0 | 1.0 | 96 | 168 | – | – |
| `pass_gbuffer_vfx` 0x8360d430 | – | – | – | – | – | 153 | 12298 | – | effects |
| `volume_mask_draw` 0x834c47d0 | – | – | – | – | – | 136 | 4999 | – | – |
| `color_copy_second_draw` 0x80696910 | – | – | – | – | – | 301 | 3009 | – | – |
| `bloom_debug_draw` 0x8354c2e0 | – | – | – | – | – | 44 | 2529 | – | – |
| `shadow_target_debug_draw` 0x835698a0 | – | – | – | – | – | 4 | 2484 | – | – |
| `pass_pre_deferred_xlu` 0x8360a1b0 | – | – | – | – | – | 256 | 1946 | – | – |
| `pass_before_xlu` 0x8360d820 | – | – | – | – | – | 97 | 1544 | – | – |
| `reduced_depth_draw` 0x8351d360 | – | – | – | – | – | 225 | 280 | – | – |
| `debug_view_flip` 0x806dc370 | – | – | – | – | – | 104 | 264 | – | – |
| `draw_holder_finish` 0x834bb6b0 | – | – | – | – | – | 35 | 176 | – | – |
| `color_copy_optional_draw` 0x831f7f00 | – | – | – | – | – | 141 | 141 | – | – |
| `layer_list_submit` 0x835397a0 | – | – | – | – | – | 55 | 55 | – | – |

## They write GPU memory only

| Function | Hyrule Field | Deku Tree | Market | Kokiri | Pause menu | Own size | With its callees | Draws itself | Held by |
|---|---|---|---|---|---|---|---|---|---|
| `local_shadow_memory_remake` 0x80c4f3f0 | – | – | – | – | – | 230 | 7978 | – | – |
| `debug_view_write` 0x800700a0 | – | – | – | – | – | 170 | 275 | – | – |
| `layer_display_restart` 0x83563500 | – | – | – | – | – | 65 | 95 | – | – |
