#pragma once

#include "nn/gfx/gfx_CommandBuffer.h"
#include "nn/gfx/gfx_GpuAddress.h"
#include "nn/types.h"

namespace nn::vfx {

struct VertexBufferRecord {
    nn::gfx::GpuAddress address{};  // +0x00
    u32 size = 0;                   // +0x10
    s32 stride = 0;                 // +0x14
    u8 reserved18[8] = {};          // +0x18
};
static_assert(sizeof(VertexBufferRecord) == 0x20);
static_assert(NN_OFFSETOF(VertexBufferRecord, size) == 0x10);
static_assert(NN_OFFSETOF(VertexBufferRecord, stride) == 0x14);

class Primitive {
public:
    virtual void BindVertexBuffer(nn::gfx::CommandBuffer* pCmd, s32 index) const = 0;
    virtual void DrawInstanced(nn::gfx::CommandBuffer* pCmd, s32 instanceCount, s32 baseInstance) const = 0;

    const VertexBufferRecord*& VertexBuffersRef() { return m_pVertexBuffers; }
    s32 GetVertexBufferCount() const { return m_VertexBufferCount; }

protected:
    ~Primitive() = default;
    s32 m_SubCount = 0;                               // +0x08
    u32 m_IndexCount = 0;                             // +0x0c
    nn::gfx::GpuAddress m_IndexBuffer{};              // +0x10
    const VertexBufferRecord* m_pVertexBuffers = nullptr;  // +0x20
    s32 m_VertexBufferCount = 0;                      // +0x28
    u8 m_Pad2c[4] = {};                               // +0x2c
};
static_assert(sizeof(Primitive) == 0x30);

class MeshPrimitive : public Primitive {
public:
    void BindVertexBuffer(nn::gfx::CommandBuffer* pCmd, s32 index) const override;
    void DrawInstanced(nn::gfx::CommandBuffer* pCmd, s32 instanceCount, s32 baseInstance) const override;
};
static_assert(sizeof(MeshPrimitive) == 0x30);

}  // namespace nn::vfx
