# The pass functions, in packages

The engine's drawing passes that still have to be translated. Method and NVN: frame-spine.md (branch wt/agent-views).
Made from the call graph (`tools/re`), the labels and [pass-manifest](../pass-manifest.md). Nothing was run for it.

**What is in the list.** The functions named `pass_*` or `layer_*`, and those the manifest names as a pass's owner:
205 functions, 129,631 instructions. `remaining.md` counts 285 and 131,400; its rule is
not written down, so the sets differ. The 58 `texdata_*` functions (9,485) are left out: by their names they load and
keep textures, and their callers were not checked. Callees that are not in the list are named but not followed, so the sizes
are a lower bound.

**How to read it**

- Row: the line of the manifest. Rows are in recording order inside each of its lists (W, M, G). `–`: not in the
  manifest, so the place in the order is not known; use "called from".
- Called from: direct calls inside the list. `–`: none found. Such a function is called through a pointer or from
  outside the list.
- Seen in: where the address was found. `test`: in a script of the deleted `hr/port/tests`. `doc`: in `libs/docs`. This is a hint
  where to look first: it does **not** say that libs has the function.
- NVN: without the `nvnCommandBuffer` / `nvn` at the front. Calls through pointers that the tool could not name are in
  "Indirect": some of them may be NVN.
- "n shared": helpers of package 0.

## Packages

Package 0 comes first: every other package calls it. V belongs to the views agent. One agent can take one package; the
rows overlap, so a package is not always one stretch of the frame.

| Package | What | Rows | Functions | Instructions | NVN functions | Indirect calls | Address in a test |
|---|---|---|---|---|---|---|---|
| 0 | Shared helpers (5 or more callers in the list) | – | 53 | 16,695 | 99 | 102 | 42 |
| V | Layers and steps (the views agent has these) | 63–63 | 48 | 12,450 | 51 | 87 | 4 |
| 1 | Worker list: grass and cull dispatches, occlusion, sky tables | 1–51 | 13 | 7,015 | 14 | 59 | 8 |
| 2 | Environment cube: capture, filter, exposure | 11–35 | 24 | 12,014 | 17 | 41 | 10 |
| 3 | Water and vfx steps, depth probes | 14–61 | 12 | 10,287 | 11 | 69 | 3 |
| 4 | Fluid and fog | 21–60 | 8 | 12,672 | 12 | 14 | 1 |
| 5 | Depth: prepass, linear and half depth, occlusion grid | 23–47 | 18 | 8,470 | 16 | 32 | 0 |
| 6 | Screen-space shadow, ambient occlusion, VRS | 30–58 | 15 | 7,102 | 7 | 6 | 0 |
| 7 | Closest surface | 32–32 | 2 | 6,218 | 6 | 11 | 1 |
| 8 | Sun shadow | 33–33 | 10 | 2,266 | 0 | 6 | 4 |
| 9 | Local shadow, light visibility | 36–37 | 5 | 9,588 | 22 | 117 | 1 |
| 10 | Deferred lighting, wet mask, skin | 39–43 | 9 | 10,515 | 16 | 37 | 3 |
| 11 | Scene colour steps and the pipeline switch | 20–55 | 15 | 11,103 | 20 | 65 | 1 |
| 12 | Depth of field, radial and motion blur | 59–59 | 4 | 5,443 | 2 | 11 | 2 |
| 13 | Bloom, f_809d0690 and f_809ed4d0 | 61–63 | 9 | 10,769 | 14 | 47 | 2 |
| 14 | Tone mapping, SMAA, final blit, UI clear | 64–66 | 13 | 3,719 | 28 | 11 | 1 |

The most used NVN functions: Barrier (52), BufferGetAddress (24), DispatchCompute (22), DrawElements (22), BindVertexAttribState (21), BindVertexStreamState (21), BindVertexBuffer (20), MemoryPoolGetFlags (9), MemoryPoolFlushMappedRange (9), SetScissor (8), SetViewport (8), SetDepthRange (8), BindUniformBuffer (7), TextureViewSetDefaults (7). 97 in all.

### 0. Shared helpers: 53 functions, 16,695 instructions

| Function | Callers in the list | Size | Seen in | NVN | Other game functions | Indirect |
|---|---|---|---|---|---|---|
| done (libs): `shader_program_bind` 0x802a1760 | 58 | 211 | test | BindProgram | `f_80654d70`, `f_80e5a5c0`, `f_809667e0` | 1 |
| done (libs): `desc_register_view` 0x834bf750 | 52 | 150 | test | MemoryPoolFlushMappedRange, MemoryPoolGetFlags, MemoryPoolInvalidateMappedRange, TextureBuilderGetStorageSize, TextureBuilderSetStorage, TextureInitialize | `desc_texture_slot_b`, `desc_texture_slot_c`, `desc_register_texture`, `f_834bf030` | 0 |
| done (libs): `dta_alloc` 0x8005ed00 | 50 | 3967 | test | Barrier, MemoryPoolBuilderSetDefaults, MemoryPoolBuilderSetDevice, MemoryPoolBuilderSetFlags, MemoryPoolBuilderSetStorage, MemoryPoolFlushMappedRange, MemoryPoolGetFlags, MemoryPoolInitialize, MemoryPoolInvalidateMappedRange, MemoryPoolMapVirtual, TextureBuilderGetStorageSize, TextureBuilderSetStorage, TextureInitialize | `texdata_init_from_desc`, `ubo_heap_block_alloc`, `f_8005ea70`, `dta_arena_init`, `util_buffer_format`, `desc_texture_slot_b`, `desc_texture_slot_c`, `desc_register_texture`, `f_80064bf0`, `dta_alloc_persistent`, `f_8093c130`, `dta_alloc_b`, `f_83561b10`, `dta_resize_b`, `f_834bf140`, `f_8353d3e0`, `f_8093dc50` | 4 |
| done (libs): `draw_viewport_scissor` 0x802a46e0 | 48 | 114 | test | SetScissor, SetViewport | – | 0 |
| done (libs): `dta_free` 0x802737a0 | 46 | 425 | test | – | `f_83561b10`, `f_8093dc50` | 0 |
| done (libs): `draw_state_blend` 0x802a2fc0 | 45 | 296 | test | BlendStateSetBlendEquation, BlendStateSetBlendFunc, BlendStateSetBlendTarget, BlendStateSetDefaults, ChannelMaskStateSetChannelMask, ColorStateSetBlendEnable, ColorStateSetDefaults, ColorStateSetLogicOp, BindBlendState, BindChannelMaskState, BindColorState, BindDepthStencilState, BindPolygonState, SetBlendColor, SetDepthClamp, SetPolygonOffsetClamp, SetStencilMask, SetStencilRef, SetStencilValueMask, DepthStencilStateSetDepthFunc, DepthStencilStateSetDepthTestEnable, DepthStencilStateSetDepthWriteEnable, DepthStencilStateSetStencilFunc, DepthStencilStateSetStencilOp, DepthStencilStateSetStencilTestEnable, PolygonStateSetCullFace, PolygonStateSetFrontFace, PolygonStateSetPolygonMode, PolygonStateSetPolygonOffsetEnables | – | 0 |
| done (libs): `f_80654d70` 0x80654d70 | 43 | 88 | test | – | `shader_program_create`, `program_uniform_locations_resolve`, `program_sampler_locations_resolve`, `program_storage_locations_resolve`, `f_806546d0`, `f_80654ed0`, `f_80e25980` | 0 |
| done (libs): `shader_program_texture_bind` 0x802a67c0 | 42 | 320 | test | BindTexture, DeviceGetTextureHandle, TextureViewSetDefaults, TextureViewSetSwizzle | `sampler_desc_register`, `f_802a6cc0`, `desc_reregister`, `f_80654d70`, `f_80e5a5c0`, `f_80e5a620` | 0 |
| done (libs does it inside its callers; no drawing of its own): `f_80e5a5c0` 0x80e5a5c0 | 41 | 24 | test | – | `f_80e5a620` | 0 |
| done (libs): `f_802a2bf0` 0x802a2bf0 | 41 | 39 | test | – | – | 0 |
| done (libs): `ubo_object_bind_uniform` 0x8029f590 | 35 | 600 | test | BindUniformBuffer | `uniform_block_bind` | 13 |
| done (libs): `draw_set_render_targets` 0x80265760 | 26 | 1698 | test | ClearBuffer, ClearColor, ClearDepthStencil, ReportCounter, SetRenderEnable, SetRenderEnableConditional, SetRenderTargets, TextureViewSetDefaults, TextureViewSetLayers, TextureViewSetLevels | `f_80e5a5c0`, `f_809667e0`, `f_834bf300` | 2 |
| done (libs): `draw_target_push` 0x802aa8f0 | 22 | 99 | test | – | `pass_set_rt_b` | 2 |
| open, no drawing: called by libs as `sampler_pool_check`: `f_834bf510` 0x834bf510 | 20 | 38 | – | – | `f_834bfa70` | 0 |
| done (libs): `ubo_ring_16mb` 0x802a8fc0 | 19 | 341 | test | BufferBuilderSetDefaults, BufferBuilderSetDevice, BufferBuilderSetStorage, BufferFinalize, BufferGetAddress, BufferInitialize, MemoryPoolFlushMappedRange, MemoryPoolGetFlags | – | 8 |
| done (libs): `ubo_object_bind` 0x80296c30 | 17 | 906 | test | BindStorageBuffer, BindUniformBuffer | – | 13 |
| done (libs): `f_809ebaf0` 0x809ebaf0 | 16 | 66 | test | – | `draw_target_push`, `draw_set_render_targets` | 0 |
| done (libs): `f_809e8270` 0x809e8270 | 15 | 139 | test | – | `desc_register_view` | 0 |
| done (libs): `f_809ebc00` 0x809ebc00 | 13 | 26 | test | – | – | 0 |
| done (libs): `f_809ec680` 0x809ec680 | 13 | 179 | test | – | `desc_register_view` | 0 |
| done (libs): `system_texture_table_write` 0x80667d20 | 12 | 404 | test | DeviceGetTextureHandle, TextureViewSetDefaults, TextureViewSetSwizzle | `desc_reregister`, `f_80ce3570`, `f_80e5a620`, `f_834bf510` | 0 |
| done (libs does it inside its callers; no drawing of its own): `f_8093c5d0` 0x8093c5d0 | 12 | 55 | test | – | – | 0 |
| done (libs): `f_802b6720` 0x802b6720 | 11 | 144 | test | – | `desc_register_view` | 0 |
| done (libs does it inside its callers; no drawing of its own): `f_8093c520` 0x8093c520 | 10 | 43 | test | – | `f_834bf510` | 0 |
| done (libs): `ubo_env_block_write` 0x808a3050 | 10 | 1205 | test | MemoryPoolFlushMappedRange, MemoryPoolGetFlags | `f_834a51e0` | 29 |
| done (libs): `agl_index_mesh_draw` 0x809f0900 | 9 | 70 | test | BufferGetAddress | – | 0 |
| done (libs does it inside its callers; no drawing of its own): `f_80021a10` 0x80021a10 | 9 | 3 | test | – | – | 0 |
| done (libs does it inside its callers; no drawing of its own): `f_809ec020` 0x809ec020 | 9 | 45 | test | – | – | 0 |
| done (libs): `f_80654cc0` 0x80654cc0 | 9 | 43 | test | – | `f_80654d70`, `f_80e5a5c0` | 0 |
| done (libs): `draw_viewport` 0x80265350 | 9 | 255 | – | SetDepthRange, SetScissor, SetViewport | `draw_set_render_targets`, `pass_set_rt_b` | 1 |
| done (libs): `draw_target_end` 0x802801f0 | 9 | 29 | test | – | `pass_set_rt_b` | 0 |
| done (libs does it inside its callers; no drawing of its own): `f_809ebf10` 0x809ebf10 | 8 | 6 | test | – | – | 0 |
| done (libs does it inside its callers; no drawing of its own): `f_80e5a620` 0x80e5a620 | 8 | 1 | test | – | – | 0 |
| done (libs): `agl_vertex_array_buffers_bind` 0x809f0a20 | 8 | 65 | test | BufferGetAddress, BindVertexBuffer | – | 0 |
| done (libs): `f_809ecae0` 0x809ecae0 | 8 | 337 | – | DeviceGetInteger, TextureBuilderGetZCullStorageSize, TextureBuilderSetDefaults, TextureBuilderSetDepth, TextureBuilderSetDepthStencilMode, TextureBuilderSetDevice, TextureBuilderSetFlags, TextureBuilderSetFormat, TextureBuilderSetHeight, TextureBuilderSetLevels, TextureBuilderSetSamples, TextureBuilderSetStride, TextureBuilderSetSwizzle, TextureBuilderSetTarget, TextureBuilderSetWidth | `desc_register_view` | 0 |
| done (libs): `f_802a6d70` 0x802a6d70 | 8 | 63 | – | TextureViewSetDefaults, TextureViewSetSwizzle | `sampler_desc_register`, `f_802a6cc0`, `desc_reregister` | 0 |
| done (libs, untested): `vfx_system_last_group` 0x8007f690 | 7 | 3 | test | – | – | 0 |
| done (libs): `f_8093b8b0` 0x8093b8b0 | 7 | 125 | – | – | `desc_register_view` | 0 |
| done (libs, untested): `vfx_group_has_emitters` 0x8027be40 | 7 | 19 | test | – | – | 0 |
| done (libs): `frame_compute_list_begin` 0x806650d0 | 7 | 499 | – | AddCommandMemory, AddControlMemory, BeginRecording, Initialize, ReportCounter, SetCommandMemoryCallbackEnabled, SetComputeOverlapMode, SetMemoryCallback, SetMemoryCallbackData, SetRecordingMode | `f_806658a0`, `f_834c0660` | 0 |
| done (libs): `depth_grid_pass_bind` 0x8067e350 | 7 | 1715 | test | BindStorageBuffer, BindUniformBuffer | `ubo_object_bind`, `f_80654d70`, `uniform_block_bind`, `f_80e5a5c0` | 28 |
| done (libs): `f_809f1180` 0x809f1180 | 6 | 23 | test | BindVertexAttribState | – | 0 |
| done (libs does it inside its callers; no drawing of its own): `f_80654690` 0x80654690 | 6 | 1 | test | – | – | 0 |
| done (libs): `f_802b2020` 0x802b2020 | 6 | 158 | – | – | `desc_register_view` | 0 |
| done (libs): `f_8028c7b0` 0x8028c7b0 | 6 | 146 | test | – | `desc_register_view` | 0 |
| done (libs does it inside its callers; no drawing of its own): `f_8007dcb0` 0x8007dcb0 | 6 | 82 | – | – | `f_800219d0`, `job_gpu_sync`, `f_834bf260`, `f_834bb6b0` | 0 |
| done (libs): `texview_mip_chain_register` 0x800662e0 | 6 | 927 | – | BindImage, DeviceGetImageHandle, MemoryPoolFlushMappedRange, MemoryPoolGetFlags, MemoryPoolInvalidateMappedRange, TextureBuilderGetStorageSize, TextureBuilderSetStorage, TextureGetFlags, TextureInitialize, TexturePoolRegisterTexture, TextureViewSetDefaults, TextureViewSetLayers, TextureViewSetLevels, TextureViewSetTarget | `desc_deferred_free_drain`, `f_834bf650`, `desc_texture_slot_b`, `desc_texture_slot_c`, `desc_register_texture`, `f_80064bf0`, `f_834bf030`, `f_80e5a5c0`, `f_809667e0` | 0 |
| done (libs, untested (`gsys_VfxDraw.cpp`, down to the renderers)): `draw_method_dispatch` 0x8027c9e0 | 6 | 245 | test | SetGeometryProcessingMode | `sysbind_system`, `f_83539260`, `vfx_view_param_build`, `vfx_view_param_finish`, `vfx_draw_list_build`, `vfx_system_last_group`, `vfx_draw_list_sort`, `vfx_draw_method`, `vfx_draw_list_reset` | 1 |
| done (libs, `gsys_VfxSystemBind.cpp`; equal calls in Hyrule Field and the Deku Tree; the named view, the third view and the clouds in a cube map's face were not checked for being reached): `sysbind_system` 0x80101ec0 | 6 | 3015 | `draw_method_dispatch`, `pass_sky_a`, `pass_sky_b` | BindTexture, BindTexturesDeferred, BindUniformBuffer, BindStorageBuffer | `ubo_env_block_write` | 0 |
| done (libs, `vfx_Renderer.cpp`; of the game's only the modules are called (`vfx_GameModule.cpp`); read only: the module's mesh; the sort callback and the per pass functions were not called in the two scenes; whether sorted draws were is not checked): `vfx_particle_renderer_inst_draw` 0x81291e00 | 6 | 177 | – | DrawArraysInstanced | `vfx_renderer_draw_setup`, `vfx_particle_sort_runs`, `vfx_renderer_after_draw` | 0 |
| done (libs, `vfx_Renderer.cpp`, `vfx_StripeRenderer.cpp`, `gsys_VfxMeshRenderer.cpp`; read only: the stripes', the volumes' and the radial blur's binds and draws): `vfx_renderer_draw_setup` 0x805e5a30 | 6 | 102 | `vfx_particle_renderer_inst_draw`, `vfx_volume_renderer_draw` | – | `vfx_callback_renderer_bind`, `vfx_pass_draw_callbacks`, `vfx_callback_pass_bind` | 0 |
| done (libs, `vfx_Renderer.cpp`; untested: a mesh that a module makes, sorted draws): `vfx_particle_renderer_draw` 0x812902e0 | 1 | 146 | `vfx_renderer_draw_setup` | – | the module that makes a mesh (0x8122ce20) and the mesh's bind | 0 |
| done (libs, `gsys_VfxCallback.cpp`; read only, no run reached them: scene methods other than 7, sorted draws, the module's mesh, the cascades' polygon offset, the sky in a cube map's face): `f_80105170` 0x80105170 | 2 | 827 | `vfx_renderer_draw_setup` | – | – | 0 |
| done (libs, `vfx_EmitterGpuData.cpp`, `vfx_StripeRenderer.cpp`; read only, no run reached it: the three stripe renderers): an effect set's copies to the GPU's buffers, f_81270c20 with `vfx_particle_stream_write` | – | 1045 | – | – | – | 0 |
| done (libs, `vfx_ComputeProgram.cpp`): `vfx_compute_program_bind` 0x81269c40 | 2 | 71 | `vfx_compute_2x1` | – | – | 0 |
| done (libs does it inside its callers; no drawing of its own): `f_809667e0` 0x809667e0 | 6 | 7 | test | – | – | 0 |
| done (libs does it inside its callers; no drawing of its own): `f_80037f60` 0x80037f60 | 6 | 49 | test | – | – | 0 |
| done (libs): `f_80264e70` 0x80264e70 | 6 | 159 | test | – | `f_80264bb0`, `desc_register_view` | 0 |
| done (libs does it inside its callers; no drawing of its own): `f_8353a280` 0x8353a280 | 5 | 1 | – | – | – | 0 |
| done (libs does it inside its callers; no drawing of its own): `f_835c31e0` 0x835c31e0 | 5 | 42 | – | – | – | 0 |

### V. Layers and steps (the views agent has these): 48 functions, 12,450 instructions

| Row | Function | Size | Called from | Seen in | NVN | Other game functions | Indirect |
|---|---|---|---|---|---|---|---|
| 63 | done (libs, `gsys_LensFlare.cpp`): `f_8027f3a0` 0x8027f3a0 | 72 | `layer_post_effects` | – | – | – | 1 |
| – | done (libs): `layer_list_record_post` 0x8006cd60 | 1275 | – | – | AddCommandMemory, AddControlMemory, BeginRecording, EndRecording, Finalize, GetCommandMemoryUsed, GetControlMemoryUsed, Initialize, MemoryPoolFlushMappedRange, MemoryPoolGetFlags, ReportCounter, SetCommandMemoryCallbackEnabled, SetMemoryCallback, SetMemoryCallbackData, SetRecordingMode | `f_800219d0`, `job_gpu_sync`, `f_83562810`, `f_835a2090`, `f_835a00b0`, `f_83558ab0`, `f_834bf260`, `f_834bb6b0`, `f_835630b0`; 2 shared | 10 |
| – | done (libs): `layer_item_step` 0x8006e160 | 515 | `layer_list_record_post`, `layer_list_begin_unused` | doc | – | `f_8006e970` | 14 |
| – | done (`Layer::PreDraw`; not proven: it makes no NVN calls in Deku Tree, in Hyrule Field or when the pause menu opens, so comparing its calls showed nothing; its copies, dither and capture were never reached): `pass_pause_texture` 0x8006ec60 | 786 | `layer_list_record_post` | – | – | `f_8113f120`, `f_835a2090`, `f_8093aea0`; 15 shared | 6 |
| – | done (libs, `agl_Layer.cpp`, `LayerItem::Draw`): `layer_3d_delegate_invoke` 0x8006f8b0 | 68 | – | – | – | – | 0 |
| – | done (libs): `layer_step_kind0` 0x8006fe10 | 77 | `layer_item_step`, `layer_3d_delegate_invoke` | – | – | `f_8006ff50`, `f_800700a0` | 0 |
| – | stays (chooses the layers' jobs before recording, no NVN call): `layer_jobs_build` 0x80072960 | 84 | – | – | – | `f_80072ac0` | 0 |
| – | stays (chooses the layers' jobs before recording, no NVN call): `layer_jobs_collect` 0x80072f80 | 160 | – | – | – | – | 3 |
| – | done (libs, `agl_Layer.cpp`, `agl_LayerList.cpp`): `layer_list_record_b` 0x8007ad40 | 350 | `layer_list_record_post`, `layer_gpu_cull_graphics` | – | AddCommandMemory, AddControlMemory, BeginRecording, Initialize, ReportCounter, SetCommandMemoryCallbackEnabled, SetMemoryCallback, SetMemoryCallbackData, SetRecordingMode | – | 0 |
| – | done (libs, `agl_Layer.cpp`, `agl_LayerList.cpp`): `layer_list_begin_unused` 0x8007b520 | 764 | – | – | AddCommandMemory, AddControlMemory, BeginRecording, EndRecording, Finalize, GetCommandMemoryUsed, GetControlMemoryUsed, Initialize, MemoryPoolFlushMappedRange, MemoryPoolGetFlags, ReportCounter, SetCommandMemoryCallbackEnabled, SetMemoryCallback, SetMemoryCallbackData, SetRecordingMode | `f_800219d0`, `job_gpu_sync`, `f_834bf260`, `f_834bb6b0`; 1 shared | 2 |
| – | done (libs, `agl_Layer.cpp`, `agl_LayerList.cpp`): `layer_gpu_cull_graphics` 0x8007d2e0 | 456 | – | – | – | `f_800219d0`, `job_gpu_sync`, `f_834bf260`, `f_834bb6b0`, `f_835630b0`; 1 shared | 4 |
| – | done (libs, `agl_Layer.cpp`, `agl_LayerList.cpp`): `layer_list_end_b` 0x8007da20 | 163 | `layer_list_record_post`, `layer_gpu_cull_graphics` | – | EndRecording, Finalize, GetCommandMemoryUsed, GetControlMemoryUsed, MemoryPoolFlushMappedRange, MemoryPoolGetFlags, ReportCounter | – | 0 |
| – | done (libs): `pass_key_draw` 0x8028a2a0 | 338 | `pass_visualize_debug`, `pass_depth_probes` | test | CallCommands | – | 4 |
| – | done (libs, `agl_MainScreen.cpp`, with the color vision filter `f_836d0130`, which neither scene uses): `pass_draw_main_screen` 0x802ab6c0 | 226 | – | – | – | `f_836d0130`; 3 shared | 4 |
| – | done (libs, `agl_LayerDisplay.cpp`): `layer_lists_caller` 0x802aba50 | 57 | `pass_draw_main_screen` | – | – | `f_802abb40`, `f_835632e0`, `f_83563500` | 0 |
| – | stays (setup only, draws nothing): `layer_suspend_apply` 0x80528d80 | 152 | – | – | – | – | 1 |
| – | stays (per frame on the game's side, before the hand-over; libs has `CreateViewPasses`, not wired): `pass_view_passes_create` 0x80553cd0 | 474 | – | test | – | `render_pass_desc_init` | 0 |
| – | stays (per frame on the game's side, before the hand-over; libs has `CreateViewPasses`, not wired): `pass_key_target_channels` 0x805559f0 | 39 | `pass_key_zprepass`, `pass_key_gbuffer_opa` | – | – | – | 0 |
| – | stays (per frame on the game's side, before the hand-over; libs has `CreateViewPasses`, not wired): `pass_key_depth_shadow_cascade` 0x80555a90 | 103 | – | – | – | – | 0 |
| – | stays (per frame on the game's side, before the hand-over; libs has `CreateViewPasses`, not wired): `pass_key_zprepass` 0x80555c30 | 130 | – | – | – | – | 0 |
| – | stays (per frame on the game's side, before the hand-over; libs has `CreateViewPasses`, not wired): `pass_key_static_depth_shadow` 0x80555e40 | 48 | – | – | – | – | 0 |
| – | stays (per frame on the game's side, before the hand-over; libs has `CreateViewPasses`, not wired): `pass_key_base_static` 0x80555f00 | 37 | `pass_key_static_depth_shadow` | – | – | – | 0 |
| – | stays (only chooses by the event's kind; `pass_scene_pipeline` itself is done): `pass_scene_pipeline_entry` 0x806602e0 | 13 | – | – | – | `f_8065fe30` | 0 |
| – | done (libs): `pass_job_caller` 0x806688c0 | 445 | `layer_scene_layers`, `layer_step_kind9` | test | CallCommands | – | 4 |
| – | stays (game side of the display: no NVN call): `layer_display_update` 0x806731c0 | 1430 | – | – | – | `f_806749d0`, `f_806730a0`, `f_811cae30`, `agl_render_display`, `f_8114b220`, `f_80674820`, `f_80672eb0`, `f_80670840`, `f_83555d60`, `f_834a58a0`, `f_80f8fed0`, `f_8359ffe0`, `f_834a7d50`, `f_835a1f30`, `f_834a5b70`, `f_8035f360`, `f_8035f350`, `f_8035f340`, `f_8035e910`, `sead_persp_proj_inline_a`, `direct_projection_set`, `f_83562410`; 1 shared | 15 |
| – | done (libs): `pass_draw_inline` 0x80681320 | 2206 | `pass_local_shadow`, `pass_key_draw` | test | BindBlendState, BindChannelMaskState, BindColorState, BindDepthStencilState, BindPolygonState, BlendStateSetBlendEquation, BlendStateSetBlendFunc, BlendStateSetBlendTarget, BlendStateSetDefaults, BufferGetAddress, ChannelMaskStateSetChannelMask, ColorStateSetBlendEnable, ColorStateSetDefaults, ColorStateSetLogicOp, DepthStencilStateSetDepthFunc, DepthStencilStateSetDepthTestEnable, DepthStencilStateSetDepthWriteEnable, DepthStencilStateSetStencilFunc, DepthStencilStateSetStencilOp, DepthStencilStateSetStencilTestEnable, PolygonStateSetCullFace, PolygonStateSetFrontFace, PolygonStateSetPolygonMode, PolygonStateSetPolygonOffsetEnables, ReportCounter, ResetCounter, SetBlendColor, SetDepthClamp, SetGeometryProcessingMode, SetLineWidth, SetPointSize, SetPolygonOffsetClamp, SetRenderEnable, SetStencilMask, SetStencilRef, SetStencilValueMask | `draw_occlusion_helper`, `f_80078b10`, `draw_state_bind_d`, `f_802798a0` | 16 |
| – | done (libs): `layer_step_kind1` 0x806dc280 | 57 | `layer_item_step`, `layer_3d_delegate_invoke` | – | – | `f_806dc370`, `ubo_view_camera_write` | 1 |
| – | done (libs, `agl_LayerDisplay.cpp`; the passes it calls are not): `layer_lists_call_caller` 0x807ccda0 | 373 | `layer_lists_caller` | – | CallCommands | `f_834c0540`, `f_835397a0`, `f_834bb8a0`, `f_83539880` | 0 |
| – | done (libs): `layer_lists_call` 0x807cd380 | 150 | `layer_lists_call_caller` | – | CallCommands | – | 0 |
| – | stays (per frame on the game's side, before the hand-over; libs has `CreateViewPasses`, not wired): `pass_key_base` 0x80b659c0 | 38 | `pass_key_outline`, `pass_key_gbuffer_opa` | – | – | – | 0 |
| – | stays (setup only, draws nothing): `layer_suspend_by_id` 0x80e9f810 | 86 | – | – | – | – | 0 |
| – | stays (setup only, draws nothing): `layer_3d_ctor` 0x80f8ef70 | 40 | `layer_3d_create` | – | – | `f_80f8f0a0`, `f_8069e370` | 0 |
| – | stays (setup only, draws nothing): `layer_base_create` 0x80f8f010 | 34 | `layer_2d_create` | – | – | `f_8005ebe0`, `f_80f8f0a0` | 0 |
| – | stays (setup only, draws nothing): `layer_register` 0x80f8f5b0 | 184 | `layer_base_create`, `layer_3d_create` | – | – | `f_80f8f890` | 0 |
| – | stays (setup only, draws nothing): `layer_3d_create_named` 0x81194420 | 102 | – | – | – | `murmur3_32`, `f_8019ce50`, `f_81194620` | 1 |
| – | stays (setup only, draws nothing): `layer_enable_set` 0x811945c0 | 24 | `layer_suspend_apply`, `layer_suspend_by_id` | – | – | – | 0 |
| – | stays (setup only, draws nothing): `layer_3d_create` 0x81194640 | 261 | – | – | – | `f_80ec4b40` | 1 |
| – | stays (setup only, draws nothing): `layer_2d_create` 0x831e0b40 | 110 | – | – | – | `f_80ec4b40` | 0 |
| – | stays (setup only, draws nothing): `pass_viewport_block_init` 0x834a7d10 | 13 | – | – | – | – | 0 |
| – | stays (per frame on the game's side, before the hand-over; libs has `CreateViewPasses`, not wired): `pass_key_outline` 0x8360e4d0 | 69 | – | – | – | – | 0 |
| – | stays (per frame on the game's side, before the hand-over; libs has `CreateViewPasses`, not wired): `pass_key_gbuffer_opa` 0x8360e5f0 | 82 | – | – | – | – | 0 |
| – | stays (per frame on the game's side, before the hand-over; libs has `CreateViewPasses`, not wired): `pass_key_gbuffer_xlu_seal` 0x8360e740 | 74 | – | – | – | – | 0 |
| – | stays (per frame on the game's side, before the hand-over; libs has `CreateViewPasses`, not wired): `pass_key_gbuffer_opa_blend` 0x8360e870 | 76 | – | – | – | – | 0 |
| – | stays (per frame on the game's side, before the hand-over; libs has `CreateViewPasses`, not wired): `pass_key_gbuffer_xlu_to_opa` 0x8360e9a0 | 73 | – | – | – | – | 0 |
| – | done (libs, `agl_Layer.cpp`, `LayerItem::Draw`): `layer_3d_draw_method` 0x83613900 | 52 | – | – | – | – | 0 |
| – | stays (a flag read): `pass_shading_set_flag` 0x836c2ce0 | 3 | `pass_view_passes_create` | – | – | – | 0 |
| – | stays (setup only, draws nothing): `layer_camera_get` 0x83b17390 | 28 | – | – | – | – | 0 |
| – | stays (setup only, draws nothing): `layer_suspend_mask_collect` 0x83b70320 | 53 | – | – | – | `f_80dd8ce0` | 0 |

### 1. Worker list: grass and cull dispatches, occlusion, sky tables: 13 functions, 7,015 instructions

| Row | Function | Size | Called from | Seen in | NVN | Other game functions | Indirect |
|---|---|---|---|---|---|---|---|
| 1 | done (libs, `gsys_Foliage.cpp`): `cull_grass_cut_dispatch` 0x80582be0 | 354 | – | test | DispatchCompute | `cull_gather_queue_pop`, `cull_ubo_bind_named`, `cull_header_bind_named`, `cull_list_bind_named`, `cull_gather_done_push`; 2 shared | 0 |
| 2 | done (libs, `gsys_Foliage.cpp`): `cull_dispatch_lists` 0x80583e70 | 663 | – | test | Barrier, DispatchComputeIndirect | `cull_ubo_bind_named`, `cull_header_bind_named`, `cull_list_bind_named`; 3 shared | 7 |
| 3 | done (libs, `gsys_Foliage.cpp`): `vegetation_mesh_placement` 0x808833e0 | 1418 | – | test | Barrier, DispatchComputeIndirect | `cull_ubo_bind_named`, `cull_header_bind_named`, `cull_list_bind_named`; 3 shared | 20 |
| 5 | done (libs, `agl_DepthBufferEx.cpp`): `pass_occlusion_depth` 0x802ad740 | 502 | `pass_vegetation_compute` | test | BindVertexAttribState, BindVertexBuffer, BindVertexStreamState, BufferGetAddress, DrawElements, DrawElementsInstanced | 9 shared | 3 |
| 6 | done (libs, `agl_OcclusionQuery.cpp`): `f_80684a40` 0x80684a40 | 55 | – | test | – | 2 shared | 0 |
| 7 | done (libs, `gsys_CameraAlphaRenderer.cpp`): `pass_camera_alpha` 0x80291fc0 | 969 | `pass_vegetation_compute` | test | Barrier, DispatchCompute | `camera_alpha_colour_draw`; 14 shared | 4 |
| 8 | done (libs, `gsys_CameraAlphaRenderer.cpp`): `camera_alpha_depth_draw` 0x80292ef0 | 165 | `pass_camera_alpha`, `pass_copy_color_buffer` | test | – | `camera_alpha_item_draw`; 5 shared | 0 |
| 9 | done (libs, `gsys_SkyTables.cpp`): `pass_sky_lut` 0x802a1ab0 | 748 | `pass_vegetation_compute` | – | Barrier, BindVertexAttribState, BindVertexBuffer, BindVertexStreamState, BufferGetAddress, DrawElements | `f_802a41f0`, `f_8093bd90`, `f_83559ab0`; 14 shared | 1 |
| 10 | done (libs, `gsys_ScenePrepare.cpp`): `pass_vegetation_compute` 0x802910a0 | 489 | – | – | Barrier, SignalEvent | `f_80290cc0`, `cull_pass_calls_a`, `cull_pass_vegetation`, `cull_pass_calls_c`, `frame_list_end_submit`, `f_80291950`, `sky_bake_on_demand_gate`, `noise_gen_holder_render`, `exposure_record_pass`, `cull_pass_calls_a_scene`, `f_8002d4c0`, `f_834bbd40`; 3 shared | 0 |
| 51 | done (libs): `f_802ab030` 0x802ab030 | 420 | `pass_scene_pipeline` | – | Barrier | `agl_quad_texture_draw`; 7 shared | 2 |
| 51 | done (libs, `agl_OcclusionQuery.cpp`): `f_80684b20` 0x80684b20 | 960 | `f_80684a40` | test | Barrier, BindUniformBuffer, BindVertexAttribState, BindVertexStreamState, BufferGetAddress, DrawElements, ReportCounter, ResetCounter, SetPointSize | `uniform_block_bind`; 6 shared | 19 |
| – | done (libs, `gsys_Layer3D.cpp`): `layer_decals_static_shadow` 0x8006f9c0 | 127 | `layer_item_step`, `layer_3d_delegate_invoke` | doc | – | `f_8006fbc0`, `cull_geometry_draw_view`, `f_835bc620` | 1 |
| – | done (libs, `gsys_DecalAo.cpp`): `pass_decal_ao` 0x8361ef90 | 145 | `layer_decals_static_shadow` | – | – | `f_8361f5e0`; 8 shared | 2 |

### 2. Environment cube: capture, filter, exposure: 24 functions, 12,014 instructions

| Row | Function | Size | Called from | Seen in | NVN | Other game functions | Indirect |
|---|---|---|---|---|---|---|---|
| 11 | done (libs, `gsys_CubeFaceDraw.cpp`): `scene_listener_draw` 0x80279e10 | 318 | – | – | – | `f_802b9490`; 6 shared | 1 |
| 11 | done (libs, `gsys_EnvCubeDraw.cpp`): `pass_env_cube_capture_face` 0x80288e50 | 248 | `pass_env_cube_capture` | test | – | `f_8025d0c0`, `sead_persp_proj_inline_a`, `f_80289240` | 3 |
| 11 | done (libs, `gsys_SkyDraw.cpp`): `sky_draw` 0x802a5e20 | 613 | `scene_listener_draw`, `pass_scene_pipeline` | test | BindVertexAttribState, BindVertexBuffer, BindVertexStreamState, BufferGetAddress, DrawElements | 8 shared | 0 |
| 11 | done (libs, `gsys_BakeLightDraw.cpp`): `bake_light_cube_draw` 0x8098bff0 | 1511 | `scene_listener_draw`, `pass_copy_color_buffer` | doc | BindVertexAttribState, BindVertexBuffer, BindVertexStreamState, BufferGetAddress, DrawElements | `f_801b1a30`, `f_831b08a0`, `f_831b0900`, `f_831b0840`; 6 shared | 0 |
| 12 | done (libs, `agl_ViewFrustumClusterDraw.cpp`): `view_frustum_cluster_dispatch` 0x80295f30 | 388 | `pass_env_cube_capture_face`, `pass_snapshot` | test | Barrier, DispatchCompute | 6 shared | 1 |
| 13 | done (libs, `agl_CubeTarget.cpp`): `pass_env_cubemap` 0x8025fee0 | 1804 | `pass_vegetation_compute` | doc | Barrier, BindProgram, BindTexture, BindUniformBuffer, BindVertexAttribState, BindVertexBuffer, BindVertexStreamState, BufferGetAddress, DeviceGetTextureHandle, DrawElements, SetDepthRange, SetScissor, SetViewport, UpdateUniformBuffer | `f_8026fc50`, `f_8084ef80`; 12 shared | 2 |
| 19 | done (libs, `gsys_LightExposure.cpp`): `env_cube_exposure_pass` 0x802952b0 | 231 | `pass_env_cube_compute` | – | DispatchCompute | 7 shared | 0 |
| 35 | done (libs, `gsys_LightExposure.cpp`): `exposure_pass_sum_a` 0x80293f10 | 491 | `pass_scene_pipeline` | doc | DispatchCompute | `f_802946c0`; 7 shared | 5 |
| 35 | done (libs, `gsys_LightExposure.cpp`): `exposure_pass_sum_b` 0x80294720 | 567 | `pass_scene_pipeline` | doc | DispatchCompute | `f_80295000`; 7 shared | 5 |
| 35 | done (libs, `gsys_LightExposure.cpp`): `exposure_pass_sum_c` 0x802b69c0 | 940 | `pass_scene_pipeline` | doc | DispatchCompute | `f_802b7870`, `f_802b78d0`, `f_802b6960`; 10 shared | 1 |
| – | done (libs, `gsys_EnvCubeDraw.cpp`): `pass_env_cube_camera` 0x8025e740 | 255 | `pass_env_cube_capture_face` | test | – | `f_8353e930`, `f_8353fd20`, `f_8353c990`, `f_8353ed30`; 1 shared | 2 |
| – | done (libs, `agl_CubeTarget.cpp`): `pass_cubemap_depth_alloc` 0x8025eb40 | 100 | `pass_env_cube_camera`, `pass_env_cubemap` | test | – | 2 shared | 0 |
| – | done (libs, `agl_CubeTarget.cpp`): `pass_env_cubemap_face` 0x802631a0 | 623 | `pass_env_cube_camera`, `pass_env_cubemap` | test | Barrier | `texdata_init_from_desc_b`, `dta_alloc_b`, `f_8026fc50`; 2 shared | 3 |
| – | done (libs, `agl_CubeTarget.cpp`, `BlurLevels`): `pass_cubemap_gaussian_caller` 0x80275b40 | 94 | `pass_cubemap_filter_caller` | – | – | `f_80275cc0`; 2 shared | 0 |
| – | done (libs, `gsys_EnvCubeDraw.cpp`): `pass_env_cube_capture_gate` 0x80288be0 | 75 | `layer_decals_static_shadow` | test | – | – | 1 |
| – | done (libs, `gsys_EnvCubeDraw.cpp`): `pass_env_cube_capture` 0x80288d10 | 79 | `pass_env_cube_capture_gate` | test | – | `env_cube_entry_release` | 0 |
| – | done (libs, `gsys_SceneLights.cpp`): `pass_env_cube_compute` 0x80295060 | 147 | `pass_scene_pipeline` | – | SetRecordingMode, WaitEvent | `f_836207f0`; 1 shared | 0 |
| – | done (libs, `gsys_EnvCubeDraw.cpp`): `pass_env_cube_face_end` 0x802b7f70 | 87 | `pass_env_cube_capture_face` | test | Barrier | `f_802b80d0`; 1 shared | 1 |
| – | done (libs, `agl_CubeFilter.cpp`): `pass_cubemap_filter_mips` 0x807d2fa0 | 24 | – | – | – | – | 0 |
| – | done (libs, `agl_CubeFilter.cpp`): `pass_cubemap_filter` 0x807d3000 | 1281 | `pass_cubemap_filter_mips` | – | Barrier, BindVertexAttribState, BindVertexBuffer, BindVertexStreamState, BufferGetAddress, DrawElements | `f_807d4410`, `f_80298a70`; 14 shared | 2 |
| – | done (libs, `agl_CubeFilter.cpp`): `pass_cubemap_filter_b` 0x807d45e0 | 1728 | – | – | Barrier, BindVertexAttribState, BindVertexBuffer, BindVertexStreamState, BufferGetAddress, DrawElements | `f_807d4410`, `f_80298a70`; 14 shared | 4 |
| – | done (libs, `gsys_EnvCubeDraw.cpp`; only the filter object in the cube itself is tested): `pass_cubemap_filter_caller` 0x8086e790 | 231 | `pass_env_cube_capture`, `pass_env_cube_face_end` | test | – | `f_8353f450`, `f_8353fda0`, `f_8353fde0`, `f_8353c990`; 2 shared | 4 |
| – | stays (setup only, draws nothing): `pass_cubemap_filter_init` 0x80ddaa10 | 10 | – | – | – | – | 0 |
| – | stays (setup only, draws nothing): `pass_env_cube_face_table` 0x80ec4220 | 169 | – | – | – | `f_804e4760`, `f_80ec44d0` | 6 |

### 3. Water and vfx steps, depth probes: 12 functions, 10,287 instructions

| Row | Function | Size | Called from | Seen in | NVN | Other game functions | Indirect |
|---|---|---|---|---|---|---|---|
| 14 | done (libs, `gsys_SurfaceVfx.cpp`; `draw_method_dispatch` is libs, untested; its effects draw in the Deku Tree): `water_surface_vfx_draw` 0x80278650 | 550 | `pass_scene_pipeline` | doc | Barrier | `sead_look_at_camera_update`, `f_8027aef0`; 7 shared | 2 |
| 15 | done (libs, `gsys_DepthProbes.cpp`; drawn in Hyrule Field, never in the Deku Tree): `pass_depth_probes` 0x802867f0 | 2299 | `pass_scene_pipeline` | – | Barrier, BindVertexAttribState, BindVertexBuffer, BindVertexStreamState, BufferGetAddress, DrawElements | 10 shared | 12 |
| 16 | done (libs, `gsys_SurfaceVfx.cpp`; its effects draw in the Deku Tree): `pass_sky_a` 0x802b8eb0 | 373 | – | – | Barrier | `f_8027b1b0`; 4 shared | 2 |
| 17 | done (libs, `vfx_Compute.cpp`; no module or callback of the game adds to a dispatch): `vfx_compute_2x1` 0x81260fc0 | 215 | – | test | – | `vfx_compute_program_bind`, `f_8002d420`, `f_8126a110`, `vfx_ring_buffer_bind_uniform`, `vfx_ring_buffer_bind_storage`, `f_8126a120`, `vfx_emitter_buffer_bind_uniform`, `vfx_emitter_buffer_bind_storage`, `f_8126a130`, `vfx_emitter_ubo_write`, `gfx_bind_storage`, `f_8126a140`, `f_812ac840`, `vfx_callbacks_compute_bind`, `f_812ac830`, `f_8126a150`, `vfx_dispatch_compute`, `f_812ac850`, `vfx_callbacks_compute_post` | 3 |
| 18 | done (libs, `gsys_WaterSim.cpp`, with `water_surface_sim_gate` 0x80067160): `pass_mip_chain_compute` 0x800672e0 | 4629 | – | doc | Barrier, BindProgram, BindTexture, BindUniformBuffer, DeviceGetTextureHandle, DispatchCompute | `uniform_block_bind`; 12 shared | 41 |
| 45 | done (libs, `gsys_ReducePrepass.cpp`; `draw_method_dispatch` is libs, untested): `pass_reduce_prepass` 0x8027a310 | 465 | `pass_scene_pipeline` | – | Barrier | `vfx_draw_by_method`; 5 shared | 2 |
| 53 | done (libs, `gsys_BeforeWater.cpp`; after the water, the navigation models and the drawing at full size run in neither scene): `pass_water_depth_copy` 0x802771e0 | 787 | – | – | Barrier | `f_80277e30`, `f_802780d0`, `f_802731c0`, `f_8353c530`; 10 shared | 4 |
| 61 | done (libs, `gsys_VfxDraw.cpp`; `draw_method_dispatch` is libs, untested): `vfx_draw_scene_method` 0x8027c330 | 334 | `pass_vrs_bilateral`, `pass_water_depth_copy` | test | – | `vfx_core_slot_set`, `vfx_core_texture_set`; 3 shared | 0 |
| – | done from the render job (libs, `gsys_VfxWaterPass.cpp`; the pairs 0x11 / 0x12 and 0x14 / 0x15 draw in neither scene): `pass_water` 0x80279400 | 110 | `pass_water_caller` | test | – | `vfx_draw_methods_14_15`, `vfx_draw_methods_11_12`, `gfx_bind_colour_write_mask`, `vfx_draw_view_kind_method` | 1 |
| – | done from the render job (libs, `gsys_VfxWaterPass.cpp`; two other callers are still the game's): `pass_water_caller` 0x80279b30 | 76 | – | – | – | – | 0 |
| – | done (libs, `gsys_SurfaceVfx.cpp`; in both scenes only its target and barrier, no effects): `pass_sky_b` 0x802b8790 | 373 | – | – | Barrier | `f_8027b1b0`; 4 shared | 2 |
| – | nothing to translate (it only checks an object's type, no NVN call): `pass_weather_copy` 0x81199f00 | 76 | – | – | – | – | 0 |

### 4. Fluid and fog: 8 functions, 12,672 instructions

| Row | Function | Size | Called from | Seen in | NVN | Other game functions | Indirect |
|---|---|---|---|---|---|---|---|
| 21 | done (libs, `gsys_FluidSim.cpp`): `pass_fluid_sim` 0x802adf20 | 4158 | `pass_scene_pipeline` | – | Barrier, DispatchCompute | 12 shared | 0 |
| 34 | done (libs, `gsys_VolumeFogDraw.cpp`): `volume_fog_chain_record` 0x802b22a0 | 4381 | `pass_scene_pipeline` | – | Barrier, DispatchCompute | `volume_fog_882_bind`, `f_80296b40`; 11 shared | 0 |
| 42 | done (libs, `gsys_FogPrepass.cpp`): `pass_fog_prepass_depth` 0x8028a7f0 | 584 | `pass_scene_pipeline` | – | – | 5 shared | 2 |
| 44 | done (libs, `gsys_FogPrepass.cpp`): `pass_fog_half_depth` 0x80289590 | 834 | `pass_scene_pipeline` | test | Barrier, CopyTextureToTexture, TextureViewSetDefaults, TextureViewSetLevels | 5 shared | 3 |
| 46 | done (libs, `gsys_FogPrepass.cpp`): `pass_fog_water` 0x8028b110 | 1278 | `pass_scene_pipeline` | doc | Barrier | `vfx_draw_by_method`, `f_831e49f0`; 4 shared | 8 |
| 46 | done (libs, `gsys_FluidFog.cpp`): `pass_fluid_fog` 0x80295650 | 568 | `pass_fog_water` | doc | DrawMeshTasks, SetGeometryProcessingMode | `f_80296b40`; 9 shared | 0 |
| 46 | done (libs, `gsys_FluidFog.cpp`): `pass_fluid_depth` 0x802ad020 | 453 | `pass_fog_water` | – | Barrier, DrawMeshTasks, SetGeometryProcessingMode | 11 shared | 1 |
| 60 | done (libs, `gsys_SceneDispatch.cpp`): `pass_fog_type3` 0x802a54e0 | 416 | `pass_vrs_bilateral`, `pass_water_depth_copy` | doc | BindVertexAttribState, BindVertexBuffer, BindVertexStreamState, BufferGetAddress, DrawElements | 9 shared | 0 |

### 5. Depth: prepass, linear and half depth, occlusion grid: 18 functions, 8,470 instructions

| Row | Function | Size | Called from | Seen in | NVN | Other game functions | Indirect |
|---|---|---|---|---|---|---|---|
| 23 | done (libs, `gsys_SceneClear.cpp`): `pass_compute_12x1` 0x8067ffb0 | 479 | – | – | DispatchCompute | `depth_grid_constants_write`, `f_802712b0`, `agl_quad_texture_draw`, `f_83559770`; 7 shared | 1 |
| 24 | done (libs, `agl_DepthBufferDraw.cpp`): `job_occlusion_grid_dispatch` 0x8067c310 | 147 | `pass_opaque`, `pass_opaque_xlu` | doc | DispatchCompute | `f_8067c560`; 5 shared | 0 |
| 25 | done (libs, `gsys_Layer3DOpaqueXlu.cpp`): `pass_opaque` 0x806685b0 | 137 | `pass_opaque_xlu` | – | – | 2 shared | 1 |
| 26 | done (libs, `gsys_DepthPasses.cpp`): `pass_sun_occlusion_clear` 0x80660190 | 82 | `pass_scene_pipeline` | – | DispatchCompute | 4 shared | 0 |
| 27 | done (libs, `agl_DepthBufferDraw.cpp`): `pass_linear_depth` 0x802a9520 | 617 | `pass_nld_levels` | – | Barrier, BindVertexAttribState, BindVertexBuffer, BindVertexStreamState, BufferGetAddress, DrawElements | `f_8353a8c0`; 7 shared | 3 |
| 28 | done (libs, `agl_DepthBufferDraw.cpp`): `pass_half_nld_max` 0x802a48b0 | 778 | – | – | Barrier, BindVertexAttribState, BindVertexBuffer, BindVertexStreamState, BufferGetAddress, DrawElements | `f_8353a8c0`; 8 shared | 2 |
| 29 | done (libs, `agl_DepthBufferDraw.cpp`): `pass_occlusion_grid_gather` 0x8067d890 | 485 | `pass_linear_depth_grid` | – | Barrier, DispatchCompute | `f_80d33650`, `f_834bbd20`, `f_834bbd40`, `f_834bbe40`, `f_80b5ba80`; 6 shared | 1 |
| 47 | done (libs, `gsys_ShadingRateImage.cpp`): `f_802a81e0` 0x802a81e0 | 888 | `pass_scene_pipeline` | – | BindVertexAttribState, BindVertexBuffer, BindVertexStreamState, BufferGetAddress, DrawElements, DrawMeshTasks, MemoryPoolFlushMappedRange, MemoryPoolGetFlags, SetGeometryProcessingMode | `draw_texture_handle`; 13 shared | 9 |
| – | done (libs, `gsys_Reprojection.cpp`): `pass_depth_buffer` 0x8065c660 | 1422 | `pass_scene_pipeline` | – | Barrier | `f_8351d020`; 5 shared | 3 |
| – | done (libs, `gsys_ViewClusters.cpp`): `pass_compute_242` 0x80664d00 | 244 | `layer_decals_static_shadow`, `pass_opaque_xlu` | – | SignalEvent, WaitEvent | `frame_list_end_submit`; 3 shared | 0 |
| – | done (libs, `gsys_SceneDepth.cpp`): `pass_soft_edge_depth` 0x80666d20 | 952 | `pass_opaque` | – | Barrier, CopyTextureToTexture, SignalEvent, TextureViewSetDefaults, TextureViewSetLevels, WaitEvent | `f_80667c00`, `frame_list_end_submit`, `f_8067acb0`; 9 shared | 2 |
| – | done (libs, `gsys_SceneDepth.cpp`): `pass_scene_depth_helper` 0x806790d0 | 677 | `pass_opaque_xlu` | – | MemoryPoolFlushMappedRange, MemoryPoolGetFlags | `f_8093c780`, `f_8093d1f0`, `f_80667c00`; 7 shared | 9 |
| – | done (libs, `agl_DepthBufferDraw.cpp`): `pass_nld_chain` 0x80679b70 | 671 | `pass_nld_levels`, `pass_nld_level` | – | – | `f_8067acb0`; 2 shared | 1 |
| – | done (libs, `gsys_DepthPasses.cpp`): `pass_nld_levels` 0x8067a5f0 | 150 | – | – | Barrier | `f_8351d260`; 1 shared | 0 |
| – | done (libs, `gsys_DepthPasses.cpp`): `pass_nld_level` 0x8067a850 | 116 | `pass_scene_layers_b`, `pass_nld_levels` | – | – | `f_80038030`, `f_8351d190` | 0 |
| – | done (libs, `agl_DepthBufferDraw.cpp`): `pass_raw_depth_chain` 0x8067aa20 | 163 | `pass_scene_depth_helper`, `pass_nld_level` | – | – | `f_8067acb0`, `f_8067b9b0`, `f_8351dd30`, `f_8351dda0`; 3 shared | 0 |
| – | done (libs, `gsys_GBufferMerge.cpp`): `pass_linear_depth_grid` 0x8067d7a0 | 58 | `pass_opaque_xlu` | – | – | `f_8067cfc0`, `f_8067d460`, `f_8067c9a0` | 0 |
| – | done (libs, `gsys_XluZPrePass.cpp`): `pass_xlu_zprepass` 0x80680b80 | 404 | `pass_water_depth_copy`, `layer_post_effects` | – | – | `f_806811d0` | 0 |

### 6. Screen-space shadow, ambient occlusion, VRS: 15 functions, 7,102 instructions

| Row | Function | Size | Called from | Seen in | NVN | Other game functions | Indirect |
|---|---|---|---|---|---|---|---|
| 30 | done (libs, `gsys_ScreenSpaceShadow.cpp`): `screen_space_shadow_dispatch` 0x8065e9a0 | 506 | `pass_scene_pipeline` | doc | DispatchCompute | 11 shared | 0 |
| 31 | done (libs, `gsys_SsaoDraw.cpp`; the maker of the depth's levels, 0x8353cbc0, is `agl_TextureLevels.cpp`, only run on a made-up texture, never from this caller: equal calls and block values): `pass_ssao_chain` 0x802a0590 | 1136 | `pass_scene_pipeline` | – | Barrier, DispatchCompute | `f_8353cbc0`; 12 shared | 0 |
| 58 | done (libs, `gsys_SceneEnd.cpp`; the second event kind was only forced, its freeing step with no NVN calls to compare; `f_80276210`, the radial blur texture, is libs too (`EndTargets::Draw`), only forced: 83 calls and the 12 block values equal, never drawn in our scenes): `pass_vrs_bilateral` 0x802740c0 | 715 | – | – | Barrier, BindShadingRateImage, ShadingRateImagePalette, SignalEvent, WaitEvent | `f_80276210`, `f_80274bf0`, `f_80274e40`, `f_802750a0`, `f_831f4600`, `f_831e2b50`, `f_809f1170`, `f_8025d950`; 11 shared | 3 |
| 58 | done (libs, `gsys_SceneEnd.cpp`): `pass_vrs_bilateral`'s draw 0x802757d0 | 219 | `pass_vrs_bilateral` | – | DrawArrays | 9 shared | 0 |
| 58 | done (libs, `agl_DepthBufferDraw.cpp`, `DispatchEnd`; from the linear depth and in a compute list are untested): `depth_buffer_effects_end` 0x8067e030 | 200 | `pass_vrs_bilateral`, `layer_post_effects` | – | Barrier, DispatchCompute | `f_80d33650`, `f_834bbd20`, `f_834bbd40`, `f_834bbe40`, `f_80b5ba80`; 4 shared | 0 |
| – | done (libs, `gsys_BilateralGrid.cpp`; no scene reaches it, only forced: its one-step and three-step forms have equal calls and equal block values; a given mask texture is untested): `pass_bilateral_grid` 0x802754d0 | 190 | `pass_vrs_bilateral` | – | – | 3 shared | 0 |
| – | done (libs, `gsys_LightPrepass.cpp`): `pass_shadow_prepass_light` 0x8065dca0 | 82 | `pass_scene_pipeline` | – | – | – | 0 |
| – | done (libs, `gsys_LightPrepass.cpp`): `pass_shadow_prepass_temp` 0x8065ddf0 | 226 | `pass_shadow_prepass_light` | – | – | 4 shared | 0 |
| – | done (libs, `gsys_LightPrepass.cpp`): `pass_shadow_prepass` 0x8065e180 | 519 | `pass_shadow_prepass_light` | doc | – | `f_83569b20`; 3 shared | 1 |
| – | done (libs, `gsys_ShadingRateImage.cpp`): `pass_shading_rate_image` 0x8065f190 | 317 | `pass_scene_pipeline` | – | – | 2 shared | 1 |
| – | done (libs, `gsys_SsaoDraw.cpp`): `pass_ssao_work` 0x80660010 | 96 | `pass_scene_pipeline` | – | – | 1 shared | 0 |
| – | done (libs, `gsys_SsaoDraw.cpp`): `pass_ssao` 0x80663c20 | 183 | `pass_scene_pipeline` | – | – | 2 shared | 0 |
| – | done (libs, `gsys_ScreenSpaceShadow.cpp`): `pass_screen_space_shadow` 0x80664830 | 306 | `pass_scene_pipeline` | doc | – | 2 shared | 1 |
| – | done (libs, `gsys_BilateralGrid.cpp`; no scene reaches it, only forced: its one-step and three-step forms have equal calls and equal block values; a given mask texture is untested): `pass_bilateral_grid_compute` 0x808bf670 | 2220 | `pass_vrs_bilateral` | – | Barrier, DispatchCompute | `f_80ec8de0`; 18 shared | 0 |
| – | done (libs, `gsys_ScreenSpaceOcclusion.cpp`; no scene makes its object, only forced: its three methods and both blurs have equal calls and equal block values; a depth target of another size, the depth modes other than the game's and showing the result in the view are untested; the check does not compare which texture is bound; the branch for a given buffer, always null, is left out): `pass_ao_bilateral` 0x80947090 | 187 | `pass_opaque_xlu` | – | – | `f_80947380` | 0 |

### 7. Closest surface: 2 functions, 6,218 instructions

| Row | Function | Size | Called from | Seen in | NVN | Other game functions | Indirect |
|---|---|---|---|---|---|---|---|
| 32 | done (libs, `gsys_WaterVolumeDraw.cpp`, with `water_volume_draw_shape` 0x8029ffa0): `pass_closest_surface` 0x80299510 | 6175 | `pass_scene_pipeline` | doc | Barrier, BindVertexAttribState, BindVertexBuffer, BindVertexStreamState, BufferGetAddress, DrawElements | `water_volume_draw_shape`; 14 shared | 11 |
| 32 | done (libs, `gsys_RenderJob.cpp`): `draw_mesh_submesh_range` 0x8029fef0 | 43 | – | test | – | `gpu_buffer_address_get`, `draw_elements_instanced` | 0 |

### 8. Sun shadow: 10 functions, 2,266 instructions

| Row | Function | Size | Called from | Seen in | NVN | Other game functions | Indirect |
|---|---|---|---|---|---|---|---|
| 33 | done, the variance shadow map compared with its setting forced (libs, `gsys_SunShadowDraw.cpp` and the other `gsys_SunShadow*` files): `pass_sun_shadow` 0x80668fc0 | 293 | `pass_opaque_xlu` | test | – | 1 shared | 1 |
| – | done, the variance shadow map compared with its setting forced (libs, `gsys_SunShadowDraw.cpp` and the other `gsys_SunShadow*` files): `pass_sun_shadow_cascade_caller` 0x8028f770 | 63 | `pass_sun_shadow` | test | – | `sun_shadow_cascade_end`, `sun_shadow_vsm_pass` | 1 |
| – | done, the variance shadow map compared with its setting forced (libs, `gsys_SunShadowDraw.cpp` and the other `gsys_SunShadow*` files): `pass_sun_shadow_cascade` 0x8028f980 | 260 | `pass_sun_shadow_cascade_caller` | test | – | `f_8098dc60`, `f_806546a0`, `f_83567ef0`; 2 shared | 0 |
| – | done, the variance shadow map compared with its setting forced (libs, `gsys_SunShadowDraw.cpp` and the other `gsys_SunShadow*` files): `pass_sun_shadow_alloc` 0x80669460 | 334 | `pass_sun_shadow_cascade`, `pass_sun_shadow` | test | – | `f_8351dda0`; 3 shared | 1 |
| – | done, compared with its setting forced (libs, `gsys_StaticShadowDraw.cpp`): `pass_static_shadow_depth` 0x809ec950 | 98 | – | – | – | `f_809e81e0`; 5 shared | 0 |
| – | done (libs, `gsys_SunShadowQuality.cpp`; what it writes into its object and views equals the game's at 50%, 100%, 200% and 400%, and so do the flags outside the object; a change while the game runs gives the game's sizes, and one above the start's waits; draws nothing): `pass_sun_shadow_quality_init` 0x80ea2450 | 54 | – | – | – | `f_80ea2530`, `sun_shadow_quality_reset` | 0 |
| – | done (libs, `gsys_SceneResolution.cpp`; all it writes equals the game's with our patches: 0 of 1,301 updates differ while Link walks and the camera turns (Hyrule Field), and 0 of 1,001 updates differ in Hyrule Field at 100% and 200% and in the Deku Tree at 50% and 200%; at 50% in Hyrule Field 0 of 901 with the build before the scale limit's fix; not compared: the frames in which something starts over or loads, and the frames with a new base size; draws nothing): `scene_resolution_update` 0x831f3200 | 1010 | `gfx_system_update` | – | – | – | – |
| – | done (libs, `gsys_ResolutionControl.cpp`; its result, its object and its samples equal the game's at 100% and 50% and with the game choosing for 701 updates in Hyrule Field and the Deku Tree; with faked GPU times and camera turns 2,801 updates, steps up and down over 10 scales, fast turn, held level and restart, 0 differ; not reached: two camera angle branches that an earlier test always catches; not run on purpose: the flag that makes no level the first; draws nothing): `dynres_config_update` 0x80825aa0 | 713 | `scene_resolution_update` | – | – | – | – |
| – | done (libs, `gsys_BaseResolution.cpp`; sizes, levels, waits and flags equal the game's in every call at 100% and 50% in Hyrule Field with outputs of 2048x1152, 2560x1440, 3840x2160, 5120x1440, the handheld profile and a window resized twice; a set with more than 16 levels, faked, too; draws nothing): `display_base_resolution` 0x80ea2f30 | 104 | `scene_resolution_update` | – | – | – | – |
| – | done (libs, `gsys_BaseResolution.cpp`; equal in 207 of 207 calls at 100% and 190 of 190 at 50%; draws nothing): `dynres_fixed_flag` 0x831f41d0 | 81 | `scene_resolution_update` | – | – | – | – |
| – | done (libs, `gsys_DisplaySettings.cpp`; all it writes equals the game's with our patches: 0 of 1,001 updates differ in Hyrule Field at 100% and in the Deku Tree at 50%, 0 of 701 in Hyrule Field with the handheld profile, 0 of 1,001 there with two window resizes; its `display_frame_max_size` 0x8114c5e0 is libs' too; draws nothing): `display_scale_mode_select` 0x806702e0 | 341 | `gsys_system_task_precalc` | – | – | – | – |
| – | open (held by the views agent; our field of view and picture shape setting; draws nothing): `camera_view_loop` 0x804e48c0 | 1469 | `f_8022f9c0` | – | – | – | – |
| – | open (held by the views agent; reads the GPU's time for the resolution code; draws nothing): `lyr_hook_30_gpu_timing` 0x80350b40 | 1049 | two pointers | – | – | – | – |
| – | done, compared with its setting forced (libs, `gsys_SunShadowReduce.cpp`): `pass_shadow_reduce_depth` 0x83568010 | 552 | – | – | – | `gfx_texture_format_byte10`, `f_80ec8de0`, `f_806546a0`, `f_8093c780`, `f_8093d1f0`, `f_83559fa0`, `f_8355a0a0`, `f_83559f20`, `f_83558c20`, `f_8355a020`, `f_809f03f0`, `f_809f0790`; 13 shared | 1 |
| – | written, not tested (libs, `gsys_DebugColorDraw.cpp`): `pass_shadow_copy` 0x83572be0 | 365 | – | – | – | `f_83572aa0`, `f_80ec8de0`, `shader_uniform_block_bind`, `f_831f4600`, `f_834c3b40`, `f_809f1170`; 15 shared | 1 |
| – | done, compared with its setting forced (libs, `gsys_ShadowMaskDraw.cpp`): `pass_shadow_mask_temp` 0x83626d20 | 81 | `pass_shadow_mask_temp_draw` | – | – | `f_835a6b90`; 4 shared | 0 |
| – | done, compared with its setting forced (libs, `gsys_ShadowMaskDraw.cpp`): `pass_shadow_mask_temp_draw` 0x83626e70 | 166 | `layer_scene_layers` | – | – | `f_836269a0`, `f_83626ac0`, `f_83626be0`, `f_809f03f0`; 9 shared | 1 |

### 9. Local shadow, light visibility: 5 functions, 9,588 instructions

| Row | Function | Size | Called from | Seen in | NVN | Other game functions | Indirect |
|---|---|---|---|---|---|---|---|
| 36 | done (libs, `gsys_LocalShadowDraw.cpp`): `light_visibility_pass` 0x80658660 | 2655 | `pass_scene_pipeline` | doc | BindUniformBuffer, BufferBuilderSetDefaults, BufferBuilderSetDevice, BufferBuilderSetStorage, BufferFinalize, BufferGetAddress, BufferInitialize, DispatchCompute, MemoryPoolFlushMappedRange, MemoryPoolGetFlags | `f_80298a70`, `uniform_block_bind`; 7 shared | 51 |
| 37 | done (libs, `gsys_LocalShadowResolve.cpp`; the casters' vfx draw, the stored maps' draw `f_831e5990` and a light's map made anew run with test objects only; the half depth variant not run): `pass_local_shadow` 0x80255be0 | 5961 | `pass_scene_pipeline` | test | Barrier, BindProgram, BindTexture, BindUniformBuffer, BindVertexAttribState, BindVertexBuffer, BindVertexStreamState, BufferBuilderSetDefaults, BufferBuilderSetDevice, BufferBuilderSetStorage, BufferFinalize, BufferGetAddress, BufferInitialize, CallCommands, DeviceGetTextureHandle, DrawElements, MemoryPoolFlushMappedRange, MemoryPoolGetFlags, SetDepthRange, SetScissor, SetViewport | `sead_persp_proj_inline_a`, `vfx_core_texture_set`, `uniform_block_bind`, `f_831e5990`; 17 shared | 63 |
| 37 | done (libs, `gsys_LocalShadowMap.cpp`; the dynamic texture of a map run with test objects only): `pass_local_shadow_depth` 0x802640a0 | 707 | `pass_local_shadow`, `pass_local_shadow_updatable` | – | SetDepthRange, SetScissor, SetViewport | `f_80264bb0`; 3 shared | 3 |
| – | done (libs, `gsys_LocalShadowMap.cpp`; run with test objects only, no scene has one): `pass_local_shadow_updatable` 0x80663f00 | 193 | `pass_scene_pipeline` | – | – | `f_802b7db0` | 0 |
| – | done (libs, with `local_shadow_view_draw` 0x80663ac0; run with test objects only): `pass_local_shadow_static` 0x80f76a20 | 72 | – | – | – | `f_802b7db0` | 0 |

### 10. Deferred lighting, wet mask, skin: 9 functions, 10,515 instructions

| Row | Function | Size | Called from | Seen in | NVN | Other game functions | Indirect |
|---|---|---|---|---|---|---|---|
| 39 | done (libs): `pass_wet_mask` 0x80669b80 | 2256 | `pass_scene_pipeline` | – | BindVertexAttribState, BindVertexBuffer, BindVertexStreamState, BufferGetAddress, DrawElements | `mtx34_inverse`, `vfx_core_texture_set`; 16 shared | 5 |
| 40 | done (libs): `pass_deferred_lighting` 0x8066bec0 | 3792 | `pass_scene_pipeline` | doc | Barrier, DrawArrays | `f_809ebf80`; 20 shared | 11 |
| 43 | done (libs): `pass_skin_shading` 0x8028ca00 | 2668 | `pass_scene_pipeline` | – | Barrier | `f_8028c690`, `agl_quad_texture_draw`; 16 shared | 8 |
| 43 | done (libs): `f_8028fd90` 0x8028fd90 | 139 | `pass_skin_shading`, `pass_deferred_lighting` | – | UpdateUniformBuffer | `agl_quad_texture_draw`; 3 shared | 0 |
| – | done (libs): `pass_set_rt_b` 0x8025dae0 | 485 | `layer_scene_layers`, `pass_local_shadow` | test | SetRenderTargets, TextureViewSetDefaults, TextureViewSetLayers, TextureViewSetLevels | `f_8025e280`, `f_8025e4d0`; 2 shared | 5 |
| – | done (libs): `pass_clear_helper` 0x80263b60 | 335 | `pass_env_cubemap_face`, `pass_local_shadow_depth` | test | ClearColor, SetDepthRange, SetScissor, SetViewport, TextureViewSetDefaults, TextureViewSetLevels | 2 shared | 6 |
| – | done (libs): `pass_rt_setup` 0x8028f500 | 153 | `layer_list_record_post`, `pass_reduce_prepass` | test | – | 2 shared | 0 |
| – | done (libs): `pass_reflection` 0x8360b600 | 680 | `pass_opaque_xlu` | – | – | `f_80355650`, `f_80c559e0`, `f_809f03f0`, `f_8113f120`; 24 shared | 2 |
| – | done (libs): `pass_reflection_channels` 0x8360c100 | 7 | – | – | – | `f_8353a260` | 0 |

Translated here: `pass_deferred_lighting` (with `f_809ebf80`), `pass_skin_shading`, `pass_wet_mask`, `pass_reflection` and `pass_reflection_channels`. Paths of the first that no scene has
reached: the kernel blur (`f_809ebf80`), the blur at the full and at a quarter of the size, and texture 7.
Of the second: no scene has reached the mip levels of one texture, two levels, more than one blur of a level, the border, the
other format, the view's own depth as the first depth target, and the pass switched off.
Of the third: no scene has reached the effects, nor a volume of another kind or with its last number at 0 or above. The
second draw ran only with its switch forced on.
Of the fourth: the game made no reflection object in the five scenes looked at, so it ran only on made-up objects (all four
formats, with and without reduction, 0 to 3 blurs); its models' callback ran only empty. The fifth never ran.

### 11. Scene colour steps and the pipeline switch: 15 functions, 11,103 instructions

| Row | Function | Size | Called from | Seen in | NVN | Other game functions | Indirect |
|---|---|---|---|---|---|---|---|
| 20 | done (libs, `gsys_GpuCull.cpp`): `cull_gpu_dispatch` 0x80364080 | 649 | `pass_scene_pipeline` | test | DispatchCompute, MemoryPoolFlushMappedRange, MemoryPoolGetFlags, MemoryPoolInvalidateMappedRange | `f_80296b40`; 8 shared | 11 |
| 48 | done (libs, `gsys_Layer3DOpaqueXlu.cpp`; the passes it calls are not): `pass_opaque_xlu` 0x80a47660 | 1649 | `layer_item_step`, `layer_3d_delegate_invoke` | doc | Barrier, WaitEvent | `f_8067fe20`, `f_834bd0e0`, `f_835b3870`, `f_83620810`, `f_802731c0`, `f_80656e30`, `f_836189c0`, `f_8360daf0`, `f_8028c510`, `f_8067acb0`, `f_8360dcd0`, `f_8360d9b0`, `f_80272ae0`, `gsys_vfx_compute`, `f_8360dbe0`, `f_83618cb0`, `f_8067c9a0`, `f_8360d180`, `f_835b4890`, `f_8360d380`, `f_8360d430`, `f_8360d6e0`, `f_8360d7b0`, `f_836c3670`, `f_8360a1b0`, `f_8360da30`, `f_836c36f0`, `f_8360d820`; 4 shared | 29 |
| 49 | done (libs, `gsys_SceneDispatch.cpp`): `pass_scene_dispatch` 0x8065fa70 | 239 | `pass_scene_pipeline` | – | Barrier, DispatchCompute | 5 shared | 0 |
| 50 | done (libs, `gsys_SceneDispatch.cpp`): `f_802a7380` 0x802a7380 | 919 | `pass_scene_pipeline` | – | BindVertexAttribState, BindVertexBuffer, BindVertexStreamState, BufferGetAddress, DrawElements | 11 shared | 0 |
| 52 | done (libs, `gsys_SceneColor.cpp`): `pass_half_color` 0x802a3700 | 698 | `layer_scene_layers` | – | Barrier, BindVertexAttribState, BindVertexBuffer, BindVertexStreamState, BufferGetAddress, DrawElements | 11 shared | 2 |
| 54 | done (libs, `gsys_Layer3DEffects.cpp`; the passes it calls are not): `pass_scene_layers_b` 0x80668370 | 141 | `layer_scene_layers` | – | – | `f_8067c9a0`, `f_8027f6e0`, `f_836c4ab0`, `f_8351d360`; 2 shared | 1 |
| 55 | done (libs, `gsys_Layer3DEffects.cpp`; the passes it calls are not): `layer_scene_layers` 0x80070350 | 336 | `layer_item_step`, `layer_3d_delegate_invoke` | – | – | `f_8027f2b0`; 3 shared | 5 |
| – | done (libs, `gsys_SceneColor.cpp`): `pass_aa_color` 0x802707b0 | 215 | `pass_aa` | – | – | 3 shared | 1 |
| – | done, its drawing untested (libs, `gsys_Snapshot.cpp`; the list is filled when an actor with a Snapshot component is made, `game__component__SnapshotParam`: 0x82ed7500, `texdata_snapshot_textures`, 0x831f93a0; no such actor in both scenes): `pass_snapshot` 0x8065afe0 | 1440 | `pass_scene_pipeline` | – | – | `f_836207f0`, `f_83542590`, `f_835c3520`, `f_835c3560`, `f_835c34c0`, `f_83613830`, `f_8027b6b0`, `f_8027b6a0`, `f_831f9250`, `f_831f9240`, `f_83af0640`, `model_list_point_calc`, `f_834bba40`, `f_8353ab40`, `f_831f9820`, `f_80dd9840`; 27 shared | 5 |
| – | done (libs, `gsys_ScenePhases.cpp`, `gsys_SceneLights.cpp`; phase 0xc, compared one frame the game's and the next libs': in Hyrule Field, in the first 500 pairs, 29 differ, and 27 with the game against itself; one kind seen once only with ours; an earlier game-against-itself run differs at the same call): `pass_scene_pipeline` 0x80660320 | 3428 | `pass_scene_pipeline_entry` | doc | Barrier, BindShadingRateImage, MemoryPoolFlushMappedRange, MemoryPoolGetFlags, SetDepthRange, SetScissor, SetViewport, ShadingRateImagePalette, SignalEvent, WaitEvent | `map_frame_hook`, `f_802b8d70`, `gsys_vfx_compute`, `water_surface_sim_gate`, `frame_list_end_submit`, `f_80663ac0`, `f_806638b0`, `f_8065f690`, `f_834bbd40`, `f_834bbe40`, `f_831f4490`, `fluid_sim_gate`, `f_831fa8f0`, `f_802b9490`; 8 shared | 9 |
| – | done (libs, `gsys_Stars.cpp`, with the stars' draws; read only, not run): `pass_stars` 0x80663980 | 77 | `pass_scene_pipeline` | – | – | `f_806699a0`, `vfx_star_ctx`, `f_834c0e00` | 0 |
| – | done (libs, `gsys_ColorCopy.cpp`): `pass_copy_color_buffer` 0x80697370 | 601 | – | – | WaitEvent | `f_80697fd0`, `f_80697170`, `f_806986e0`, `f_80696dd0`, `f_80697e10`, `f_80698290`, `f_80697ce0`, `f_80696910`, `f_80ec8de0`, `f_809f0790`, `f_8025d950`, `f_831f7f00`, `camera_alpha_colour_draw`, `f_831fb660`, `f_831e4fe0`, `f_80a0a100`; 8 shared | 2 |
| – | done (libs, `gsys_SceneDispatch.cpp`): `pass_copy_target` 0x809edb50 | 144 | `pass_snapshot`, `pass_copy_color_buffer` | – | CopyTextureToTexture, TextureViewSetDefaults, TextureViewSetLevels | – | 0 |
| – | done (libs, `gsys_VolumeMask.cpp`): `pass_volume_mask` 0x83618e70 | 204 | `pass_opaque_xlu` | – | – | `f_834c2540`, `f_834c2630`, `f_834c2560`, `f_834c1e80`, `f_834c47d0`; 1 shared | 0 |
| – | done, not run in both scenes (libs, `gsys_SnapshotModels.cpp`, with 0x836cc570): `pass_snapshot_models` 0x836ccdf0 | 363 | `pass_opaque_xlu` | – | – | `f_835bc620`, `f_836cd480`, `texture_copy_levels`, `dta_alloc_b`, `f_836cd3e0`, `f_836cc570`, `f_836ccd80`; 18 shared | 0 |

### 12. Depth of field, radial and motion blur: 4 functions, 5,443 instructions

| Row | Function | Size | Called from | Seen in | NVN | Other game functions | Indirect |
|---|---|---|---|---|---|---|---|
| 59 | done (libs, `gsys_DofFinal.cpp`): `pass_dof` 0x80280270 | 5074 | `pass_dof_stage` | test | Barrier, UpdateUniformBuffer | `f_802851c0`, `f_80c73380`, `f_83550ec0`, `f_809f0790`, `f_83550fc0`, `shader_uniform_block_bind`, `f_805c0d50`, `f_834a5670`, `f_834a5500`, `f_83551120`; 17 shared | 9 |
| – | done (libs, `gsys_PostStage.cpp`; with the second version `f_83515de0`, `gsys_DofStage.cpp`, which neither scene uses): `pass_dof_stage` 0x8027f550 | 99 | – | test | Barrier | `f_8027fc80`, `f_83515de0` | 0 |
| – | done, run only with test input (libs, `gsys_MotionBlur.cpp`): `pass_motion_blur` 0x8357aa80 | 213 | `layer_post_effects` | – | – | `f_80dd9840`, `f_8353c530`; 19 shared | 2 |
| – | done, run only with test input (libs, `gsys_RadialBlur.cpp`, with 0x8361b770, 0x8361aee0 and 0x8361b890): `pass_radial_blur` 0x8361b1a0 | 57 | `layer_post_effects` | – | – | `f_8361b290`, `f_8361b390`, `f_8361b600`; 1 shared | 0 |

### 13. Bloom, f_809d0690 and f_809ed4d0: 9 functions, 10,769 instructions

| Row | Function | Size | Called from | Seen in | NVN | Other game functions | Indirect |
|---|---|---|---|---|---|---|---|
| 61 | done (libs, `gsys_Layer3DEffects.cpp`; the passes it calls are not): `layer_post_effects` 0x8027e840 | 668 | `layer_item_step`, `layer_3d_delegate_invoke` | doc | – | `f_8027f4c0`, `f_8027f2b0`, `f_8025d950`, `f_8027f950`, `f_80273120`, `f_802731c0`, `f_8361b770`, `f_8361aee0`, `f_8361b890`, `f_83579320`, `f_835a5a20`, `f_8360c0a0`, `f_834c2000`, `f_8360de60`; 4 shared | 7 |
| 62 | done (libs, `gsys_Bloom.cpp`): `pass_bloom_blur` 0x80267200 | 3575 | `pass_bloom_detect` | doc | Barrier, BindProgram, BindTexture, BindUniformBuffer, BufferGetAddress, DeviceGetTextureHandle, DrawElements, SetDepthRange, SetScissor, SetViewport, UpdateUniformBuffer | 9 shared | 19 |
| 62 | done (libs, `gsys_Bloom.cpp`; the debug pictures are still the game's): `pass_bloom_detect` 0x8026a9e0 | 5265 | `pass_bloom_stage` | test | Barrier, BindVertexAttribState, BindVertexBuffer, BindVertexStreamState, BufferGetAddress, DrawElements, SetDepthRange, SetScissor, SetViewport, UpdateUniformBuffer | `f_80298d10`, `shader_uniform_block_bind`, `f_8093d1f0`, `f_8354c2e0`; 20 shared | 15 |
| 63 | done (libs, `gsys_LensFlare.cpp`: the lens flares): `f_809d0690` 0x809d0690 | 360 | – | – | – | `f_834a52d0`, `f_8356dd10`; 13 shared | 2 |
| 63 | done (libs, `gsys_LensFlare.cpp`: how much of a light can be seen; with `f_8027f3a0`): `f_809ed4d0` 0x809ed4d0 | 416 | `f_8027f3a0` | – | Barrier, BindVertexAttribState, BindVertexBuffer, BindVertexStreamState, BufferGetAddress, DrawElements | 8 shared | 2 |
| – | done, untested (libs, `gsys_DebugPasses.cpp`; what it calls for each shape, 0x83613d40, is still the game's): `pass_visualize_debug` 0x8027e440 | 159 | `layer_post_effects` | – | – | 2 shared | 0 |
| – | done (libs, `BloomStage::Draw`; it reads the bloom setting): `pass_bloom_stage` 0x8027e6c0 | 93 | `layer_post_effects` | test | – | `f_8354c2d0` | 0 |
| – | done, untested (libs, `gsys_DebugPasses.cpp`): `pass_visualize_opa_debug` 0x83614030 | 60 | `pass_opaque_xlu` | – | – | 2 shared | 0 |
| – | done, untested (libs, `gsys_DebugPasses.cpp`): `pass_pick_debug` 0x83614120 | 173 | `pass_visualize_debug`, `pass_scene_pipeline` | – | – | `f_834bb910`, `f_80c559e0`; 11 shared | 2 |

### 14. Tone mapping, SMAA, final blit, UI clear: 13 functions, 3,719 instructions

| Row | Function | Size | Called from | Seen in | NVN | Other game functions | Indirect |
|---|---|---|---|---|---|---|---|
| 64 | done (libs, `gsys_ToneMapping.cpp`): `pass_copy_aa` 0x802abe30 | 1145 | – | doc | Barrier, BindVertexAttribState, BindVertexBuffer, BindVertexStreamState, BufferGetAddress, DrawElements | `f_835c34e0`; 16 shared | 1 |
| 65 | done (libs, `gsys_Smaa.cpp`): `smaa_ndsr_blend_dispatch` 0x81503720 | 273 | `pass_smaa_args` | – | Barrier, BindImages, BindProgram, BindStorageBuffers, BindTextures, BindUniformBuffer, DispatchCompute, DispatchComputeIndirect, PushComputeConstants, TextureGetFormat, TextureGetHeight, TextureGetWidth | – | 0 |
| 66 | done (libs, `agl_WindowBlit.cpp`; 0x83539e90, drawn over it when the debug overlay exists, is still the game's): `pass_final_blit` 0x80285b00 | 669 | – | – | Barrier, SetDepthRange, SetRenderTargets, SetScissor, SetViewport, TextureViewSetDefaults, TextureViewSetFormat | `f_80286580`, `f_8113f120`, `f_83539e90`, `f_835553c0`, `f_83559670`, `f_835598a0`; 6 shared | 0 |
| – | done (libs, `agl_LayerDisplay.cpp`): `pass_ui_layer_b` 0x802650f0 | 150 | – | – | – | 1 shared | 2 |
| – | done (libs, `gsys_Layer3DEffects.cpp`; the passes it calls are not): `layer_step_kind9` 0x802702e0 | 263 | `layer_item_step`, `layer_3d_delegate_invoke` | – | – | `layer3d_frame_output`, `f_80270700`, `f_802731c0`, `f_8027f950`, `f_836143e0`, `f_835725b0`, `f_83572bb0`, `f_836273f0`, `f_835a5a20`, `f_8360c0a0`, `f_834c2000`; 3 shared | 4 |
| – | done (libs, `gsys_Layer3DEffects.cpp`): `pass_aa` 0x80270b10 | 161 | `layer_step_kind9` | – | – | `f_809ef7f0`, `f_80270f20`, `f_80273630`, `f_8354c700` | 0 |
| – | done (libs, `gsys_Layer3DEffects.cpp`): `pass_smaa` 0x80270da0 | 96 | `pass_aa` | – | – | `f_83621ef0`; 1 shared | 2 |
| – | done (libs, `gsys_Smaa.cpp`, up to the network: the game's, or the host's upscaler; it runs with `render_scale` below 100%: equal calls; the light kind's argument block was read on both sides and agrees; kinds 1 and 2 have no network in this game and are untested): `pass_smaa_output` 0x802715b0 | 294 | – | – | – | `ndsr_network_kind`, `ndsr_network_run_kind3`, `ndsr_network_run_kind1`, `ndsr_network_run_kind2`; 2 shared | 0 |
| – | done (libs, `gsys_Smaa.cpp`; `f_815020a0` is not): `pass_smaa_edge` 0x80271be0 | 425 | `pass_smaa_output` | – | Barrier, TextureGetTextureAddress, TexturePoolRegisterTexture, TextureViewSetDefaults, TextureViewSetFormat | `f_80272290`, `f_815020a0`; 2 shared | 0 |
| – | done (libs, `gsys_Smaa.cpp`): `pass_smaa_args` 0x802722b0 | 90 | `pass_smaa_edge` | – | DeviceGetImageHandle, DeviceGetTextureHandle, TextureGetHeight, TextureGetWidth | – | 0 |
| – | done (libs, `agl_Layer.cpp`, `LayerDisplay::RecordBeginEnd`): `pass_ui_layer_clear` 0x802800c0 | 74 | – | test | – | – | 2 |
| – | done (libs, `gsys_Smaa.cpp`): `pass_texture_clear` 0x81503660 | 48 | `pass_smaa_args` | – | ClearTexture | – | 0 |
| – | done (`EffectStep::HasToneTarget`): `pass_tone_target_gate` 0x8360e020 | 31 | `layer_step_kind9` | – | – | `f_83613830` | 0 |
