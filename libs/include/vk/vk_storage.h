// The storage of the game's textures, as the back end's images follow it.
#pragma once

#include <cstdint>

namespace vk {

/// A terrain tile's memory (its GPU address), from its allocation until it is freed. What the GPU puts into it stays when no
/// texture is over it, and is there for the next one: a tile's normal map is drawn once, and its texture is made again
void HoldTile(uint64_t address, uint64_t size);
void ReleaseTile(uint64_t address);

/// The game copied a tile's memory, size bytes, from one place to another (GPU addresses; a heap's compaction, any
/// thread): a texture made at either finds the same images from now on
void MoveStorage(uint64_t to, uint64_t from, uint64_t size);

}  // namespace vk
