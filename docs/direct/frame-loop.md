# The game's frame loop

Labels are in `games/oot/labels.txt`; the frame object is `agl::DisplayFrame`
(`libs/include/agl/agl_DisplayFrame.h`).

| Thread | Work |
|---|---|
| `sead::MainThread` | the frame loop, a share of every job stage, the gate primary |
| `ModuleSystemWorker1`-`5` | calc jobs, render jobs, layer lists |
| `BaseProcExecutor0`-`5` | game logic: actors, physics, cloth |
| `Presentation Thread` | submits the frame and presents |

## One frame on the main thread

| Step | What | Whose |
|---|---|---|
| `agl::DisplayFrame::RunFrame` | refresh rate, the global step, system messages, then the body | libs `RunFrame`; the rate update (vt +0x128) and `agl::HandleAppMessages` are the game's |
| calc: `agl::DisplayFrame::ProcCalc` | the task manager's tasks and the root task's calc tree; its centre is `game::GameModule::Calc` | game |
| `WaitPresentAcquire` | waits for the previous present, acquires the window texture; the host's pacing acts here | libs |
| draw: `ProcDraw` | records the gate primary, calls the layer lists, composes; sends the frame to the Presentation Thread | libs |
| `EndWaitAndGate` | the frame-end callback, the previous frame's fence, the window or vsync, then the gate's signal | libs; the callback (`frame_end_stage_kick`) is the game's |

`game::GameModule::Calc` runs the module's job graphs on the main thread and the workers and joins each stage
(`job_graph_run_and_join`), all the game's:

- **Stage A:** game logic. The frame-end callback starts it, and it runs on into the next frame. The player's calc runs
  alone while the others wait.
- **Stage C:** calc jobs, join, render jobs, join, layer lists, join. Three bits of its nodes are libs'
  ([the frame spine](../graphics/seam/frame-spine.md)). The layers must not start before the jobs end
  ([render jobs](jobs.md#the-layers-wait-for-the-jobs)).

So **render jobs and layer lists are recorded in the calc phase**, not in the draw phase.

## The Presentation Thread

`DisplayFrame::SubmitPresent`: it submits the compute lists, the queue heads and the gate primary, places a fence, polls
until the main thread's gate signal, then presents and signals the event that the next `WaitPresentAcquire` waits for. The
thread's loop is sead's, the game's.

## Where to place a mark or a patch

| Phase | Boundary |
|---|---|
| a frame | entry of `agl::DisplayFrame::RunFrame` |
| the frame's CPU work ends | the gate's signal at the end of `EndWaitAndGate` |
| a job stage | entry and return of `job_graph_run_and_join` on the main thread |
| one render job | `gsys::RecordRenderJob` |
| present | `SubmitPresent` |
