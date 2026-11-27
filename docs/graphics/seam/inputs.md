# Inputs and resources

The uniform inputs that files do not give are the data contract of the seam. This page lists each one with its
game-logic source, and the loaded resources game code still reads. The STOPGAP ids are those of
[zoo-inputs](../zoo-inputs.md); marks are in the [seam overview](README.md#conventions).

## The uniform inputs as game-logic values

| Block | Input | Game-logic source | Mark |
|---|---|---|---|
| Shape (`gsys_shape`) | world matrix | the model group's 3×4 and scale, or the parent bone ([Models](models.md)) | C |
| | world offset (c4 +0x40) | derived by us from the matrix; the "full offset" flag comes from the actor's GameActorInfo row and the materials' render infos ([blocks-camera](../blocks-camera.md)); one byte's writer is U (`world-offset-full`) | C, U |
| | shape seed (c4 +0x34) | murmur3 of the placement's banc Hash: placement data | C |
| | bake words (c4 +0x84, +0x88) | the bake data element of the actor's model, by Guid ([light-probes](../light-probes.md)) | C |
| | probe slot | allocated per model by `model_probe_point_update`; ours to allocate | C |
| Skeleton | the palette | the bone poses handed over ([Models](models.md#where-a-pose-crosses-the-seam)) | C |
| Material (`gsys_material`) | wind affect ratio, local wind intensity | per actor, `model_component_calc` (`world-wind-affect-ratio`) | C |
| | other animated parameters | the animation object at `[mu+0x168]` and game-side setters (U) | U |
| | stop-effect colour scale, material id | U | U |
| Camera (`gsys_context`) | view, projection, near, far, fovy | the camera manager ([Camera](camera.md)) | C for the holder |
| | the clocks (m3) | summed by the engine from the frame step; ours to sum ([blocks-camera](../blocks-camera.md) "The m3 clocks") | C |
| | shadow focus | measured from depth by the engine; ours (`shadow-focus`) | C |
| Environment | sun, hemisphere, ambient, exposure value, fog, bloom | the palette of the world manager at the current time and weather (`weather`, `palette-defaults`; [Environment and lights](environment-and-lights.md)) | C for the chain, U for the weather blend |
| | player position, player parameter | the player's calc `f_832c4c40`: G+0x29c..+0x2ac, G = `[[g_84c9e740]]` (`player-param-word`, `player-g2ac`) | C |
| | wind speed, direction, clock | the wind object `[[[g_84c9e898]]+0x578]` (`wind-direction`) | C |
| | the hour (0x2a0) | the world clock (`env-eb4`) | C |
| | fluid grid words (0x240..) | the fluid object's grid origin: ours once the fluid sim is ours (`env-b68-words`) | C |
| | adapted exposure | ours: from our exposure sums (`ev-adapted`) | C |
| | rain, wet, caustics words | weather influence parameters of the world manager (`rain-exposure-weather`, `rendering-mode-links`) | I |
| | static shadow gate and fades | GameBancParam flags of the map (`static-shadow-gate`) | I |
| Per-view (`gsys_scene_material`) | ambient intensities and others | U ([blocks-camera](../blocks-camera.md) "Open questions") | U |
| Foliage context | wind, player boxes, interaction records | the wind object, the player, actors near the player ([Foliage and terrain](foliage-and-terrain.md#foliage-inputs)) | C for wind, U for the records |
| Volume fog | area records, height map | VolumeFogArea placements and GameBancParam ([fog](../fog.md)) | C |
| Effects | emitter set transforms, the wind word, area values | the ELink system; the wind object (`vfx-wind`, `vfx-camera-area`; [Effects](effects.md)) | C, U |

## Resources: who creates them and what game code still reads

Game code depends on the layout of loaded model files: the ModelUnit queries read bone names, parents and shape tables
straight from the relocated bfres. So hr's loader runs beside the game's file loading rather than replacing it: the
game keeps the CPU side of each file, and hr owns everything on the GPU side. Whether game code depends on loaded
bntx, bfsha or ptcl layouts in the same way is U beyond the rows below.

| Resource | Game functions | With our renderer | Still read by game code |
|---|---|---|---|
| Model files | `model_resource_setup` 0x804558a0, `res_relocate` 0x80456370, `res_inplace_pool` 0x804563b0 | Keep the load and the relocation. Give the GPU section's pool no GPU backing | Yes: shapes, bounds, skeletons, material and option tables (C: the cull reads S+0x40) |
| Precompiled lists | `shape_list_build_draw` 0x80293890, `_scratch` 0x80293190, `_material` 0x80445020, `_vertex_scratch` 0x8044e8e0, `f_804581b0`, `shape_list_build_instance` 0x806002e0 | Stub them once nothing calls the lists | The handles, by the binders only (I) |
| Asset textures | `texres_request` 0x805c5ca0, `g3d_res_bind_textures` 0x80380230, `texdata_create` 0x80798d00, `texdata_copy_texels` 0x80798690, `gfx_texture_initialize` 0x80798920, `agl_texture_heap_create` 0x80f6c580 | Keep the names, ids and streaming bookkeeping. Skip the texel copy for textures only 3D materials use (`texdata_copy_texels` is hooked today) | The UI's textures; `texdata_cpu_copy_region` 0x8353d560 reads texels. Which textures only 3D uses is U |
| Shader archives and programs | `res_bfsha_load` 0x80455bc0, `shader_sharcb_load` 0x80b65f00, `shader_program_create` 0x806569a0, `gfx_shader_initialize` 0x812c42c0, `g3d_shader_program_setup_cb` 0x814f26c0 | Keep the archives: program selection reads their option and key tables on the CPU. Program creation becomes a no-op for 3D programs | The key tables (C: `g3d_shading_model_find_program_range` 0x80451140) |
| Render targets | `dta_alloc` 0x8005ed00, `dta_free` 0x802737a0, `dta_pool_record_create` 0x80c49380, `desc_reregister` 0x800634b0 | The 3D targets are allocated inside the step functions, so they are not allocated after the cut (I: not every caller checked). The UI's remain | No |
| The gsys heap and block objects | `ubo_heap_block_alloc` 0x8005e7c0, `gpu_pool_create` 0x809de920, `ubo_object_pool_alloc` 0x805215b0 | Keep as CPU memory: the calc jobs write the blocks there and we read them | Yes: `ubo_view_camera_write` and `ubo_block_member_copy` read the previous copy, `model_prev_transform_write` 0x80021ca0 and `cull_cpu_shapes` read their own blocks ([memory](../memory.md)) |
| Vfx3 | `gsys_vfx_mgr_init` 0x8087b9b0, `vfx_resource_load` 0x81272760 | Keep: the emitters are created by game logic. The particle pool needs no GPU backing if we simulate | The CPU emitters' arrays |
| Terrain tiles, glyphs | `terrain_tile_load` 0x80c17040, `terrain_write_texels` 0x83a6d8f0, `font_glyph_cell_write_b` 0x81539300 | Take the bytes at the existing hooks (`assets.c`) | `tera_ground_node_test` reads heights from a cached pool (0x807fba2c; I: file data) |
| Display buffers, descriptor pools | `display_buffers_pool_init` 0x8114e4f0, `desc_pools_create` 0x80966440 | Keep for the UI and the present | |
