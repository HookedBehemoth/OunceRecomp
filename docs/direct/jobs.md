# Render jobs

This page explains how the game's render jobs become Vulkan secondary command buffers, and what makes that possible.
Read it before you change the job recorder, the pass format table or any of the job patches.

## What a render job is

A render job is a command list that one of six threads records for one pass, in calc stage C of the frame (see
[the frame loop](frame-loop.md)). About 102 are recorded a frame. Later, the pass's layer list calls the pass's jobs
with `CallCommands`, after its own `SetRenderTargets`.

In the back end each job is one rendering secondary command buffer. A secondary that continues a dynamic rendering
must know the pass's attachment formats when it is begun. The job, however, records up to a few milliseconds before
its pass even allocates its targets. Everything on this page follows from that.

## Pass identity and formats

- **The pass key pointer is the pass's identity.** The recorder (`render_job_record` in `games/oot/labels.txt`) gets a
  pointer to the pass's key, a fixed address in the pass's owner object. It is the same in every boot and scene. The
  job's view record is not an identity: the game hands records out in arrival order, so they swap between passes.
- **Formats come from a table keyed by that pointer.** The table is written where the layer lists call their jobs,
  from the targets the list has set. A job reads it when it begins.
- **A miss draws the pass inline.** When the table does not know the key (a key's first frame, or after a settings
  change), the recorder hook returns at entry, as the game's own early return does. The layer list then finds no job
  and records the pass itself through the game's inline path, on its own thread. The next frame records jobs. No job is
  ever recorded against a guessed format.

Code: `games/oot/patches/eng_jobs.c` replaces the recorder and runs libs' (`libs/src/gsys/gsys_RenderJob.cpp`);
`libs/src/ounce/ounce_Passes.cpp` has the miss and the inline path (`passes_recorder`), `libs/src/ounce/ounce_RenderLists.cpp`
the job lists' tracking, and `renderer/vk_pass.cpp` the format table (`key_put`). Log lines: "direct patch passes" and
the back end's "jobs a frame" line.

## What a job inherits

On the console, `CallCommands` keeps the GPU state, so a job can read state its caller or an earlier job left behind. A
Vulkan secondary starts from nothing. The game's jobs set almost everything themselves:

- Ordinary draws bind their own vertex state. Fixed-function state that a job does not set is at its defaults whenever
  the game relies on it.
- **GPU-culled mesh draws read task and mesh storage buffers they did not bind.** Two things make each job bind them:
  - libs' recorder (`BindInheritedStorages` in `gsys_RenderJob.cpp`) binds storage slots 0-3 of every stage first: the
    job's own view's two blocks, the probes' addresses and the scene's tint.
    The environment cube's 128x128 faces have the default block at slots 0 and 1. Which block the console has there in
    those jobs is not proven.
  - The foliage's drawers are libs' (`gsys_FoliageDraws.h`) and bind what the game's bind: `foliage_stone_draw` binds
    names 4 and 5, the flower, leaf and shoot leaf drawers do not.

## Work moved out of jobs

A few jobs record work that a rendering secondary cannot hold: event waits, barriers and the occlusion-grid dispatch.
That work is kept out of the job and recorded on the layer list that calls the job: by `agl::JobWork`
(`libs/include/agl/agl_JobWork.h`), the occlusion grid's dispatch too, from the game's item callback
(`agl::DepthBufferDraw::DispatchNearestFromItem`, `job_occlusion_grid_dispatch`; dropped in a job the game records):

| Work | Where it goes |
|---|---|
| two culling waits and their barriers | before the job call, on the layer list |
| the water pass's wait for its FFT compute | at the color pass's job-call site only; earlier positions deadlock |
| the occlusion-grid dispatch | before the job's commands at the job-call site |

The occlusion-grid dispatch must run before the job's draws. If it runs after them, the grid's corner sampler reads the
finished depth, every corner counts as unchanged, and the CPU culling that reads the grid one or two frames later culls
wrongly.

The kept work belongs to the job's view record until that view's next job call, however many presents lie between them:
a game frame's recording can straddle a present. Kept work that is dropped instead lets the job's draws run before the
culling they wait for, and the culled vegetation is drawn from the list copy the culling has not written yet.

## The layers wait for the jobs

The layer lists open only after every render-job loop has ended, as the game orders it. Do not run the 3D layer while
the jobs still record (a removed patch did): the layer changes the main view while the jobs read it. For example,
`pass_snapshot` puts its own light cluster block into the view's +0x540 for a while. Jobs bound that small block with
the main camera's grid, and their shaders read far past its end (the Forest Temple's GPU page faults).

## Check that the job patches apply

Run with `debug.logpatch`. In steady play, the "direct patch passes" line shows no inline passes of keys a recorder
asked for, except on a key's first frame.

## Things that will surprise you

- Five lists a frame are begun for layers that have no items and record nothing. The back end creates no Vulkan object
  until a list's first record, so they cost nothing.
- The game already draws about 20 local passes a frame inline (passes with no jobs). They are not misses.
- Recording order is not GPU order: a wait recorded before its signal on the host is still correct, because the job's
  commands run at the call's position in the queue.
