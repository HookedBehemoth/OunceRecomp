# Who holds a command list, and for how long

A command list is recorded once and called or submitted later. A field that holds one is an `nn::gfx::CommandListRef`: it
counts as one holder of the renderer's list, a copy of it as another, and the list goes with its last holder. On the
console a list ended with the control memory it was recorded in.

- **The GPU needs no field:** a submission, and a list that calls a job, take references (`libs/src/vk/vk_lists.cpp`). A
  load-time list is a packet and is copied into its caller at the call.
- **A frame's lists** are in the recorder's ring of 2 banks (`ListRecorder`). A frame with fewer lists than the one two
  frames before leaves old ones in its bank, and a list kept longer holds its thread's command slot. So the recorder lets go
  of a whole bank when it turns to it. `CopySorted` lets go of the copies past its count for the same reason.
- **`LayerDisplay::pCalled` outlives its frame** when the layers are called without being recorded again: it has references
  of its own.
- **A shape's lists and an item's binding caches go with the model,** not with the frame: their holders are
  `ShapeResource::Destruct` and `SetupShapeItem::Destruct`, which the game calls at the unload. One that is missed keeps
  its lists for good (`lists live` in the log's statistics line shows it).
- **The game's own code** constructs list objects and writes 0 to the field, which is an empty `CommandListRef`. It tests a
  list's flags, never what it recorded.
