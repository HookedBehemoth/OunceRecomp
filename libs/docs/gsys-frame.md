# gsys: the frame

How a frame goes from models to draw commands.

1. `RenderPipelineManager::RunCalcJobs`: starts the frame and the views, sorts the model groups, culls the models.
   Visible shapes go into the queues.
2. `RenderPipelineManager::BuildDrawQueues`: gathers the queues, sorts them, and runs the phases of each view
   (`RenderPipeline::RunViewPhases`).
3. `RenderPipeline::CutQueueJobs` cuts each queue into jobs. `NextJob` hands them out.
4. A job runs `SetupJobContext`, picks a loop with `ComputeJobMask`, and records its draws.

All worker threads run 1 and 2 together, each taking the next open piece of work. A pass's name and number are in
`RenderPipeline::InitPass`. A layer's steps run in the order of their index, each into a list of its own.

- **When a camera block's copy is complete.** The game may finish a camera block after the draw list that uses it was
  recorded. A capture taken at the recording then shows the copy from two frames ago.
- **The blend and depth state** of a model draw is not stored at load. A job makes it per draw from the shape's state class,
  the pass word and the pass byte. A material's own depth state is used only for render mode 5 (custom); its own blend
  functions only for modes 2 and 5.
- **GPU times.** The game's dynamic resolution reads the share of a 60 fps frame from `gsys::GpuTimes::Update`. It sees the host
  GPU's time for the work a console's GPU would report.
- **Colour reduction** is not in the renderer: the Perf layer item stops there (`DEVIATION(color-reduction)`). No test
  reaches it.
- **The frame's waits** decide when the next frame may write memory. A wrong wait breaks memory rarely and far from the
  cause: test long play, scene changes, 30, 60 and unlocked rates, low memory. The present and the window: resize, full
  screen, HDR formats, docked and handheld sizes, suspend.
- The main view's camera is the layer's: `SetCameraView` takes the matrix and the projection that the game handed over last.
