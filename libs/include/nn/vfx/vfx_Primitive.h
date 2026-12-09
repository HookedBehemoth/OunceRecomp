#pragma once

#include "nn/gfx/gfx_CommandBuffer.h"
#include "nn/gfx/gfx_GpuAddress.h"
#include "nn/gfx/gfx_StateInfo.h"
#include "nn/types.h"
#include "nn/util/util_MathTypes.h"
#include "nn/vfx/vfx_Resource.h"
#include "nn/vfx/vfx_TemporaryBuffer.h"

namespace nn::vfx {

struct CameraBlock;
class Heap;
class TemporaryBuffer;
struct MeshFileHeader;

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

/// A mesh the renderers draw and the mesh shape emits from (the engine's vtable order; f_812724a0 the dtor)
class Primitive {
public:
    virtual ~Primitive() = default;   // f_812724a0
    virtual s32 GetVertexCount() const = 0;                                          // +0x10
    virtual s32 GetVertexBufferCount() const = 0;                                    // +0x18
    virtual s32 GetVertexAttributeCount(const nn::gfx::Shader* pShader) const = 0;   // +0x20
    // The base's defaults (f_81272510 ... f_81272590)
    virtual nn::util::Float3 GetPosition(s32) const { return {0.0f, 0.0f, 0.0f}; }       // +0x28
    virtual nn::util::Float3 GetNormal(s32) const { return {0.0f, 0.0f, 1.0f}; }         // +0x30
    virtual nn::util::Float3 GetTangent(s32) const { return {1.0f, 0.0f, 0.0f}; }        // +0x38
    virtual nn::util::Float3 GetBinormal(s32) const { return {0.0f, 1.0f, 0.0f}; }       // +0x40
    virtual nn::util::Float2 GetUv0(s32) const { return {0.0f, 0.0f}; }                  // +0x48
    virtual nn::util::Float2 GetUv1(s32) const { return {0.0f, 0.0f}; }                  // +0x50
    virtual nn::util::Float4 GetColor0(s32) const { return {1.0f, 1.0f, 1.0f, 1.0f}; }   // +0x58
    virtual nn::util::Float4 GetColor1(s32) const { return {1.0f, 1.0f, 1.0f, 1.0f}; }   // +0x60
    virtual const void* const* GetIndexData() const { return nullptr; }                 // +0x68
    /// +0x70: its vertex input for a shader
    virtual void GetVertexInput(nn::gfx::VertexAttributeStateInfo* pAttributes, s32 attributeCount,
                                nn::gfx::VertexBufferStateInfo* pBuffers, s32 bufferCount,
                                const nn::gfx::Shader* pShader) const = 0;
    virtual void BindVertexBuffer(nn::gfx::CommandBuffer* pCmd, s32 index, PrimitiveDrawInfo& info) const = 0;   // +0x78
    virtual void DrawInstanced(nn::gfx::CommandBuffer* pCmd, s32 instanceCount, s32 baseInstance,
                               PrimitiveDrawInfo& info) const = 0;                    // +0x80
};
static_assert(sizeof(Primitive) == 0x8);

/// An effect file's mesh: its index and vertex buffers in their own memory pools (f_812a9700, f_812aa760)
class MeshPrimitive : public Primitive {
public:
    static constexpr s32 InlineRecordCount = 6;

    ~MeshPrimitive() override;   // f_812aad60
    /// f_812a9700: false leaves what it set up for Finalize
    bool Init(const nn::gfx::Device* pDevice, Heap* pHeap, const MeshFileHeader* pHeader, std::string_view logTag,
              std::string_view name);
    /// f_812aa760
    void Finalize(const nn::gfx::Device* pDevice, Heap* pHeap);

    s32 GetVertexCount() const override { return m_VertexCount; }
    s32 GetVertexBufferCount() const override { return m_VertexRings.count; }
    s32 GetVertexAttributeCount(const nn::gfx::Shader* pShader) const override;
    nn::util::Float3 GetPosition(s32 index) const override;
    nn::util::Float3 GetNormal(s32 index) const override;
    nn::util::Float3 GetTangent(s32 index) const override;
    nn::util::Float3 GetBinormal(s32 index) const override;
    nn::util::Float2 GetUv0(s32 index) const override;
    nn::util::Float2 GetUv1(s32 index) const override;
    nn::util::Float4 GetColor0(s32 index) const override;
    nn::util::Float4 GetColor1(s32 index) const override;
    const void* const* GetIndexData() const override;
    void GetVertexInput(nn::gfx::VertexAttributeStateInfo* pAttributes, s32 attributeCount,
                        nn::gfx::VertexBufferStateInfo* pBuffers, s32 bufferCount,
                        const nn::gfx::Shader* pShader) const override;
    void BindVertexBuffer(nn::gfx::CommandBuffer* pCmd, s32 index, PrimitiveDrawInfo& info) const override;
    void DrawInstanced(nn::gfx::CommandBuffer* pCmd, s32 instanceCount, s32 baseInstance,
                       PrimitiveDrawInfo& info) const override;

    const VertexBufferRecord* GetVertexBufferRecords() const { return m_Records.pItems; }
    s32 GetVertexBufferRecordCount() const { return m_Records.count; }

protected:
    s32 m_VertexCount = 0;                                    // +0x008
    u32 m_IndexCount = 0;                                     // +0x00c
    nn::gfx::GpuAddress m_IndexAddress{};                     // +0x010
    ResourceArray<VertexBufferRecord> m_Records{};            // +0x020: m_InlineRecords for up to six
    VertexBufferRecord m_InlineRecords[InlineRecordCount]{};  // +0x038
    const f32* m_pPosition0 = nullptr;                        // +0x0f8: the file's attribute data by name
    const f32* m_pNormal0 = nullptr;                          // +0x100
    const f32* m_pTangent0 = nullptr;                         // +0x108
    const f32* m_pBinormal0 = nullptr;                        // +0x110
    const f32* m_pColor0 = nullptr;                           // +0x118
    const f32* m_pColor1 = nullptr;                           // +0x120
    const f32* m_pUv0 = nullptr;                              // +0x128
    const f32* m_pUv1 = nullptr;                              // +0x130
    const MeshFileHeader* m_pHeader = nullptr;                // +0x138
    CoreRingBuffer m_IndexRing{};                             // +0x140
    CorePoolMemory m_IndexPoolMemory{};                       // +0x310
    ResourceArray<CoreRingBuffer> m_VertexRings{};            // +0x320: one per attribute
    ResourceArray<CorePoolMemory> m_VertexPoolMemories{};     // +0x338

    friend struct MeshPrimitiveLayoutAssert;
};
static_assert(sizeof(MeshPrimitive) == 0x350);

struct MeshPrimitiveLayoutAssert {
    static_assert(NN_OFFSETOF(MeshPrimitive, m_VertexCount) == 0x08);
    static_assert(NN_OFFSETOF(MeshPrimitive, m_IndexAddress) == 0x10);
    static_assert(NN_OFFSETOF(MeshPrimitive, m_Records) == 0x20);
    static_assert(NN_OFFSETOF(MeshPrimitive, m_InlineRecords) == 0x38);
    static_assert(NN_OFFSETOF(MeshPrimitive, m_pPosition0) == 0xf8);
    static_assert(NN_OFFSETOF(MeshPrimitive, m_pUv1) == 0x130);
    static_assert(NN_OFFSETOF(MeshPrimitive, m_pHeader) == 0x138);
    static_assert(NN_OFFSETOF(MeshPrimitive, m_IndexRing) == 0x140);
    static_assert(NN_OFFSETOF(MeshPrimitive, m_IndexPoolMemory) == 0x310);
    static_assert(NN_OFFSETOF(MeshPrimitive, m_VertexRings) == 0x320);
    static_assert(NN_OFFSETOF(MeshPrimitive, m_VertexPoolMemories) == 0x338);
};

}  // namespace nn::vfx
