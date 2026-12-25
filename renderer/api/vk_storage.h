// The storage of the game's textures as the host's images follow it: what libs tells the back end of it.
#pragma once

#include <cstdint>

namespace hsd {

/// The game copied size bytes of texture storage from one place to another (GPU addresses; a heap's compaction, any
/// thread). What the images over the old place hold is copied with them, into images at the new place, which the textures
/// made there next take: most of it was never in the storage (what the GPU drew, and texels handed over)
void storage_moved(uint64_t to, uint64_t from, uint64_t size);

}  // namespace hsd
