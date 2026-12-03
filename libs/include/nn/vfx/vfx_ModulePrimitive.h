#pragma once

#include "nn/gfx/gfx_GpuAddress.h"
#include "nn/types.h"

namespace nn::gfx {
class CommandBuffer;
}

namespace nn::vfx {

/// A mesh that a module makes for a frame, in the memory of the frame's blocks. The renderer draws it instead of its own
class ModulePrimitive {
public:
    static constexpr s32 MaxBufferCount = 3;

    void BindVertexBuffer(nn::gfx::CommandBuffer* pCmd, s32 index) const;
    void DrawInstanced(nn::gfx::CommandBuffer* pCmd, s32 instanceCount, s32 baseInstance) const;

private:
    bool IsFilled() const { return m_IsValid == 1 && m_pMemory != nullptr; }

    [[maybe_unused]] const void* m_pFunctions = nullptr;   // the game's
    u8 m_IsValid = 0;
    u8 m_Reserved09[3] = {};
    s32 m_BufferCount = 0;
    u32 m_VertexCount = 0;
    u32 m_IndexCount = 0;
    u64 m_Stride = 0;   // of the first buffer; the game gives it to all three
    u64 m_BufferSizes[MaxBufferCount] = {};
    u64 m_IndexBufferSize = 0;
    nn::gfx::GpuAddress m_VertexBuffers[MaxBufferCount]{};
    nn::gfx::GpuAddress m_IndexBuffer{};
    u8 m_Reserved80[0x80] = {};
    const void* m_pMemory = nullptr;

    friend struct ModulePrimitiveLayoutAssert;
};
static_assert(sizeof(ModulePrimitive) == 0x108);

struct ModulePrimitiveLayoutAssert {
    static_assert(NN_OFFSETOF(ModulePrimitive, m_IndexCount) == 0x14);
    static_assert(NN_OFFSETOF(ModulePrimitive, m_BufferSizes) == 0x20);
    static_assert(NN_OFFSETOF(ModulePrimitive, m_VertexBuffers) == 0x40);
    static_assert(NN_OFFSETOF(ModulePrimitive, m_IndexBuffer) == 0x70);
    static_assert(NN_OFFSETOF(ModulePrimitive, m_pMemory) == 0x100);
};

}  // namespace nn::vfx
