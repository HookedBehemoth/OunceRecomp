// The transient render targets (docs/direct/transient-pool.md): the game's lie in one range of storage addresses, and an image made
// there is bound in the range's memory at its storage offset. Images whose places overlap share memory, as the targets do on
// the console; the one made or given out last owns it
#pragma once

#include "nn/types.h"

namespace vk {

class Texture;
struct TextureShape;

/// The range's memory is made in blocks of this size, each with the first image in it. No image crosses a block's edge
constexpr u64 kTransientBlock = 128ull << 20;

/// The range, once, before the first texture in it is made
void SetTransientRange(u64 begin, u64 end);
/// A place's bytes, before a texture is made there: an image that needs more is not bound (0: it is no place any more)
void SetTransientPlace(u64 address, u64 size);
/// The bytes and the alignment that an image of the shape needs in the range (0: there is no image of it)
u64 MeasureImage(const TextureShape& shape, u64* pAlignment);
/// The game's allocator gave the target out: its image claims its place if another has owned memory of it since
void TargetGiven(const Texture& texture);

}  // namespace vk
