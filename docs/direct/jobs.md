# Render jobs

A render job is a list that one of six threads records for one pass, about 102 a frame. The pass's layer list calls it
later, after its own `SetRenderTargets`. In Vulkan a secondary must know its attachment formats when it begins, but the job
records before its pass has its targets.

## Pass identity and formats

- **The address of the pass key is the pass's identity:** a fixed place in the pass's owner object, the same in every boot
  and scene. The job's view record is none: the game hands records out in arrival order.
- **Formats come from a table by that address** (`libs/src/vk/vk_pass.cpp`), written where the layer lists call their jobs.
- **A miss draws the pass inline** (a key's first frame, a settings change): the recorder returns at entry, and the layer
  list records the pass itself. No job is recorded against a guessed format.
- **Jobs that do not fit are not called.** In the first frame of a new size or format the jobs were recorded for the last frame's
  targets. The layer list asks once its targets are set (`vk::FitsPass`), leaves such jobs out and records the pass itself.

The game's own local passes without jobs, about 20 a frame, are no misses.

## What a job inherits

On the console a called list keeps the GPU's state; a Vulkan secondary starts from nothing. The game's jobs set nearly all
they need, but GPU-culled mesh draws read storage buffers that they did not bind: `BindInheritedStorages`
(`gsys_RenderJob.cpp`) binds slots 0 to 3 of every stage first. Open: which block the console has at slots 0 and 1 in the
environment cube's 128x128 faces.

## Work moved out of jobs

Waits, barriers and the occlusion grid's dispatch cannot be in a rendering secondary. `agl::JobWork` keeps them and the
calling layer list records them:

| Work | Where |
|---|---|
| the culling waits and their barriers | before the job's call |
| the water pass's wait for its FFT | at the color pass's job call only: an earlier place deadlocks |
| the occlusion grid's dispatch | before the job's draws; after them every corner counts as unchanged, and the CPU cull that reads the grid goes wrong |

The kept work belongs to the job's view record until that view's next job call, also across a present. If it is dropped,
the draws run before the culling they wait for.

## The layers wait for the jobs

The layer lists open only after every render job has ended. Do not run the 3D layer earlier: it changes the main view while
the jobs read it (`pass_snapshot` puts its own light cluster block there for a while; the Forest Temple's page faults came
from that).

Recording order is not GPU order: a wait recorded before its signal is correct, because the job runs at its call's place.
