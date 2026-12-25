# Who holds a command list, and for how long

A command list is recorded once and called or submitted later. This page lists every field that holds one: who writes it,
who reads it, how long it lives, and what ends it. A field that holds a list is an `nn::gfx::CommandListRef`: it counts as
one holder of the renderer's list, a copy of it as another, and the list goes with its last holder. The other fields point
to an object that has one. The page was made by reading libs' code and the game's (the callers of each list function, the
constructors and destructors that name a list class's vtable, and a scan of the image for code that reads a list's `+0x50`
beside its flags). On the console a list ended with the control memory it was recorded in.

## The fields

| Field | Written by (thread) | Read by | Lives | Who lets go of it, and when |
|---|---|---|---|---|
| the open list of a native command buffer | the begin and the end of a recording (the recording thread) | each command | one recording | the command buffer: its end gives the list away, `FinalizeNative` drops one not ended |
| `PrimaryQueue::lastCommands` (device `+0x60`) | `DisplayFrame::ProcDraw` (main) | `SubmitPresent` (main or the Presentation Thread) | a frame | the device: at the next gate |
| `ListRecorder::pLists[]` (`agl::lyr::LayerList`; the layer renderer's recorder and the driver queues'; a pipeline's jobs use the one in `RenderPipeline::pJobRecorder`) | `ListRecorder::Begin` and `End` (job workers, main) | `CallLayerLists`, `DriverQueues` (main, Presentation Thread), the pass jobs (below) | a ring of 2 banks | the list: when recorded again, and the whole bank when the recorder turns to it (`ListRecorder::Reset`) |
| `PassKeyRecord::ppJobs[]` | `RecordRenderJob` | `CallPassJobs`, `DrawPassByKey` (layer workers) | a frame | nobody: a pointer to a `LayerList` of the recorder |
| `DriverQueues::QueueSlot::waiting[]`, `LayerDisplay::ppSorted[]` | `EndList`, `AddSorted` | `SubmitWaiting`, `CopySorted` | a frame | nobody: pointers as well |
| `LayerDisplay::pCalled[]` | `CopySorted` (main) | `CallLists` (main), also in a frame that records nothing new | until the next sort | the copy has a reference of its own |
| `ListRecorder::pTimestampLists[]` | `ListRecorder::Reset`, with a time stamp heap only (none in OoT's retail set-up) | the engine's profiler | a frame | the copy, as above |
| `RenderManager`'s immediate list (`+0x500`) and copy list (`+0x990`) | `BeginImmediate`, `BeginCopyList` (any thread, under a lock) | nobody after it ended (what was recorded is submitted by `DriverQueues::Submit`) | until the next one | the manager: when recorded again |
| the lists cut off by `DriverQueues::Submit` and `BeginPrimaryGate` | the function itself | its own submit | the call | the function: at its end (the submission has its own references) |
| `ShapeResource::pLodDrawLists[]` | `BuildDrawLists` (resource loading) | the shape draws (job workers) | until the model resource is unloaded | the shape resource: in its destructor (`ShapeResource::Destruct`) |
| `ShapeProgramSlot::pVertexList` | `BuildVertexLists` (resource loading; again when a material's programs change) | `BindMaterial`, `RecordBindingCaches` (job workers) | the same | the slot that owns it (`vertexListOwner`); other slots point to it |
| `ShapeBindingCache::recorded` (behind each entry of a shape item) | `RecordBindingCaches` (cull workers) | `BindMaterial` (job workers) | until the item's blocks change or the model goes | the item: when recorded again, `InitBindings`, and in its destructor (`SetupShapeItem::Destruct`) |
| `RenderManager::pOwnList`, the texture allocator's 7 lists, the terrain manager's 2 | nobody | nobody | - | never recorded (the terrain's only while nothing sets its stream's open bit: no setter is known) |

A list on the GPU needs none of these: a submission, and a list that calls a job, take references
(`libs/src/vk/vk_lists.cpp`). A load-time list is a packet and is copied into its caller at the call.

## The game's own code

- **Constructs lists:** the shape resource's set-up (`shape_resource_init_from_fshp`), the scene layout (one that is never
  recorded), the render manager, a display's `pCalled` (`f_80c536d0`). All of them write 0 to the field, which is an empty `CommandListRef`.
- **Tests a list's flags, not what it recorded:** `f_8044db80` clears a replaced shape's "recorded" flags.
- **Empties a cache:** `draw_binding_entries_init`, for an item whose blocks change: libs' (`SetupShapeItem::InitBindings`).
- **Destroys lists:** a shape resource's and a shape item's destructors, which are libs' for that reason, and the list
  classes' (`f_834bfb90`, `f_83539740`), the recorder's and the display's, which run only when the game ends and know
  nothing of the renderer's list.
- **Sizes command and control memory:** the model resource's set-up takes the sum of `CalcDrawListSize` and records no
  draw list when it is 0; `shape_material_list_driver` takes `CalcBindingCacheSize` (a slot of size 0 records no cache);
  the layer renderer makes its recorder when its command size is not 0. The lists have no such memory now, so the first two
  return a count, and the third size stays as the game gives it. The end of a tera stream (`f_8093be10` by `f_83aca1d0`)
  takes what `list_end_commands` returns off its list's memory: 0.

## What does not follow the frame

- **Lists a bank does not record again.** A frame with fewer lists than the one two frames before leaves old ones in
  its bank (on the console the first list of a worker's bank took all of its memory). So the recorder lets go of a bank when
  it turns to it, and the lists count as empty until they are recorded again: a list kept longer holds its thread's
  command slot. `CopySorted` lets go of the copies past its count for the same reason.
- **`pCalled` outlives its frame** when the layers are called without being recorded again.
- **A shape's lists and an item's binding caches go with the model,** not with the frame: their holders are the destructors
  the game calls at the unload. One that is missed keeps its lists for good (`lists live` and `packets live` in the log's
  statistics line show it).
