# Who holds a command list, and for how long

A command list is recorded once and called or submitted later. This page lists every field that holds one: who writes it,
who reads it, how long it lives, and what must end it. It was made for stage 2 of
[the Vulkan plan](../libs-vulkan-plan.md) at 4f17ea326, by reading libs' code and the game's (the callers of each list
function, the constructors and destructors that name a list class's vtable, and a scan of the image for code that reads a
list's `+0x50` beside its flags). "Released" below is what the owner has to do. Until stage 2 one thing ended every list:
`AddControlMemory` over the range it was recorded in.

## The fields

| Field | Written by (thread) | Read by | Lives | The owner, and when it releases |
|---|---|---|---|---|
| the open list of a native command buffer | the begin and the end of a recording (the recording thread) | each command | one recording | the command buffer: its end gives the list away, `FinalizeNative` drops one not ended |
| `PrimaryQueue::lastCommandHandle` (device `+0x60`) | `DisplayFrame::ProcDraw` (main) | `SubmitPresent` (main or the Presentation Thread) | a frame | the device: at the next gate |
| `ListRecorder::pLists[]` (`agl::lyr::LayerList`; the layer renderer's recorder and the driver queues'; a pipeline's jobs use the one in `RenderPipeline::jobList`) | `ListRecorder::Begin` and `End` (job workers, main) | `CallLayerLists`, `DriverQueues` (main, Presentation Thread), the pass jobs (below) | a ring of 2 banks | the list: when recorded again, and the whole bank when the recorder turns to it (`list_recorder_reset`) |
| `PassKeyRecord::ppJobs[]` | `RecordRenderJob` | `CallPassJobs`, `DrawPassByKey` (layer workers) | a frame | nobody: a pointer to a `LayerList` of the recorder |
| `DriverQueues::QueueSlot::waiting[]`, `LayerDisplay::ppSorted[]` | `EndList`, `AddSorted` | `SubmitWaiting`, `CopySorted` | a frame | nobody: pointers as well |
| `LayerDisplay::pCalled[]` | `CopySorted` (main) | `CallLists` (main), also in a frame that records nothing new | until the next sort | the copy has a reference of its own |
| `ListRecorder::pTimestampLists[]` | `list_recorder_reset`, with a time stamp heap only (none in OoT's retail set-up) | the engine's profiler | a frame | the copy, as above |
| `RenderManager`'s immediate list (`+0x500`) and copy list (`+0x990`) | `BeginImmediate`, `BeginCopyList` (any thread, under a lock) | nobody after it ended (what was recorded is submitted by `DriverQueues::Submit`) | until the next one | the manager: when recorded again |
| the lists cut off by `DriverQueues::Submit` and `BeginPrimaryGate` | the function itself | its own submit | the call | the function: at its end (the submission has its own references) |
| `ShapeResource::pLodDrawLists[]` | `BuildDrawLists` (resource loading) | the shape draws (job workers) | until the model resource is unloaded | the shape resource: in its destructor (`shape_resource_destruct`) |
| `ShapeProgramSlot::pVertexList` | `BuildVertexLists` (resource loading; again when a material's programs change) | `BindMaterial`, `RecordBindingCaches` (job workers) | the same | the slot that owns it (`vertexListOwner`); other slots point to it |
| `ShapeBindingCache::commandHandle` (behind each entry of a shape item) | `RecordBindingCaches` (cull workers) | `BindMaterial` (job workers) | until the item's blocks change or the model goes | the item: when recorded again, `InitBindings`, and in its destructor (`shape_item_destruct`) |
| `SceneViewLayout`'s stand-in list (`+0x118`, its handle `+0x168`) | `ubo_view_block_templates_init` (once) | `CalcBindingCacheSize` | for good | the layout, never destroyed |
| lists on the stack that measure a draw (`CalcDrawListSize`, `CalcBindingCacheSize`, `SetupVertexLists`) | the function | their size only | the call | the function |
| `RenderManager::pOwnList`, the texture allocator's 7 lists, the terrain manager's 2 | nobody | nobody | - | never recorded |

A list on the GPU needs none of these: a submission, and a list that calls a job, take references
(`renderer/vk_lists.cpp`). A load-time list is a packet and is copied into its caller at the call.

## The game's own code

- **Constructs lists:** the shape resource's set-up (`shape_resource_init_from_fshp`), the scene layout, the render
  manager, a display's `pCalled` (`f_80c536d0`). All of them write 0 to the handle, which means "no list".
- **Tests a list's flags, not its handle:** `f_8044db80` clears a replaced shape's "recorded" flags.
- **Copies a handle:** only `list_recorder_reset` (the time stamp lists).
- **Destroys lists:** `shape_resource_destruct`, `shape_item_destruct`, the list classes' destructors (`f_834bfb90`,
  `f_83539740`), the recorder's and the display's. None knows of the renderer's list, so each destructor that runs while the
  game plays has to become libs'. The last two run only when the game ends.
- **Sizes command and control memory:** the model resource's set-up takes the sum of `CalcDrawListSize` and records no
  draw list when it is 0; `shape_material_list_driver` takes `CalcBindingCacheSize` (a slot of size 0 records no cache);
  the layer renderer makes its recorder when its command size is not 0; `list_recorder_reset` keeps statistics of the
  banks. No other code of the game reads a command count.

## What does not follow the frame

- **Lists a bank does not record again.** A frame with fewer lists than the one two frames before leaves old ones in
  its bank. `AddControlMemory` ended them, because the first list of a worker's bank took the rest of the bank's memory.
  With an owner per list, the recorder must release its bank when it turns to it: a list kept longer holds its thread's
  command slot.
- **`pCalled` outlives its frame** when the layers are called without being recorded again.
- **A binding cache or a shape's list outlived its owner:** the memory of an unloaded model was freed, and its lists
  stayed until some other list got the same bytes as control memory.
- **A stack list's lifetime was that of its stack bytes** for the same reason.
