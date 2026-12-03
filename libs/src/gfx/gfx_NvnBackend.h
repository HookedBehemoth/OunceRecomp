#pragma once

#include "nn/gfx/gfx_CommandBuffer.h"

namespace nn::gfx {

/// A command buffer that the engine made, to record into it through NVN. The engine's own object stays as it is: libs'
/// CommandBuffer keeps its backend in words that the engine may use.
class NvnCommandBuffer : public CommandBuffer {
public:
    explicit NvnCommandBuffer(const CommandBuffer& engine);
};

}  // namespace nn::gfx
