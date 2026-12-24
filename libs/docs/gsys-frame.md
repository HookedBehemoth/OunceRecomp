# gsys: the frame

How a frame goes from models to draw commands. In short: worker threads first decide what is visible, then sort it into
lists (*queues*), then cut each list into pieces (*jobs*) and record them. The order of the engine's passes, and the
passes nobody has rebuilt, are in [frame-passes](../../docs/graphics/frame-passes.md).

Marks are explained in the [index](README.md#marks-and-addresses).

## Types and entry points

- [gsys_RenderPipeline.h](../include/gsys/gsys_RenderPipeline.h): `RenderPipeline`, one scene (the docs call it L).
  `RenderPipelineManager` holds all of them. `RmViewRecord` is one view.
- [gsys_RenderQueue.h](../include/gsys/gsys_RenderQueue.h): a list of shapes to draw in one kind of pass.
- [gsys_RenderPassKey.h](../include/gsys/gsys_RenderPassKey.h): what a pass draws, where, and its name.
  `RenderPipeline::InitPass` fills the key of each pass. The pass names and numbers are there.
- [gsys_JobRecord.h](../include/gsys/gsys_JobRecord.h): one render job: which shapes, which loop, and the blend and
  depth state of each draw (`BindStateClassPlain` in the source file).
- [gsys_PassKeyDraw.h](../include/gsys/gsys_PassKeyDraw.h): draws a pass right now, without jobs.
- [gsys_View.h](../include/gsys/gsys_View.h): the camera block of a view, the clocks, the shadow focus.
- [gsys_ViewCreate.h](../include/gsys/gsys_ViewCreate.h), [gsys_NamedCamera.h](../include/gsys/gsys_NamedCamera.h): how
  views are made; finding a camera by name.
- [gsys_DynamicResolution.h](../include/gsys/gsys_DynamicResolution.h): the resolution of a frame.
- [gsys_FrameTimer.h](../include/gsys/gsys_FrameTimer.h): the time step of a thread.

## What runs in a frame

All worker threads run the same two functions together. Each thread takes the next open piece of work.

1. `RenderPipelineManager::RunCalcJobs`: starts the frame and the views, sorts the model groups, culls the models.
   Visible shapes go into the queues.
2. `RenderPipelineManager::BuildDrawQueues`: gathers the queues, sorts them, and runs the phases of each view.
3. `RenderPipeline::RunViewPhases`: eleven steps per view: small blocks, shadow, pass keys, effects. The engine's own
   listeners run after them.
4. `RenderPipeline::CutQueueJobs` cuts each queue into jobs. `NextJob` hands them out.
5. A job runs `SetupJobContext`, picks a loop with `ComputeJobMask`, and records its draws.

## Facts the code does not show

- **Camera block.** `ubo_model_scene_view_write` 0x80364ee0 switches to the next copy and writes the defaults of m14,
  m16, m19 and m21. `ubo_view_camera_write` 0x806dc520 writes the rest, and m4 is last frame's m0 (this frame's on a
  camera cut). Nobody has checked m4 in a capture yet: the camera stood still in all of them.
- **The clocks** (m3) count the same time with the periods 600, 3600, 216000 and 120 seconds. They start at 0 with
  period 120. `f_80dd9190` sets the first three periods; no direct caller of it was found.
- **When the copy is complete.** The game may finish a camera block after the draw list that uses it starts to replay. A
  capture taken at the replay then shows the copy from two frames ago. See
  [blocks-camera](../../docs/graphics/blocks-camera.md).
- **The blend and depth state** of a model draw is not stored at load. A job makes it per draw from the shape's state
  class, the pass word and the pass byte. A material's own depth state is used only for render mode 5 (custom); its own
  blend functions only for modes 2 and 5. A material's state class (`MaterialSetEntry::stateClass`) is its
  resource's `flags158`, copied when the unit is made (`ModelUnit::SetupMaterialOwn`).
- **Depth bias per pass** is in [gsys: shadows](gsys-shadows.md) and its other page.
- **The scene's phases.** `ColorCopyPass::DrawScenePhase` answers the scene's phase event: a view's runs the
  passes of `pass_scene_pipeline` (`DrawPhase`), the second kind's (the menus' scene) only its local shadows, the
  fog's half depth and reduce prepass, and the surfaces' default texture (`DrawSecondPhase`). `pass_copy_color_buffer`
  is libs' (`ColorCopyPass::Handle`), its debug capture (the warps) too (`DrawCapture`).
- **GPU times.** `gpu_times_update` keeps, for the two last frames, the GPU's microseconds and their share of a 60 fps
  frame, and a ring of samples. `ResolutionControl` reads the share (`times[0]`); the game's dynamic resolution update
  `f_807f6960` reads it too. The renderer writes the time stamps (`vk_query.cpp`): the game sees the host GPU's time
  for the work a console's GPU would report.
- **Colour reduction** (NVN's ColorReduction procs) is not in the renderer: the camera alpha items stop there
  (`DEVIATION(color-reduction)`). No test reaches it.
- **The frame's waits** decide when the next frame may write memory. A wrong wait breaks memory rarely and far from
  the cause: test long play, scene changes, 30, 60 and unlocked rates, low memory. The present and the window: resize,
  full screen, HDR formats, docked and handheld sizes, suspend.
- The main view's camera is the layer's. `SetCameraView` takes the matrix and the projection that the game handed over
  last. See [the camera at the seam](../../docs/graphics/seam/camera.md).

## Still engine code

| Function | Job |
|---|---|
| `pass_opaque_xlu` 0x80a47660, `pass_scene_pipeline` 0x80660320 | the order of the passes |
| `layer_item_step` 0x8006e160 | the steps of a layer |
| `cull_cpu_shapes` 0x8009bb80 | the cull of one model as a whole |
| `UpdateViewFlags`, `UpdateViewSlot` | declared in the pipeline header |
| `job_sync_water_wait` 0x831fa4a0 | the water's wait inside a job |

## Addresses

- `job_calc_runner` 0x800998a0, `render_job_record` 0x80084de0, `pass_job_caller` 0x806688c0, `render_pass_desc_init`
  0x80554440, `job_scheduler` 0x8007fe60.

## Open questions

- Who sets the job flags that turn depth write on for blended draws.
- What m13, m17, m24 and most of m25 mean, and which of a view's matrices is shifted for anti-aliasing.
