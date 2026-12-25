# Submission, syncs, events, the window: what they are and who holds them

What stage 2's second half ([the plan](../libs-vulkan-plan.md)) replaces. The list was made from libs' calls of the NVN
backend, from `ounce nvn` (which game function calls which NVN proc) and from the callers of each function (`re callers`).

## The inventory

| Object | Made by (thread) | Used by (thread) | Freed by |
|---|---|---|---|
| the device's queue (`PrimaryQueue::pQueue`), with 0x3000 bytes for the object and its memory from the heap | `PrimaryQueue::Create` (main, boot) | submit, fence, finish and present: `DisplayFrame::SubmitPresent` (the Presentation Thread, or main), `BeginPrimaryGate` (main), `QueueSlot::Submit` (any), `BlitWindow::RecreateIfDirty` (as the present) | nobody |
| up to 5 queues of their own (`DriverQueues::queues[1..5]`; OoT makes 1, 3, 4 and 5) | `DriverQueues::Initialize` (main, boot) | `QueueSlot::Submit`, `SubmitNow` (workers, main, the Presentation Thread), each under its queue's lock | `DriverQueues::Destruct` (the game's end) |
| the ring's 2 fences (`PrimaryQueue::pFences`) | `PrimaryQueue::Create` | set by `SubmitPresent`, waited for by `EndWaitAndGate` (main) | nobody |
| 6 fences (`DriverQueues::fences`) | `DriverQueues::Initialize` | set and waited for by `SubmitNow` | `Destruct` |
| the window's acquire sync (`BlitWindow::pAcquireSync`) | `BlitWindow::InitBuffers` | signalled as soon as a texture is acquired, so no wait for it ever waited | nobody |
| the ring's 2 gate events (`PrimaryQueue::events`), their words in a 4 KiB pool | `PrimaryQueue::Create` | cleared by `BeginPrimaryGate`, set by `SignalPrimaryEvent` (both main), waited for by the frame's list, polled by `SubmitPresent` | nobody |
| the frame's sync events (`DriverQueues::pSyncEvents`), their words in a GPU memory block | `DriverQueues::Initialize` | signalled and waited for by lists: `GpuEventManager` (job workers, main) | `Destruct` |
| the window (`BlitWindow::pNvnWindow`), 0x280 bytes | `InitBuffers`; again `RecreateIfDirty` | acquire, crop and active textures (main), present (as `SubmitPresent`) | nobody |

The procs: `nvnQueue*` (submit, flush, finish, fence, wait for a sync, present, the builder's nine, initialize, finalize),
`nvnSync*` (initialize, finalize, wait), `nvnEvent*` (the builder's two, initialize, finalize, signal, get value) and
`nvnWindow*` (the builder's six, initialize, finalize, acquire, crop, active textures, interval).

**The game's own code calls none of them.** `nvn-ownership.tsv` lists every game function libs does not replace that loads
an NVN proc's slot, and no row has a queue, sync, event or window proc. Without a call no game code can use what is in one
of these objects either. It does test the pointers (a queue slot without a queue takes no list), so the pointers stay where they are.

## The game's functions that begin lists

| Function | Who may call it | So |
|---|---|---|
| `frame_compute_list_begin` | 7 passes, each replaced itself or called only from replaced functions; two of them (`pass_vegetation_compute`, `pass_vrs_bilateral`) are the callbacks libs' scene dispatch runs as its own | never runs |
| `layer_list_begin_unused`, `layer_gpu_cull_graphics` | a layer job's run, which is libs' (`LayerJob::Run`), and the copies of it inlined in `job_scheduler` and `job_scheduler_virtual` | replaced |
| `layer_list_record_b` | the same copies, for a display's begin and end | replaced |
| `job_scheduler_virtual` | the run of a node of the job graph (slot +0x10 of the class at 0x84c36c88). `job_scheduler` compares the slot with it and runs its own inlined copy (0x80080850) | nothing else runs a node; if it ran, its lists would be libs' |
