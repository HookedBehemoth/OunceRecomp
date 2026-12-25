# Game functions libs still calls in a frame

Which game functions libs can still call while it draws, and what each one does. The list itself is the inventory
`work/oot/boundary.tsv` (the build writes it); libs declares each with `GUEST_CALL` and the build writes its call into the game
([the typed boundary](../../boundary.md)). `libs/src/guest/guest_CallCounts.cpp` logs how often each one ran (`frame spine: call back`
lines, presents 600 to 800). Porting one moves its definition into libs and removes its inventory row.

The tables below hold the draw-related ones. Their counts a frame are from older logs: Hyrule Field (walking) and the Deku
Tree from an earlier build, the market, Kokiri and the pause menu from l92_walk, l92_kk and l92_menu. "–": not called in
that log; many of these are debug draws, other modes of the game, or other scenes. The other rows lead back to
our code, are helpers, or are game logic that stays (`resource_handle_*`, `actor_model_list`, `light_actor_restart`).

- "With its callees" follows direct calls only and stops at functions we replaced. Calls through tables or objects are not
  followed: "none found" does not prove that a function draws nothing.

## They lead to draws

A draw, dispatch, clear or texture copy is in the function or in a function it calls directly.

| Function | Hyrule Field | Deku Tree | Market | Kokiri | Pause menu | Own size | With its callees | Draws itself |
|---|---|---|---|---|---|---|---|---|
| `sky_bake_on_demand_gate` 0x80291850 | 2.0 | 2.0 | – | – | – | 62 | 4577 | – |
| `color_copy_last_draw` 0x80697ce0 | 1.0 | 1.0 | – | – | – | 76 | 3776 | – |
| `color_copy_end_draw` 0x80696dd0 | 1.0 | 1.0 | – | – | – | 231 | 2540 | – |
| `pass_end_view_images` 0x80291950 | 1.0 | 1.0 | – | – | – | 87 | 2334 | – |
| `sky_model_draw` 0x802b9490 | – | – | – | – | 6.0 | 277 | 772 | yes |
| `pass_cubemap_filter_caller` 0x8086e790 | – | – | – | – | – | 231 | 12917 | – |
| `layer_display_draw` 0x835632e0 | – | – | – | – | – | 91 | 4179 | – |
| `layer_dither_draw` 0x835a2090 | – | – | – | – | – | 175 | 4133 | – |
| `view_helper_object78_draw` 0x83579320 | – | – | – | – | – | 63 | 3401 | – |
| `layer_debug_draw` 0x83562810 | – | – | – | – | – | 220 | 3278 | – |
| `blit_overlay` 0x83539e90 | – | – | – | – | – | 221 | 2744 | – |
| `debug_object_draw_a` 0x835725b0 | – | – | – | – | – | 8 | 2090 | – |
| `shadow_cascade_debug_draw` 0x835666b0 | – | – | – | – | – | 376 | 2009 | – |
| `smaa_graphics` 0x815020a0 | – | – | – | – | – | 89 | 653 | – |
| `probe_objects_draw` 0x835bc620 | – | – | – | – | – | 47 | 531 | – |
| `ndsr_network_run_kind2` 0x815022c0 | – | – | – | – | – | 50 | 190 | – |
| `ndsr_network_run_kind1` 0x81502210 | – | – | – | – | – | 44 | 179 | – |

## They record other commands

State, barriers, submits; no draw found.

| Function | Hyrule Field | Deku Tree | Market | Kokiri | Pause menu | Own size | With its callees | Draws itself |
|---|---|---|---|---|---|---|---|---|
| `color_copy_draw` 0x806986e0 | 1.0 | 1.0 | – | – | – | 462 | 2529 | – |
| `grid_occluder_draw` 0x834bd0e0 | 1.0 | 1.0 | 1.0 | 1.0 | 1.0 | 240 | 1072 | – |
| `volume_mask_draw` 0x834c47d0 | – | – | – | – | – | 136 | 4999 | – |
| `color_copy_second_draw` 0x80696910 | – | – | – | – | – | 301 | 3009 | – |
| `shadow_target_debug_draw` 0x835698a0 | – | – | – | – | – | 4 | 2484 | – |
| `pass_before_xlu` 0x8360d820 | – | – | – | – | – | 97 | 1544 | – |
| `reduced_depth_draw` 0x8351d360 | – | – | – | – | – | 225 | 280 | – |
| `debug_view_flip` 0x806dc370 | – | – | – | – | – | 104 | 264 | – |
| `draw_holder_finish` 0x834bb6b0 | – | – | – | – | – | 35 | 176 | – |
| `color_copy_optional_draw` 0x831f7f00 | – | – | – | – | – | 141 | 141 | – |
| `layer_list_submit` 0x835397a0 | – | – | – | – | – | 55 | 55 | – |

## They write GPU memory only

| Function | Hyrule Field | Deku Tree | Market | Kokiri | Pause menu | Own size | With its callees | Draws itself |
|---|---|---|---|---|---|---|---|---|
| `local_shadow_memory_remake` 0x80c4f3f0 | – | – | – | – | – | 230 | 7978 | – |
| `debug_view_write` 0x800700a0 | – | – | – | – | – | 170 | 275 | – |
| `layer_display_restart` 0x83563500 | – | – | – | – | – | 65 | 95 | – |
