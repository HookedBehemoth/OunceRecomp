# The frame spine: where translated code takes over

**Never call a virtual function of a game object the C++ way.** Its table holds game code, which takes other arguments:
the call corrupts memory. Declare it a `GUEST_VIRTUAL` member of the class's `GUEST_CLASS` (a code pointer: a
`GUEST_CODE` declaration; [the typed boundary](../../boundary.md), which bans the untyped calls). libs code that also
runs on our own objects asks `engine::IsEngineObject` first.

Only NVN stays ours. From the hand-over to the draw threads down to the NVN calls, the engine's code is translated.
This page says where that starts, what crosses it, and how translated code calls NVN and the game.

Marks: **read** = read in the code at the address given. **guess** = not checked.

## The hand-over point

Draw work is handed over through arrays and shared counters. Any of the six threads takes the next item.

| What | Where | Mark |
|---|---|---|
| Threads | the main thread and five ModuleSystem workers, in stage C of `module_calc` | from [frame-loop](../../direct/frame-loop.md) |
| Code | `job_scheduler` 0x8007fe60; `job_scheduler_virtual` 0x80083960 and `job_scheduler_sibling` 0x80083580 are copies | read: they call the same recorders |
| Render jobs | node bits 9 (sort) and 0xa (record): `render_job_record` at 0x80081548 | read: the bit tests, 0x800809c4 and 0x800809cc |
| Layers | node bit 0xf, tested at 0x800809d8. A thread adds 1 to graph +0x4e0 and takes that entry of the array graph +0x500 (count +0x4f8), 0x800817bc..0x800817d4 | read |
| What an entry runs | kind w[+0x10]: 0 `layer_list_record_post`, 1 `layer_gpu_cull_graphics`, 3 `layer_list_begin_unused` (0x800817f0..0x80081844) | read |
| Order | calc jobs, join, render jobs, join, layers, join | from frame-loop |

The layers' array is filled at bit 1 of the same node, by `layer_jobs_build` 0x80072960 (read). A layer's list is added
to the display's array +0x830 (count +0x828) only when the layer's h[+0x88] bit 10 is set (0x8006d9d4..0x8006d9f8). The
main thread calls the lists later, in the draw phase.

Layer jobs: kind 0 is `Layer::Record`, kind 1 `Layer::RecordProfiledSteps` (`layer_gpu_cull_graphics`), kind 2
`LayerDisplay::RecordBeginEnd` (`job_scheduler_sibling` with `pass_ui_layer_clear`). Kind 3 is
`Layer::RecordSkippedSteps` (f_8007b520, whose label `layer_list_begin_unused` is wrong: it records the camera step).
The game's bit 0xd runs a third list of these jobs, about 5 a frame: `job_scheduler_sibling` is patched for it.

Game logic of the next frame may start before the lists are submitted (stage A of the next frame runs on, frame-loop
step 5); which objects it touches is not known (guess).

## The threads' common entry: bits 9, 0xa and 0xf of a node

`job_scheduler` 0x8007fe60 gets a node and reads its word w[node+0x10] into w23 (0x80080868). It tests the bits one
after another. Bits 9, 0xa and 0xf follow each other directly (0x800809c4, 0x800809cc, 0x800809d8; read).

| Bit | What | In libs |
|---|---|---|
| 9 | Sorts each pipeline's job pointers, the highest cost first | `SortRenderJobs` |
| 0xa | Takes render jobs (L+0x3c84) until none is left | `RecordRenderJobs` |
| 0xf | Takes layers from two lists until both are empty | `LayerJobs::Run` |

- **The cut:** the patch at 0x80080868 takes the three bits out of w23. The patch at 0x800809d4 calls
  `gsys::RecordFrame` with them (`gsys_FrameRecording.h`). The game does the rest of the node, before and after.
- **What crosses:** the three bits, kept in a thread-local between the two patches. Everything else is reached from two
  globals: 0x84ea2780 (the pipelines) and 0x84ea2de0 (its +0xd0: the layer lists).
- **Bit 31 stands in** for the bits taken out: the game skips a node whose word is empty. Nothing tests bit 31 (read).
- Joins between the phases are the node graph's: the game does them.
- The game sorts the pointers but takes jobs from the entries' own array (0x80081428, 0x80081524), so the sort does not
  set the order (read).

`job_scheduler_sibling` 0x80083580 is a layer job's own run; `job_scheduler` has a copy of it inlined (0x800817e8).
`job_scheduler_virtual` 0x80083960 is a node's own run, inlined too (0x80080850). It was never called in the Deku Tree
and Hyrule Field; its inlined copy runs. A patch logs it if it ever runs. Over a run each of the six threads gets nearly
every bit of 0x3ffff.

### The node's other bits

They stay the game's. `job_scheduler` runs the node by the bits of its type word; R is the scene list `[g_84ea2780]`.

| Bit | Work | Read by game logic |
|---|---|---|
| 0 | GPU timing: `f_8007a490`, `f_8007d0d0`, `f_8007a8f0` (timestamps); `f_8007a490` also adds the system model to a walk list | none found: the timings feed dynamic resolution |
| 1 | `f_80672260`: the display, HDR and scale settings, then `layer_display_update` 0x806731c0 (each display's layer array), then `layer_jobs_build` | no |
| 2 | `f_80764040`, `f_80763da0`: system ticks and `f_8007f690` | U |
| 3 | `job_calc_runner` 0x800998a0: the pose apply and the skeleton world pass (`group_calc_job`), the CPU cull, the depth grid read, dynamic resolution state | **yes**: bone world matrices ([answers](answers.md#model-queries)) |
| 5 | `f_800738e0` → `f_80074b60`: the readers of the exposure, light visibility and timing results | no |
| 6 | `f_8007e200`: the projection shadow items, block flushes | none found |
| 8 | `job_phase_per_list` 0x800766e0 per L: `ubo_view_small_block_write`, `view_slots_shadow_bind`, `dynres_ratio_listener` and eleven more | none found |
| 0xb | the camera block's clocks, then `f_8007b2d0` per view | none found |
| 0xc | `dynres_update` per L: the 3D scale | none found |
| 0xd | the third list of layer jobs (above) | U |
| 0xe | `f_80272be0`: `dta_free`, `desc_register_view`, one indirect call | no |

A layer is recorded only when (h`[layer+0x88]` & 3) == 3, with bit 4 clear and h`[layer+0x884]` bit 0 clear
(`layer_display_update`, 0x80673740..0x806737d0). The game creates the 3D layers disabled and enables them later
(`layer_enable_set` 0x811945c0); `layer_suspend_apply` 0x80528d80 disables and enables layers by a mask
(`layer_suspend_mask_collect` 0x83b70320: owners with the hash 0x62a726db, U what it selects).

## How translated code calls NVN and the game

- A `PATCH_FUNC` in `games/oot/patches/frame_spine*.c` runs the translated function in place of the game's, on the
  game's own objects and threads. Addresses are the same on both sides, so nothing is copied. The entries it calls are
  in `hrhost/hr_host.h` (`hrhost/spine*.cpp`).
- **Commands:** libs calls the renderer (`libs/include/vk/gpu_cmd_api.h`, from `libs/src/gfx/gfx_CommandBuffer.cpp`).
- **NVN, for all else** (objects, memory, submission): `libs/include/nvn/nvn_ProcList.h`, one line per entry (`NVN_FLOAT_PROC_LIST` for those with floats, `NVN_FLOAT_RESULT_PROC_LIST` for a float result). Each
  entry fills a register block and calls the renderer's function (`hr_nvn_*` in `frame_spine.c`). No game code is in
  between.
- **The game:** what libs still needs from the game, `GUEST_CALL` declarations whose bodies the build writes
  ([the typed boundary](../../boundary.md); the list is the build's `work/oot/boundary.tsv`). One more
  is in `libs/include/engine/engine_CallList.h` (`hr_engine_proc_link_use` in `frame_spine.c`, with a `GUEST_FN`: its
  result comes back through `x8`, a class a `GUEST_CALL` cannot return).
- **Start check:** when g_84ca2dd8 is not 0, the game writes NVN command memory itself, which libs does not do: the game
  stops (`frame_spine_init`).
- The game's flag at command buffer +0x10 is not written: the renderer does not read it (`libs/include/vk/rx_nvn.h`).
- The wide-screen save picture: `SetViewport` asks the game's executable (`adjust_viewport`, `oot_probes.c`), as its
  own At row does not run.

The drawing helpers are `agl::record` (`libs/src/agl/agl_DrawRecord.cpp`), patched in
`games/oot/patches/frame_spine_draw.c`. Model draws: `gsys_RenderJob.h` is the render job and the pass drawn at once;
libs' declarations replace the game's functions. The material bind is `gsys_MaterialBind.h`; the game's
own callers of `draw_material_bind` get it too.

## Patches inside replaced functions

A patch inside a function that libs replaces does not run. `frame_spine.c` names each at start: `s_replaced` lists the
replaced functions (add a line for a newly replaced one), `s_called_by_hand` the patches whose work libs does itself.
`tools/re/lost_patches.py` finds them over the patch addresses, the function ranges and the call graph.

## Calls back into the game

`libs/src/guest/guest_CallCounts.cpp` counts them over presents 600 to 800 and logs them once a run (`frame spine: call back: ...`).
The codes of the virtual calls are host addresses: the game's program has the symbols, less `hos_image_mem` of the
log's `boot: image` line. The count sees only calls that start in translated code; what the game's scheduler runs on its
own is not in it. A function that our code called through the game counts as inside.

## Uniform writes after the hand-over: who does each

Each must run exactly once: by us or by the game, never both and never neither.

| Write | Where | Who | Once? |
|---|---|---|---|
| Camera block m3 (clock phases) and m15 | `job_scheduler` 0x80082c60, bit 0xb | the game | yes: one thread claims it per view. libs' `RenderPipeline::WriteViewClocks` must not be called as well |
| The last step of bit 0xb, `f_8007b2d0` | 0x80082c58 | the game | yes, same claim |
| The rest of the camera blocks, `ubo_view_camera_write` 0x806dc520 | step 1; its only caller is `layer_step_kind1` | libs (`WriteCameras`) | yes: the game's caller is replaced |
| Environment block, `ubo_env_block_write` 0x808a3050 | the first bind of a frame, in 14 functions | libs (`RmViewRecord::WriteEnvBlock`): called by libs' own bind, and by a patch for the game's callers | once a frame for each block: the first bind claims it, for libs and the game alike |
| `ubo_ring_16mb` 0x802a8fc0 | each use gets its own piece of the ring | libs (patched) | once per use |
| `ubo_view_pool_write` 0x80354ac0, `ubo_view_small_block_write` 0x80075d40 | calc part | libs (`frame_spine_blocks.c`) | yes |
