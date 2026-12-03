# The hooks, and where a higher hook is better

A **hook** is our patch that runs in place of a game function and calls libs. This page asks of each hook: would a hook
one or more levels above replace several hooks with one?

- **Read only**, at `526ab61ce`. Nothing was built or run. Every hook is in [hooks.tsv](hooks.tsv): 211 rows, with its game function, its callers and the result.
- 205 are whole functions, 6 are in the middle of a function ("AT"). Together about 2,480 lines and 200 reads of game memory.
- **Live caller**: a game function that can still run when our code is on. It is live if a table or a variable points to it, if code takes its address,
  if libs calls it, or if another live function calls it. A function we hook ends the search, because its own body does not run.
- "Live" is on the safe side: many of these functions never run in a normal game.
- **Blind spot:** a hook in the middle of a function is not seen. The frame's job loop (`job_scheduler`) has one that skips its drawing parts, so its drawing calls look live but are not.
- **Off and check runs** still use every hook: the game's own code then runs. "Delete" below means: together with the check and the off switch.

## Result

| Group | Hooks | Lines | Reads | Result |
|---|---|---|---|---|
| 0. Reached only from functions we hook | 37 | 392 | 3 | **delete**, nothing replaces them |
| 1. The pipeline's listener and its callbacks | 10 | 76 | 4 | **go** by direct calls |
| 2. View block update | 13 | 241 | 38 | **one hook function**, but 7 copies in the game |
| 2b. Other block writers | 4 | 90 | 22 | partly with 2 |
| 3. Environment update | 7 | 137 | 23 | **one hook**; large code missing |
| 4. Layers | 11 | 80 | 0 | **9 go** for 2 |
| 5. Anti-aliasing | 2 | 22 | 0 | **one hook**, 1 missing function |
| 6. Fluid | 2 | 22 | 0 | **go**; port 79 instructions |
| 7. Resolution | 5 | 139 | 30 | 2 or 3 of 5 are inside another hook |
| 8. Jobs and readings | 4 | 76 | 15 | stay |
| 9. Drawing helpers | 62 | 624 | 10 | stay until the leftover draws are ported |
| 10. Passes with one or two game callers | 16 | 188 | 2 | **about 10 go**, small functions |
| Effects | 8 | 75 | 1 | with section G |
| 2D interface | 15 | 228 | 38 | stay at this level |
| Called through a table or registered | 8 | 88 | 13 | two go (below) |
| Memory pools | 1 | 5 | 0 | stay: the memory level |
| In the middle of a function | 6 | | | 3 go when the job loop is ours |

## Best first

**1. Delete group 0 (37 hooks).** Examples: `deferred_lighting`, `bloom_detect`, `dof`, `wet_mask`, `skin_shading`, `scene_clear`, `occlusion_depth`, `sky_tables`. All their callers are
hooked or dead, nothing points to them, and no code takes their address. `pass_sun_shadow`, `pass_wet_mask` and `pass_skin_shading` are also in libs' call list; the last two
are already direct calls on `wt/shims-now`, and `pass_sun_shadow` is called only while the check runs.
Cost: none, but not before the off switch goes. First test: make each print if it runs, for one normal run.

**2. The listener (5 hooks now, 5 more after).** libs calls the game's listener, our hook catches it, libs runs again. Call `PipelineListener::Send` directly: 5 hooks
and 5 virtual entries go ([draw-virtuals.md](draw-virtuals.md), rank 1). Missing: 163 instructions in 3 small functions.
Then let `Send` know the code of the five callbacks registered by `gfx_module_init_register`: `pass_water_depth_copy`, `scene_listener_draw`, `pass_vrs_bilateral`, `pass_copy_color_buffer`, `pass_vegetation_compute`.
These hooks go too. `pass_scene_pipeline` is the same case through `pass_scene_pipeline_entry` (13 instructions). Why not higher: other code registers callbacks in the same lists, so the lists stay.

**3. Small game functions between libs and libs (group 10, about 10 hooks).** libs calls the game's function, which calls our hook, which runs libs. Port the one in the
middle; the hook and the call list entry both go.

| Function in the middle | Size | Hook that goes |
|---|---|---|
| `scene_cull_gate` | 24 | `cull_gpu_dispatch` |
| `pass_depth_grid_late` | 32 | `pass_occlusion_grid_gather` (keep its test for unknown classes) |
| `pass_extra_depth` | 33 | `pass_half_color` |
| `pass_pre_deferred_depth` | 47 | `gbuffer_merge` |
| `fluid_view_draw` (group 6) | 79 | `pass_sky_a`, `pass_sky_b` |
| `pass_depth_copy_gate` | 96 | `depth_buffer_set_depth` |
| `pass_gbuffer_vfx` with `f_8360d2d0` | 153 + 43 | `soft_edge_depth` |
| `pass_pre_deferred_xlu`, and the occlusion grid item (128) | 256 | `pass_xlu_zprepass` |
| `linear_depth_steps` | 389 | `pass_nld_levels`, `pass_nld_level` |
| `color_copy_` texture part, first, middle | 410 | with `pass_fog_half_depth` (834): `pass_key` |
| `post_pass_at`, `pass_gbuffer_blend`, `pass_before_xlu`, `pass_silhouette`, and `pass_gbuffer_vfx` above | 295 | most callers of `pass_jobs` |

**4. Layers.** `layer_3d_draw_method` (52 instructions) and `layer_3d_delegate_invoke` (68) are the only live callers of the seven step hooks. Hook these two; libs has both
(`DrawLayer3D`, `LayerItem::Draw`): **7 hooks become 2**. No game memory is read. `layer_list_record_post`, `layer_item_step` and the layer job have callers only in the two job loops.
`job_scheduler` skips them already; `job_scheduler_virtual` has a "does it run?" note. If it never runs, 2 more hooks go.

**5. Anti-aliasing.** Hook `ndsr_layer_draw` (63) in place of `pass_smaa_edge` and `pass_smaa_output`. Missing: that function, `ndsr_stage_pass` (99), `ndsr_stage_pass_scaled` (13) and
`f_83518b00` (140). It removes the two virtual calls `smaa_output_is_ready` and `smaa_output_draw` if libs also knows the function object (assumed, not traced).

**6. View block update.** One function of the engine exists 7 times in the game, because the compiler copied it: `f_80074b60` (912), `dynres_ratio_listener` (800), `dynres_update` (940),
`dynres_a` (1,255), `lyr_hook_30_gpu_timing` (1,049), `dynres_state_forward` (1,048), and parts of it in `f_831f25a0` (386) and `env_blocks_view_bind` (334). **13 hooks and 38 memory reads** become
one libs function and up to 8 hooks.
- Missing: about 4,400 instructions in 18 functions below it, the largest `f_8002b300` (1,026), `f_80356530` (714) and `f_80357ec0` (595), plus the function's own body.
- Which copies run was not measured. That is the first step: if one or two run, this is the best step after 5.
- Why not higher: the callers (`draw_queues_build` and game listeners) build the cull queues. That is section H.

**7. Environment update.** Hook `scene_env_procedural_update` (5,131): 6 of the 7 hooks go, and the blocks branch's lights, fluid and water hooks with them. libs already has a port of it in
`gsys_Env.cpp` (its comparison test does not pass at this commit, so start there). Missing below it: `light_local_shadow_update` (2,691), `sun_shadow_split_update` (680), height map parameters
(778) and small ones. It has 62 virtual calls into game parameter objects: those stay.

**8. Resolution.** `scene_update` calls `resolution_update` and `resolution_restart`, so these two go with the off switch (`base_resolution` has one more caller, `display_resolution_update`).
`scene_update` and `display_update` stay: they are called from the game's update, and read the most game memory of all hooks (10 and 9 reads). Named structs would help there, not a higher hook.

**9. Two table hooks that lead back:** `lens_flare_draw` and the layers' pre-draw. Both go with a direct call ([draw-virtuals.md](draw-virtuals.md), ranks 4 and 6).

## Where a higher hook is not possible now

| Hooks | Why |
|---|---|
| Drawing helpers (62) | The 50 most used have **1,078 live callers** in the game. 57 of those are called by libs itself; they are the order to port. Most others are optional filters, debug draws or set-ups. Each needs its leftover callers first |
| `pass_draw_inline` | `pass_local_shadow` (5,961) has its own copies of 14 hooks' work. libs has the pass; making it known is the way |
| Textures and samplers (about 20 of the helpers) | The level of the texture registry. Higher is every user of a texture |
| 2D interface | Its callers are the game's layout and text update, which no port covers. `ui_glyphs_*` could become one at `ui_text_glyphs_rebuild` (524 instructions, 34 functions called): not worth it |
| Readings of GPU results | The game logic waits for the answers. The hook is at the answer already |
| Memory pools, buffers | The lowest level on purpose |
| `material_bind`, `env_block_write` | Copies of the shape draw outside `render_job_record` still call them |

## What the unmerged branches add

| Branch | Hooks it adds | Higher? |
|---|---|---|
| Plant draws (`wt/foliage`) | 1: the function object of the plants' shapes (0x82c015e0) | libs' job recorder could know this function object, then it goes |
| Effect set-ups | merged already: `vfx_set_init`, `vfx_set_init_pending`, `vfx_set_write` | `vfx_calc_a` and `vfx_calc_b` (155 and 276) call the first two; with section G |
| Section A (`frame_submit.c`, `agent-views`) | 5: end of a list, of a compute list, the builder, the lists' submit, the waiting | It takes over what the job loop and passes call below; higher is the job loop |
| Terrain (`wt/terrain`) | none committed, and none in its working copy yet | – |
| Lights, water and fluid blocks (`wt/blocks`) | 7, two of them callbacks and pushes | most go with step 7 |

## Not determined

- Which of the live callers really run. A count per caller in one run would settle steps 1, 4 and 6.
- Calls by code addresses that are computed, not stored or taken in one step.
- The instructions "missing" are the called functions' own sizes; what those call was not added.
