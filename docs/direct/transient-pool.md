# The transient pool

The game's transient render targets share one range of memory, as on the console, where a freed target's memory is another
target's the moment after. An image for each address and shape would grow with every new address, and the game keeps ids of
freed targets registered for long.

- libs places the targets in slots of the range (`libs/src/agl/agl_DynamicTexturePlaces.cpp`), sized by what the device
  needs. The renderer binds an image at its slot's offset; images whose ranges overlap share memory. The range is backed in
  blocks of `vk::kTransientBlock`, each when it is first used. The interface is in `libs/include/vk/vk_TransientPool.h`.
- **The last image given out owns its range.** A claim starts with a barrier from `UNDEFINED` and a clear: Vulkan asks for it
  before an alias is used, and it resets the driver's compression metadata.
- **A slot goes to another image only 3 presents after its last use** (`kReuseAfter`), because a list can reach the queue up
  to 2 presents after it was begun. The discard is sent at once, so an unsent list that still used the old owner would break.
- An image object holds no memory and goes with its texture.
- **Parking:** a freed target that the game asks for again each frame keeps its texture object and descriptor
  for 6 frames.
- Persistent targets of the same allocator have memory of their own.
- The range is no buffer: a draw or dispatch that names an address in it as one ends the program.

## What to look for

The age of a list when it reaches the queue is counted (`st_age_submit` in `libs/src/vk/vk_sync.cpp`). A count under "3+" means that 3 presents are no longer safe. The monitor shows it; the 600-present log line that printed it is gone.

"A transient target placed outside the slots" or one that does not fit means that the range is too small
(`ounce::TransientRangeSize`). Scene loads are the peak, because the dynamic resolution steps through several sizes.
