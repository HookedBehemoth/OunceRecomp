// Block binds the tests that list this file never reach (agl_DrawContext.h's inline binds need them to link): a call
// stops the test.
#include <cstdlib>

#include "agl/agl_DrawContext.h"

namespace agl {
nn::gfx::ShaderStage ToGfxShaderStage(nvn::ShaderStage) { std::abort(); }
}  // namespace agl

namespace nn::gfx {
void CommandBuffer::SetConstantBuffer(int, ShaderStage, const GpuAddress&, size_t) { std::abort(); }
void CommandBuffer::SetUnorderedAccessBuffer(int, ShaderStage, const GpuAddress&, size_t) { std::abort(); }
}  // namespace nn::gfx
