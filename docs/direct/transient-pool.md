# The transient pool

The game's transient render targets share one range of memory, as on the console, where a freed target's memory is another
target's the moment after. An image for each address and shape would grow with every new address, and the game keeps ids of
freed targets registered for long.

- libs places the targets in slots of the range (`libs/src/agl/agl_DynamicTexturePlaces.cpp`), sized by what the device
  needs. The renderer binds an image at its slot's offset; images whose ranges overlap share memory. The range is backed in
  blocks of `GPU_TRANSIENT_BLOCK`, each when it is first used. The interface is in `libs/include/vk/vk_list_api.h`.
- **The last image given out owns its range.** A claim starts with a barrier from `UNDEFINED` and a clear: Vulkan asks for it
  before an alias is used, and it resets the driver's compression metadata.
- **A slot goes to another image only 3 presents after its last use** (`kReuseAfter`), because a list can reach the queue up
  to 2 presents after it was begun. The discard is sent at once, so an unsent list that still used the old owner would break.
- An image object holds no memory and is kept for the next texture of its storage and shape.
- **Parking:** a freed target that the game asks for again each frame keeps its texture object and descriptor
  (`rt.park_frames`, `rt.park_fill`).
- Persistent targets of the same allocator have memory of their own.

## What to look for in the log

Every 600 presents: `direct: transient pool`, `rt slots`, and `lists handed to the queue 0, 1, 2, 3+ presents after they were
begun`. A count under "3+" means that 3 presents are no longer safe.

"A transient target placed outside the slots" or one that does not fit means that the range is too small: raise
`rt_slots_mb` and report the scene. Scene loads are the peak, because the dynamic resolution steps through several sizes.
`nvn.log_tex=<w>x<h>` logs each texture of a size as it is made, moved and ended.
