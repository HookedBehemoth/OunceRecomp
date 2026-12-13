# The game's frame loop

This page describes how one frame of the game runs on the CPU: which threads do what, where the render jobs and layer
lists are recorded, and how the frame reaches the GPU, with what of it is libs' and what is still the game's. Read it
before you profile frame time, place a patch or timing mark in the frame, or port a piece of the loop. For the path from
process start to the first frame, see [boot to the main loop](boot-to-main-loop.md).

The function names below are labels from `games/oot/labels.txt`; search that file for a label to find its address.
Sizes are in instructions. The frame object is `agl::DisplayFrame` (`libs/include/agl/agl_DisplayFrame.h`, the class
of `vt_display_frame`: sead's game framework); the window's framework (`vt_window_framework`) has the same entries for
every slot below but +0xe0 and +0x128.

## The threads that do the frame's work

Steady play has about 84 guest threads, but the frame's work runs on a few of them:

| Thread | Work |
|---|---|
| `sead::MainThread` | the frame loop; runs a share of every job stage; records the gate primary |
| `ModuleSystemWorker1`-`5` | job stages: calc jobs, render jobs, layer lists |
| `BaseProcExecutor0`-`5` | game logic: actor calcs, physics and cloth tasks |
| `NavMeshDepWorker2`, `NavMeshCAStepDepWorker1` | navigation |
| `Presentation Thread` | submits the frame and presents |

The other threads (resource loading, audio, decompression, UI text) sleep in their message queues most of the frame.

## One frame on the main thread

The main loop calls the frame's procFrame (its virtual +0xe0) forever. A frame is, in order:

| Step | Function | Size | Owner |
|---|---|---|---|
| the loop | `frame_main_loop`: `for (;;)` vt +0xe0 | 10 | libs `sead::GameFramework::RunLoop` |
| procFrame | `frame_global_step` (vt +0xe0): the display's refresh rate and VRR (nn::vi), the rate update (vt +0x128), the global step (60 / the game's rate, +0x2c8: `g_84d61fc8`; the freeze's and the frame seconds' step from the host, `engine::GlobalStep`: `oot_probes.c` `hos_oot_frame_step`), the system's messages, then the body | 40 | libs `agl::DisplayFrame::RunFrame` |
| the rate update | `f_804fbd60` (vt +0x128): `frame_rate_controller` under VRR, else `f_83b6ef60` (the fixed-rate controller); `frame_variable_refresh` | 15, 210, 128, 89 | game |
| the system's messages | `frame_app_messages`: nn::oe's notifications (focus, operation and performance mode, graphics scale) | 111 | game |
| the body | `frame_body` (procFrame_ of sead's GameFrameworkNx): the HDR state (nn::vi), then the steps below, the frame's ticks, the suspend request (+0x24e, +0x24f). Its frame-end tick is the host's (`engine::FrameEndTick`: `frame_sleep.c` `hos_oot_frame_end_tick`) | 145 | libs `agl::DisplayFrame::RunFrameBody` |
| the task manager | `frame_task_mgr_pre`: the TaskMgr's pre method tree, its destroy and create requests | 68 | game |
| **calc** | `frame_proc_calc` (vt +0xf0, thunk `f_83b6eb40`): the task manager's next tasks (`sead_task_mgr_prepare_next`, `sead_task_mgr_create_next`), the root task's calc method tree | 58 | game |
| reset | `frame_proc_reset` (vt +0x70): the reset requests | 34 | game |
| **wait and acquire** | `frame_wait_present_acquire` (vt +0x120): wait for the previous present, acquire the window texture. The host's display pacing acts here (`pacing=off`, `pacing=settled`) | | libs `DisplayFrame::WaitPresentAcquire` |
| **draw** | `frame_proc_draw` (vt +0xe8, thunk `f_83b6eb30`): record the gate primary: the GPU wait on the gate event, the queue heads, the draw method tree (one `CallCommands` of the nine layer lists recorded in stage C), the final composite to the window texture; then message 1 to the Presentation Thread | | libs `DisplayFrame::ProcDraw` |
| **frame end** | `frame_end_wait_and_gate` (vt +0x110, thunk `f_8042cd10`): the frame-end callback, the previous frame's fence and the window or vsync, then the CPU gate signal (`nvnEventSignal(value 1)`) | | libs `DisplayFrame::EndWaitAndGate` |
| the frame-end callback | `frame_end_callback` (the frame's +0x188, with 0 and 1): with 1, `frame_end_stage_kick`: the ModuleSystem's frame-end stage (the next frame's game logic, which runs on into the next frame) | 51, 53 | game, called by libs |

The calc method tree's centre is the ModuleSystem's `module_calc` (621), which runs the module job graph's stages on the
main thread and the five workers (`job_graph_build` 196, `job_graph_run_and_join` 129, `job_scheduler`), and joins
each:

- a stage left running (its flag +0xd38 bit 2) is joined first; then the game clock (+0xd58), the frame-time object
  (`frame_seconds_from_ratio` 283) and the controllers' and listeners' step;
- **Stage A**, game logic on the BaseProc executors.
- **Stage B**, short; its content is not identified.
- **Stage C**: the calc jobs (culling: `job_calc_runner`), then the **render jobs** (`render_job_record`, about 17
  rounds of six), a second BaseProc step, then the **layer lists**, including the 3D pipeline. The node's bits 9, 0xa
  and 0xf are libs' (`gsys::RecordFrame`, [the frame spine](../graphics/seam/frame-spine.md)); the graph, its joins
  and the other bits are the game's.

Its divide of the frame's step has the frame seconds' and the freeze's patch (`oot_probes.c` `hos_oot_frame_step_probe`).

So **render jobs and layer lists are recorded in the calc phase**, not the draw phase. The draw phase only records the
gate primary and calls the lists.

## The Presentation Thread

A `sead::DelegateThread` made in `sead_framework_graphics_init` (the frame's +0x1b8), started by `thread_sead_entry`
(35). Its loop is sead's for every thread: `thread_sead_loop_a` (30) around `thread_sead_loop_b` (26), which takes
each message (`sead_message_queue_receive`) until the quit message and hands it to the thread's calc (vt +0x70); that
calls the delegate (`f_800ae110`, 13), whose member function `f_800ae150` (3) calls the frame's SubmitFrame (vt +0xf8,
thunk `f_805902b0`): `frame_present_submit`, libs' `DisplayFrame::SubmitPresent`. It waits on the GPU for the window,
submits the async-compute lists, the queue heads and the gate primary, places a fence, then polls the gate event in 1
ms sleeps until the main thread's signal; then it presents (`frame_queue_present`, libs' `DisplayFrame::Present`) and
signals the present-done event that step "wait and acquire" of the next frame waits for.

Without the thread (+0x228 clear) the draw step submits the frame itself (`SubmitFrame`, the same function).

In the back end, everything is recorded by then; see [the back end's architecture](architecture.md#submission).

## The waits between them

| Wait | Where | Who |
|---|---|---|
| the previous present done (present-done event) | `WaitPresentAcquire` on the main thread, signalled by `SubmitPresent` | libs |
| the window texture (acquire sync) | `SubmitPresent` on the GPU queue; `EndWaitAndGate` on the CPU | libs |
| the previous frame's fence, or vsync | `EndWaitAndGate` | libs |
| the gate event (value 1) | `SubmitPresent` polls it; `EndWaitAndGate` signals it; the gate primary waits for it on the GPU | libs |
| message 1 (submit) | `ProcDraw` sends it, the Presentation Thread's loop takes it | libs sends; the loop is the game's (sead's) |
| the job stages' joins | `job_graph_run_and_join` (light events per node) | game |
| the test-only frozen frame (DEVIATION(world-freeze)) | `WaitFrameDone` at the end of `EndWaitAndGate` | libs |

## Inside stage C

Stage C's task graph is a chain of six-wide phases, one node per thread, each joined before the next opens:

```
calc jobs -> join -> render-job loops (x6) -> join -> layer lists (x6) -> join
```

The layer phase opens only when every render-job loop has ended. It must: the layers change view state the jobs read; see
[render jobs](jobs.md#the-layers-wait-for-the-jobs). One layer, the 3D layer, is much longer than the others and records
alone at the end of the stage.

**The calc jobs** run one function on all six threads. The occlusion grid is built by one thread while the other five
poll with 20 µs sleeps; the shape culling then spreads over all six.

## Inside stage A

Stage A's critical path is the player's calc: one actor update that runs alone for about 1.6 ms in the market while the
other executors wait, because the physics phase and the later actors depend on it. Havok's physics and cloth run as
tasks on the BaseProc executors; see [Havok](havok.md).

## Where to place a mark or a patch

| Phase | Boundary |
|---|---|
| a frame | entry of `frame_global_step` |
| the frame's CPU work ends | the gate signal at the end of `DisplayFrame::EndWaitAndGate` |
| a job stage | entry and return of `job_graph_run_and_join` on the main thread |
| one render job | `render_job_record` (replaced by `games/oot/patches/eng_jobs.c`, which runs libs' recorder) |
| present wait and acquire | `DisplayFrame::WaitPresentAcquire` |
| present | `DisplayFrame::SubmitPresent` on the Presentation Thread |
