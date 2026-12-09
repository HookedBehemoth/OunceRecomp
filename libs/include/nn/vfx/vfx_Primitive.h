#pragma once

#include "nn/gfx/gfx_CommandBuffer.h"
#include "nn/util/util_MathTypes.h"
#include "nn/gfx/gfx_GpuAddress.h"
#include "nn/gfx/gfx_StateInfo.h"
#include "nn/types.h"

namespace nn::vfx {

struct CameraBlock;
class TemporaryBuffer;

// What a renderer hands its primitive's binds and draws (built from the render info on the caller's stack:
// f_812902e0 before the vertex buffer binds, f_81291e00 before each draw). Name not confirmed.
struct PrimitiveDrawInfo {
    CameraBlock* pCamera = nullptr;                 // +0x00 (RenderInfo::pCamera)
    s32 core = 0;                                   // +0x08 (RenderInfo::core)
    s32 drawPass = 0;                               // +0x0c (RenderInfo::drawPass)
    s32 variation = 0;                              // +0x10 (RenderInfo::variation)
    u32 reserved14 = 0;                             // +0x14 (never stored by the engine)
    TemporaryBuffer* pCoreRingBuffer = nullptr;     // +0x18 (RenderInfo::pCoreRingBuffer)
    u64* pCoreCursor = nullptr;                     // +0x20 (RenderInfo::pCoreCursor)
    u32 bufferSlot = 0;                             // +0x28 (RenderInfo::bufferSlot)
    u32 reserved2c = 0;                             // +0x2c
};
static_assert(NN_OFFSETOF(PrimitiveDrawInfo, core) == 0x08);
static_assert(NN_OFFSETOF(PrimitiveDrawInfo, variation) == 0x10);
static_assert(NN_OFFSETOF(PrimitiveDrawInfo, pCoreRingBuffer) == 0x18);
static_assert(NN_OFFSETOF(PrimitiveDrawInfo, bufferSlot) == 0x28);
static_assert(sizeof(PrimitiveDrawInfo) == 0x30);

struct VertexBufferRecord {
    nn::gfx::GpuAddress address{};  // +0x00
    u32 size = 0;                   // +0x10
    s32 stride = 0;                 // +0x14
    u32 format = 0;                 // +0x18: nn::gfx AttributeFormat
    u32 reserved1c = 0;
};
static_assert(sizeof(VertexBufferRecord) == 0x20);
static_assert(NN_OFFSETOF(VertexBufferRecord, size) == 0x10);
static_assert(NN_OFFSETOF(VertexBufferRecord, stride) == 0x14);

class Primitive {
public:
    virtual void BindVertexBuffer(nn::gfx::CommandBuffer* pCmd, s32 index, PrimitiveDrawInfo& info) const = 0;
    virtual void DrawInstanced(nn::gfx::CommandBuffer* pCmd, s32 instanceCount, s32 baseInstance,
                               PrimitiveDrawInfo& info) const = 0;
    // Its vertex input for a shader
    virtual s32 GetVertexBufferInfoCount() const { return 0; }
    virtual s32 GetVertexAttributeCount(const nn::gfx::Shader* pShader) const { return 0; }
    virtual void GetVertexInput(nn::gfx::VertexAttributeStateInfo* pAttributes, s32 attributeCount,
                                nn::gfx::VertexBufferStateInfo* pBuffers, s32 bufferCount,
                                const nn::gfx::Shader* pShader) const {}
    // A vertex's values in the file, for the mesh shape (f_812aab10, f_812aabe0, f_812aac10, f_812aaca0)
    virtual s32 GetVertexCount() const { return m_SubCount; }
    virtual nn::util::Float3 GetPosition(s32) const { return {0.0f, 0.0f, 0.0f}; }
    virtual nn::util::Float3 GetNormal(s32) const { return {0.0f, 0.0f, 1.0f}; }
    virtual nn::util::Float4 GetColor0(s32) const { return {1.0f, 1.0f, 1.0f, 1.0f}; }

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
    void BindVertexBuffer(nn::gfx::CommandBuffer* pCmd, s32 index, PrimitiveDrawInfo& info) const override;
    void DrawInstanced(nn::gfx::CommandBuffer* pCmd, s32 instanceCount, s32 baseInstance,
                       PrimitiveDrawInfo& info) const override;
};
static_assert(sizeof(MeshPrimitive) == 0x30);

}  // namespace nn::vfx
