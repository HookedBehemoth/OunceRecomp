#pragma once

#include "engine/engine_Boundary.h"

namespace agl {

struct GPUMemAddress;
struct TextureData;

namespace utl {

/// The texture serializers' (JPG, TGA, PNG) read of a texture: the GPU copies its texels into the memory, in a list of
/// its own, which the CPU waits for
GUEST_REPLACE(texdata_copy_to_buffer) void CopyTextureToBuffer(void* pSerializer, const GPUMemAddress& memory,
                                                               const TextureData& texture);

}  // namespace utl

}  // namespace agl
