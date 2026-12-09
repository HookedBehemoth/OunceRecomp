#pragma once

// gsys' blur trail mesh (vtable g_84b3fdd8): made each frame from a model's animation by the blur draw module, drawn
// in place of its renderer's mesh. The meshes live in a pool of the gsys vfx state, three frames of 64.
#include <new>

#include "nn/os/os_Mutex.h"
#include "nn/util/util_MathTypes.h"
#include "nn/vfx/vfx_Primitive.h"

namespace nn::vfx {
struct RenderInfo;
}

namespace gsys {

/// What the mesh keeps: its three vertex buffers (positions, normals, uvs) and indices, in a frame's ring buffer
struct VfxBlurPrimitiveData {
    static constexpr s32 BufferCount = 3;

    u8 isValid = 0;                                       // +0x08
    u8 reserved09[3] = {};
    s32 bufferCount = 0;                                  // +0x0c
    u32 vertexCount = 0;                                  // +0x10
    u32 indexCount = 0;                                   // +0x14
    u64 stride = 0;                                       // +0x18: of every buffer
    u64 sizes[BufferCount] = {};                          // +0x20
    u64 indexSize = 0;                                    // +0x38
    nn::gfx::GpuAddress vertexBuffers[BufferCount]{};     // +0x40
    nn::gfx::GpuAddress indexBuffer{};                    // +0x70
    u64 reserved80[3] = {};                               // +0x80: zeroed when it is made
    u8 reserved98[0x100 - 0x98] = {};
    nn::gfx::GpuAddress* pAddressBlock = nullptr;         // +0x100: the four addresses as uploaded (0x40 bytes)
};

class VfxBlurPrimitive final : public nn::vfx::Primitive {
public:
    explicit VfxBlurPrimitive(const VfxBlurPrimitiveData& data) : m_Data(data) {}
    ~VfxBlurPrimitive() override = default;   // f_82bedde0

    s32 GetVertexCount() const override { return static_cast<s32>(m_Data.vertexCount); }   // f_82bede20
    s32 GetVertexBufferCount() const override { return m_Data.bufferCount; }               // f_82bede90
    s32 GetVertexAttributeCount(const nn::gfx::Shader*) const override { return m_Data.bufferCount; }   // f_82bedea0
    void GetVertexInput(nn::gfx::VertexAttributeStateInfo* pAttributes, s32 attributeCount,
                        nn::gfx::VertexBufferStateInfo* pBuffers, s32 bufferCount,
                        const nn::gfx::Shader* pShader) const override;   // f_82bede30
    void BindVertexBuffer(nn::gfx::CommandBuffer* pCmd, s32 index,
                          nn::vfx::PrimitiveDrawInfo& info) const override;   // f_8078ae80
    void DrawInstanced(nn::gfx::CommandBuffer* pCmd, s32 instanceCount, s32 baseInstance,
                       nn::vfx::PrimitiveDrawInfo& info) const override;   // f_8078adf0

    VfxBlurPrimitiveData& GetData() { return m_Data; }
    const VfxBlurPrimitiveData& GetData() const { return m_Data; }

private:
    bool IsDrawable() const { return m_Data.isValid == 1 && m_Data.pAddressBlock != nullptr; }

    VfxBlurPrimitiveData m_Data;
};
static_assert(sizeof(VfxBlurPrimitive) == 0x108);

/// One mesh of the pool, and the memory it was made from
struct VfxBlurPrimitiveRecord {
    u8* pCpuData = nullptr;                               // +0x00
    u8 isBuilt = 0;                                       // +0x08
    u8 reserved09[7] = {};
    alignas(8) unsigned char primitiveStorage[sizeof(VfxBlurPrimitive)] = {};   // +0x10

    /// The mesh, as an object of libs with the values that are there (the game's constructor made the record)
    VfxBlurPrimitive* AdoptPrimitive();
    /// The mesh made earlier
    VfxBlurPrimitive* GetPrimitive() { return std::launder(reinterpret_cast<VfxBlurPrimitive*>(primitiveStorage)); }
};
static_assert(sizeof(VfxBlurPrimitiveRecord) == 0x118);

/// The pool (VfxGsysState +0x868; made by f_80eeb3e0, advanced each frame by f_82bedeb0 from the state's step)
struct VfxBlurPrimitivePool {
    static constexpr s32 FrameCount = 3;
    static constexpr s32 RecordCount = 64;

    VfxBlurPrimitiveRecord records[FrameCount][RecordCount];   // +0x0000
    u32 counts[FrameCount] = {};                               // +0xd200
    s32 writeFrame = -1;                                       // +0xd20c
    s32 previousFrame = -2;                                    // +0xd210
    s32 releaseFrame = -3;                                     // +0xd214
    nn::os::MutexType mutex{};                                 // +0xd218
    u8 reservedD238[0xd248 - 0xd218 - sizeof(nn::os::MutexType)] = {};
};
static_assert(sizeof(VfxBlurPrimitivePool) == 0xd248);
static_assert(NN_OFFSETOF(VfxBlurPrimitivePool, counts) == 0xd200);
static_assert(NN_OFFSETOF(VfxBlurPrimitivePool, writeFrame) == 0xd20c);
static_assert(NN_OFFSETOF(VfxBlurPrimitivePool, mutex) == 0xd218);

/// f_80107680: the trail of `count` bone samples (base: where the samples are relative to), as six vertices across
/// each sample, `width` wide. The memory comes from the game's heap (`pHeap`: Allocate +0x30, Free +0x38) and the
/// vertices go to the frame's ring buffer. False: no mesh (and the record keeps nothing)
bool BuildVfxBlurPrimitive(f32 width, VfxBlurPrimitiveRecord* pRecord, void* pHeap,
                           const nn::util::MatrixRowMajor4x3f* pSamples, const nn::util::MatrixRowMajor4x3f* pBase,
                           u32 count, const nn::vfx::RenderInfo& info);

}  // namespace gsys
