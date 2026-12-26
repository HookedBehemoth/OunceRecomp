# The frame spine: the job graph's nodes

Six threads (the main thread and five ModuleSystem workers) take nodes from the game's job graph in stage C
([the frame loop](../../direct/frame-loop.md)). `job_scheduler` 0x8007fe60 runs a node by the bits of its word
w[node+0x10]. libs has three of them; the game keeps the others, the graph and its joins.

| Bit | Work | Whose |
|---|---|---|
| 0 | GPU timing | game |
| 1 | display and scale settings, the displays' layer arrays, `layer_jobs_build` | game |
| 2 | system ticks | game |
| 3 | `job_calc_runner`: the pose apply and the skeleton world pass, the CPU cull, the depth grid's read. Game logic reads its bone matrices | game |
| 5 | the readers of exposure, light visibility and timing | game |
| 6 | the projection shadow items | game |
| 8 | `job_phase_per_list`, per scene: view blocks and shadow binds | game |
| 9, 0xa, 0xf | sort the render jobs, record them, record the layers | libs, `gsys::RecordFrame` |
| 0xb | the camera block's clocks, then `f_8007b2d0` per view | game |
| 0xc | `dynres_update`: the 3D scale | game |
| 0xd | a third list of layer jobs, about 5 a frame | game |
| 0xe | `agl::DynamicTextureAllocator::Free`, view registration | game |

- **The cut.** `scene_jobs_begin` in `games/oot/patches/scene_jobs.cpp` takes libs' three bits out of the word and sets
  bit 31, which nothing tests: the game skips a node whose word is empty.
- **The camera blocks' clocks** (bit 0xb) are the game's: libs' `RenderPipeline::WriteViewClocks` must not be called as
  well. Each uniform write after the hand-over has exactly one writer.
- The next frame's stage A may start before this frame's lists are submitted. Which objects it touches is not known.
