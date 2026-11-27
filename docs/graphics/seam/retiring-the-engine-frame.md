# Retiring the engine's frame

This page lists what the scheduler's graphics node does each frame, which of it game logic reads, and the switches
that stop it. The pass order itself is in [frame-passes](../frame-passes.md). Marks are in the
[seam overview](README.md#conventions).

R is the scene list `[g_84ea2780]` (the slot `g_84ca9cc0` holds that variable's address): R+0x30 is the count, R+0x38
the scenes L. The bits are the graphics node's type word; `job_scheduler` 0x8007fe60 runs the node by them.

## The node's work and what depends on it

| Bit | Work | Side effects game logic reads | Mark |
|---|---|---|---|
| 0 | GPU timing: `f_8007a490`, `f_8007d0d0`, `f_8007a8f0` (timestamps); `f_8007a490` also adds the system model to a walk list | none found: the timings feed dynamic resolution | C for the calls; I for "none" |
| 1 | `f_80672260`: the display, HDR and scale settings, then `layer_display_update` 0x806731c0 (+0x228), which rebuilds each display's layer array. Then `layer_jobs_build` 0x80072960, which takes the layer jobs from that array | none: renderer state. This is where the layer enable takes effect (below) | C |
| 2 | `f_80764040`, `f_80763da0`: system ticks and `f_8007f690` | not audited | U |
| 3 | `job_calc_runner` 0x800998a0: see the next table | **bone world matrices** | C |
| 5 | `f_800738e0` → `f_80074b60` (+0xe60), which calls the readers of the exposure, light visibility and timing results | render state only | C for the calls |
| 6 | `f_8007e200`: the projection shadow items, block flushes | none found | I |
| 8 | `job_phase_per_list` 0x800766e0 per L: `ubo_view_small_block_write`, `view_slots_shadow_bind`, `dynres_ratio_listener` and eleven more | none found: block writes | C for the callees; I for "none" (not every callee audited) |
| 9, 10 | sorts the job entries; records the render jobs (`render_job_record` 0x80084de0) | none: command memory | C |
| 0xb | `f_8007b2d0` per view: `f_8007b3c0`, `f_83572590` (beside the debug reader `f_83572370`) | none found | I |
| 0xc | `dynres_update` per L: the 3D scale | none found | I |
| 0xd | `job_scheduler_sibling` | not audited | U |
| 0xe | `f_80272be0`: `dta_free`, `desc_register_view`, one indirect call | none: target and descriptor bookkeeping | C for the callees |
| 0xf | the layer phase: every layer's lists, the UI layers' too | the step functions' state ([below](#state-the-pass-functions-advance)); the camera block's previous-frame copy | C |

`job_calc_runner`'s work (C for the calls):

| Work | Function | Game logic depends on it |
|---|---|---|
| The pose apply and the skeleton world pass | `group_calc_job` 0x835afcb0 (two sites) → `group_anim_apply_job` 0x802c6a30 → the world pass `f_815001c0` | **yes.** Game code reads bone world matrices through ModelUnit vfunc +0x78 and 17 inlined copies ([What hr must answer](answers.md#model-queries)), and `model_unit_calculator_calc` calls game delegates during this pass |
| The material, texture-pattern and visibility animation | ModelUnit +0x2a0, inlined in `cull_cpu_shapes` (0x8009bc34) | no: engine-internal ([Models](models.md#where-a-pose-crosses-the-seam)) |
| The CPU cull, shape lists, block writes | `cull_cpu_shapes`, `cull_population_worker`, `cull_view_setup`, `scene_population_sort` | none found: the walk lists are game-to-engine requests |
| The depth grid read | `report_reader_a` (+0x4e0), `depth_grid_frame_begin` | the vfx occlusion test only |
| Dynamic resolution state | `dynres_a` (+0x80) | none found (I) |

**Results game logic reads that come from elsewhere.** These do not run under the node's bits, but they read GPU
results that the engine's frame produces. Each needs a producer once the frame stops; if its GPU writer stops, its
reader gets stale or zero data. See [What hr must answer](answers.md).

- the grass cut and the gather lists: read in `cull_frame_begin` (caller U);
- the occlusion query nodes: `occl_query_job` is a job of the logic graph (vtable entry 0x84aaae18);
- the depth picks: `f_80706470` has no direct caller;
- the save picture.

## How to stop the work

| Switch | What it stops | Assessment |
|---|---|---|
| Clear the layer's enable bit h`[layer+0x88]` bit 0 (`layer_enable_set` 0x811945c0) | all of the layer's recording, its per-frame view update and its dynres step (below) | A switch the game already uses. The world pass keeps running |
| The game's suspend: `SeqExecuteSuspend3DLayer` (exec `f_832e5250`) → `layer_suspend_mask_collect` 0x83b70320 → `layer_suspend_apply` 0x80528d80 | the same bit, for every enabled layer with hash 0x62a726db (below) | The safest form of the switch. It is not keyed on a scene |
| Mask the node's type word | the scheduler branches on w23 (from w28 at 0x80080028) and w21 = `[[x27+0xd0]+8]` (0x80080978): clearing bits 5 to 0xf skips each phase | One patch at the load. Bit 3 must keep its world pass |
| Replace the eight step functions and `render_job_record` | all 3D recording (below) | It leaves the calc bits and the UI intact |

**The replacement set (C for the arguments).** These eight functions hold all of the game's 3D pass and draw
recording: `layer_step_kind0` 0x8006fe10, `layer_step_kind1` 0x806dc280, `layer_decals_static_shadow` 0x8006f9c0,
`pass_opaque_xlu` 0x80a47660, `layer_scene_layers` 0x80070350, `layer_post_effects` 0x8027e840, `layer_step_kind9`
0x802702e0 and `render_job_record` 0x80084de0. The seven step functions are dispatched by `layer_3d_draw_method`
0x83613900, whose body is inlined, so each has exactly three callers. Each takes (L, step context, view index), so a
menu's 3D view or a second scene reaches them with another L or view (which views exist in menus is U). Three things
outside the eight still record for the 3D scene:

- `job_gpu_sync` 0x8007de00, from the render-job loop (0x800815d8) and `layer_list_record_post` (0x8006dc18). In play
  it runs three times per present, through `f_8007dcb0`, from `pass_scene_pipeline` +0xea8 and +0x18e8 and
  `pass_vrs_bilateral` +0x328 (C-run).
- `pass_pause_texture` 0x8006ec60, the pause background ([Presenting](presenting.md#what-the-ui-reads-of-the-3d-picture)).
- `shape_list_build_instance` 0x806002e0, which records the precompiled per-instance lists in the calc job. Nothing
  calls those lists once the render jobs are gone (I).

**What a disabled layer stops (C unless marked).**

- **Its recording.** `layer_display_update` 0x806731c0 empties each display's layer array (display+0x7d8 = 0,
  0x8067327c). It appends a layer only when (h`[layer+0x88]` & 3) == 3, with bit 4 clear and h`[layer+0x884]` bit 0
  clear (0x80673740..0x806737d0). `layer_jobs_collect` 0x80072f80 makes the kind 0 and kind 1 jobs from that array
  only, and `layer_jobs_build` 0x80072960 copies them into the scheduler's layer phase (graph +0x500). So a disabled
  layer runs no `layer_list_record_post` and no step function. Its list is also not called, because the display's
  call array (+0x828) is filled by `layer_list_record_post`.
- **Its per-frame calc.** The layer's vfunc +0x38 is called only for an appended layer. For the 3D layer that is
  `f_80674820`: the viewport, and `f_80674b40` → `view_render_size_update` for its scene view.
- **Its dynres step.** `dynres_update` tests both bits (0x8007c580).
- **What keeps running.** `job_calc_runner` walks the scenes in its mask `[a2+0x200]` and calls `group_calc_job` for
  every walk-list group with g+0x241 bit 2 (0x8009a7a4..0x8009a84c, 0x8009ac74..0x8009acb0). No layer flag is read on
  that path, so the pose apply and the world pass go on. Who writes `[a2+0x200]` is U. Whether the scene's render
  jobs (bits 8 to 10) still run is U.
- **The game's own use.** `layer_3d_create_named` creates the 3D layers disabled (`layer_enable_set`(layer, 0)); the
  game enables them later. `layer_suspend_apply` 0x80528d80 (vtable slot 0x84c844d8, caller U) reads the request word
  +0x118:
  - bit 0: `layer_enable_set`(layer, 0) for every layer in the mask +0x110;
  - bit 1: `layer_enable_set`(layer, 1) for the same layers (set by `f_83b70400`, the resume);
  - bit 2: copies the mask +0x114 into b`[layer+0x8e9]` bit 3 (U what that does).

  Two functions fill the mask: `layer_suspend_mask_collect` (the enabled layers whose owners carry the hash
  0x62a726db) and `layer_suspend_by_id` 0x80e9f810 (owners holding a given id, disabled at once; its callers are
  `f_80e01af0` and `f_80e9f7a0`).

## Recommended order

1. Stop the 3D recording with the replacement set, gated on the Main scene's L so that UI_3D_0 stays on the engine.
   Or disable Main_3D_0 with `layer_enable_set`: one call, the game already does it, and the world pass keeps
   running. Before you rely on it, check what still runs for the scene: its render jobs and its view's render size.
2. Then clear bits 5, 6, 8, 9, 0xb and 0xc for the Main scene's L. Each bit's phase loops over the scene list R, so a
   per-scene mask is a patch in each phase loop, not in the type word (I).
3. Keep bit 3, or run `group_calc_job` for every group yourself: it is the only work in the node that game logic
   reads back.
4. Keep bit 0xf for the UI layers.

## State the pass functions advance

The step functions are not pure recorders. They also advance CPU state that later frames read; a replacement must own
each item.

| State | Where | Mark |
|---|---|---|
| The camera block's bytes, the previous-frame copy | `ubo_view_camera_write` 0x806dc520, from `layer_step_kind1` (0x806dc310) | C |
| The environment blocks' bytes | `ubo_env_block_write` 0x808a3050, on the first bind in a frame ([blocks-environment](../blocks-environment.md)) | C |
| The 30 system texture slots per view | `system_texture_table_write` 0x80667d20 | C |
| The water sim's timer and reset bits | `water_surface_sim_gate` 0x80067160 ([water](../water.md) "The gate") | C |
| The fluid's pending bit (+8 bit 3) | `fluid_sim_gate` 0x831f44f0 | C |
| The sky's bake request (bit 16) | `sky_bake_on_demand_gate` 0x80291850 | C |
| The env cube's face cursor (+0x1b8 = +0x1b9) | `pass_env_cube_capture` 0x80288d10 | C |
| The view flag +0x54dc bit 3 | `layer_step_kind9` (0x80270578) | C |
| A map hook with HyruleField_Adult and KakarikoVillage branches | `map_frame_hook` 0x8048d2f0 ([frame-passes](../frame-passes.md) M2) | C, effect U |
| The vfx draw lists | `vfx_draw_list_build` 0x8027ce80, from `draw_method_dispatch` | C |
| Every other store in the pass functions | | U: audit each step's subtree before you cut it |

Steps 0, 1 and 9 are audited one level deep (C unless marked):

| Step | Store | Site |
|---|---|---|
| 0 | Runs only when h`[V+0x54dc]` bit 1 is set | 0x8006fe3c |
| 0 | Sets up the view's target and viewport and frees a transient target | `f_8006ff50` (0x8006fff8, 0x80070028, `dta_free` 0x80070090) |
| 0 | `[V+0x520]`, `[V+0x528]` = the per-view render entry +0x3a00, +0x3e78, unless b`[[L+0x1b88]` + 0x278·view + 0x270] is 1 | 0x8006fecc, 0x8006fef0 |
| 0 | Copies the view's camera fields (V+0x68.., 0x1c0 bytes and more) into `[L+0x32f0]`'s per-view record, writes and flushes its block (+0x290) | `f_800700a0` 0x800700e4..0x80070334 |
| 0 | Raises hook +0x48 with stage 4; the listeners' stores are not read (U) | 0x8006ff14 |
| 1 | Runs only when h`[V+0x54dc]` bit 0 is set | 0x806dc2b4 |
| 1 | The listeners `[L+0x178]` (count L+0x170), vfunc +0x48 (U) | 0x806dc2d8 |
| 1 | `[L+0x32f0]`'s per-view record (0xf8 bytes at `[+0x90]`): flips its block's copy, reads the GPU result, stores +0xb0..+0xf4, restores the copy, updates flag byte +0 | `f_806dc370` 0x806dc3c4..0x806dc504 |
| 1 | The camera block's current copy; the view's previous-frame members | `ubo_view_camera_write` 0x806dc310 |
| 1 | Raises hook +0x88 (U) | 0x806dc328 |
| 9 | Runs only when h`[V+0x54dc]` bit 0 is set; clears bit 3 after its three optional calls | 0x8027031c, 0x80270578 |
| 9 | Raises hook +0x70 with stages 0, 1 and 2; listeners U | 0x80270338, 0x8027045c, 0x802704e0 |
| 9 | `system_texture_table_write`(V, 0x1a), then the key 0x20 job call | 0x80270660, 0x80270670 |
| 9 | Ends the view's list and the depth grid object's frame (U for their stores) | `f_80270700` (render entry +0x1c0), `f_802731c0` |

## Open questions

- Bits 2 and 0xd: what they write (`f_80764040`, `f_80763da0`, `job_scheduler_sibling`).
- What the hash 0x62a726db selects, and which owners hold it.
- Whether a disabled scene's render jobs (bits 8 to 10) and its view's render size still run.
- The writer of the calc runner's scene mask `[a2+0x200]`.
- What b`[layer+0x8e9]` bit 3 does.
- The store audit of steps 2, 4, 5 and 7.
