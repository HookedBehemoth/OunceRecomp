#include "ui2d/ui2d_Constants.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstring>
#include <iterator>

#include "agl/agl_DrawHolder.h"
#include "engine/engine_Calls.h"
#include "nn/gfx/gfx_NvnBackend.h"
#include "nn/util/util_Trigonometric.h"
#include "nvn/nvn_Procs.h"
#include "ui2d/ui2d_Effects.h"
#include "ui2d/ui2d_Picture.h"
#include "ui2d/ui2d_TextBox.h"
#include "ui2d/ui2d_View.h"

namespace ui2d {

namespace {

constexpr usize AlignUp(usize value, usize alignment) { return (value + alignment - 1) & ~(alignment - 1); }

/// The texture scaled and turned around its middle
void CalcTextureMatrix(f32 (&matrix)[8], const TextureTransform& transform) {
    f32 sine;
    f32 cosine;
    nn::util::SinCosSample(&sine, &cosine, transform.rotate);
    const f32 axisXx = cosine * transform.scale[0];
    const f32 axisXy = -(transform.scale[1] * sine);
    const f32 axisYx = sine * transform.scale[0];
    const f32 axisYy = cosine * transform.scale[1];
    matrix[0] = axisXx;
    matrix[1] = axisXy;
    matrix[2] = axisYx;
    matrix[3] = axisYy;
    matrix[4] = std::fma(-(axisXy + axisXx), 0.5f, transform.translate[0] + 0.5f);
    matrix[5] = std::fma(-(axisYx + axisYy), 0.5f, transform.translate[1] + 0.5f);
    matrix[6] = 0.0f;
    matrix[7] = 0.0f;
}

/// Copies parts after one another
class PartWriter {
public:
    explicit PartWriter(void* pData) : m_pNext(static_cast<u8*>(pData)) {}
    void Write(const void* pData, usize size) {
        std::memcpy(m_pNext, pData, size);
        m_pNext += size;
    }
    void Skip(usize size) { m_pNext += size; }

private:
    u8* m_pNext;
};

}  // namespace

ConstantRing::Block ConstantRing::Allocate(usize blockSize, usize alignment) {
    std::atomic_ref<u64> end(used);
    u64 before = end.load(std::memory_order_relaxed);
    u64 offset;
    do {
        offset = AlignUp(before, alignment);
    } while (!end.compare_exchange_weak(before, offset + blockSize, std::memory_order_relaxed));
    Block block;
    if (offset + blockSize >= size) return block;
    block.pData = static_cast<u8*>(nvn::GetProcs().BufferMap(pBuffer->GetHandle())) + offset;
    block.address = address;
    block.address.Offset(static_cast<isize>(offset));
    return block;
}

void ConstantRing::Write(nn::gfx::GpuAddress& outAddress, const void* pData, usize dataSize, usize alignment) {
    const Block block = Allocate(dataSize, alignment);
    if (block.pData == nullptr) return;
    std::memcpy(block.pData, pData, dataSize);
    outAddress = block.address;
}

ConstantsRef PaneConstants::Write(ConstantRing& ring, usize alignment) const {
    const usize texturesSize = static_cast<usize>(GetTextureCount()) * TextureSize;
    const usize texturesSpace = AlignUp(texturesSize, 0x10);
    const usize extraSize = static_cast<usize>(GetExtraVectorCount()) * sizeof(extraVectors[0]);
    usize storageSize = sizeof(base) + texturesSpace + extraSize;
    if ((flags & Flag_Text) != 0) storageSize += sizeof(text);
    if ((flags & Flag_Mask) != 0) storageSize += sizeof(mask);
    if ((flags & Flag_Combiner) != 0) storageSize += sizeof(combiner);
    if ((flags & Flag_Projection) != 0) storageSize += sizeof(projection);

    ConstantsRef written;
    written.storageOffset = static_cast<s32>(AlignUp(sizeof(uniform), alignment));
    written.storageSize = static_cast<s32>(storageSize);
    const ConstantRing::Block block = ring.Allocate(static_cast<usize>(written.storageOffset) + storageSize, alignment);
    written.address = block.address;
    if (block.pData == nullptr) return written;
    std::memcpy(block.pData, &uniform, sizeof(uniform));
    PartWriter storage(static_cast<u8*>(block.pData) + written.storageOffset);
    storage.Write(&base, sizeof(base));
    storage.Write(textures, texturesSize);
    storage.Skip(texturesSpace - texturesSize);
    if ((flags & Flag_Text) != 0) storage.Write(&text, sizeof(text));
    if ((flags & Flag_Mask) != 0) storage.Write(&mask, sizeof(mask));
    if ((flags & Flag_Combiner) != 0) storage.Write(&combiner, sizeof(combiner));
    if ((flags & Flag_Projection) != 0) storage.Write(&projection, sizeof(projection));
    storage.Write(extraVectors, extraSize);
    return written;
}

void ConstantMemory::Init(void* pHeap, const Sizes& sizes) {
    constexpr usize kVirtual_HeapAllocate = 0x30 / 8;
    constexpr s32 kScratchAlignment = 0x10;
    constexpr s32 kPoolAlignment = 0x1000;
    constexpr u32 kPoolFlags = 0x22;   // CPU uncached, GPU cached
    constexpr u32 kPoolFlag_CpuCached = 1u << 2;
    constexpr u32 kInfo_UniformAlignment = 4;
    constexpr s32 kLeastAlignment = 8;
    const auto allocate = [&](u64 size, s32 alignment) {
        return reinterpret_cast<void*>(
            engine::GetCalls().heap_allocate(engine::GetVirtual(pHeap, kVirtual_HeapAllocate), pHeap, size, alignment));
    };
    const nvn::Procs& nvn = nvn::GetProcs();
    void* pDevice = nn::gfx::GetNvnDevice(agl::GetGraphicsDevice().pGfxDevice);
    scratch = {allocate(sizes.scratch, kScratchAlignment), sizes.scratch, 0};

    const u64 poolSize = sizes.frame * FrameCount;
    u8 builder[0x40] = {};
    pool.pMemory = allocate(poolSize, kPoolAlignment);
    pool.pNvnPool = pool.storage;
    nvn.MemoryPoolBuilderSetDevice(builder, pDevice);
    nvn.MemoryPoolBuilderSetDefaults(builder);
    nvn.MemoryPoolBuilderSetFlags(builder, kPoolFlags);
    nvn.MemoryPoolBuilderSetStorage(builder, pool.pMemory, poolSize);
    nvn.MemoryPoolInitialize(pool.pNvnPool, builder);
    pool.flags = static_cast<u8>(pool.flags & ~Pool::Flag_Unk0);
    pool.isInitialized = 1;

    s32 alignment = 0;
    nvn.DeviceGetInteger(pDevice, kInfo_UniformAlignment, &alignment);
    for (u32 i = 0; i < FrameCount; ++i) {
        u8 bufferBuilder[0x40] = {};
        nn::gfx::Buffer& buffer = buffers[i];
        nvn.BufferBuilderSetDefaults(bufferBuilder);
        nvn.BufferBuilderSetDevice(bufferBuilder, pDevice);
        nvn.BufferBuilderSetStorage(bufferBuilder, pool.pNvnPool, static_cast<s64>(sizes.frame * i), static_cast<u32>(sizes.frame));
        buffer.SetHandle(buffer.GetStorage());
        nvn.BufferInitialize(buffer.GetHandle(), bufferBuilder);
        buffer.SetInitialized((nvn.MemoryPoolGetFlags(pool.pNvnPool) & kPoolFlag_CpuCached) != 0);
        ConstantRing& ring = rings[i];
        ring.pBuffer = &buffer;
        ring.address = nn::gfx::GpuAddress(nvn.BufferGetAddress(buffer.GetHandle()));
        ring.size = sizes.frame;
        ring.alignment = static_cast<u64>(std::max(alignment, kLeastAlignment));
        ring.used = 0;
    }
}

void View::WriteConstants(ConstantRing& ring) { ring.Write(address, &block, sizeof(block), blockAlignment); }

void Picture::WriteMasks(ConstantRing& ring) {
    for (MaskBlock* pBlock : {&mask, &ownDrawMask}) {
        if (pBlock->isUsed == 1) ring.Write(pBlock->address, pBlock->values, sizeof(pBlock->values), pBlock->alignment);
    }
}

void TextGlyphs::Write(ConstantRing& ring) {
    if (count == 0) return;
    const ConstantRing::Block block = ring.Allocate(static_cast<usize>(static_cast<s64>(count)) * sizeof(Record), alignment);
    if (block.pData == nullptr) return;
    auto* pRecords = static_cast<Record*>(block.pData);
    for (s32 i = 0; i < count; ++i) pRecords[i] = GetRecord(i);
    address = block.address;
}

// ---- Effects --------------------------------------------------------------------

void EffectShape::WriteConstants(ConstantRing& ring, s32 bufferIndex) {
    PaneConstants block;
    block.SetTextureCount(textureCount);
    for (s32 i = 0; i < textureCount && i < PaneConstants::MaxTextures; ++i) {
        const TextureTransform& transform = pTransforms[i];
        TexturePairConstants& pair = block.textures[i / 2];
        TexturePairConstants::Placement& placement = pair.GetPlacement(i % 2);
        std::memcpy(placement.corners, transform.corners, sizeof(placement.corners));
        CalcTextureMatrix(placement.matrix, transform);
        std::memcpy(pair.GetSize(i % 2), transform.size, sizeof(transform.size));
    }
    std::memcpy(block.base.matrix, matrix, sizeof(matrix));
    for (f32(&color)[4] : block.base.cornerColors) std::fill(std::begin(color), std::end(color), 1.0f);
    std::fill(std::begin(block.uniform.colorScale), std::end(block.uniform.colorScale), 1.0f);
    block.base.size[0] = size[0];
    block.base.size[1] = size[1];
    block.uniform.alpha = alpha;
    block.uniform.unk24 = 1.0f;
    constants = block.Write(ring, constantsAlignment);
    params.Update(bufferIndex);
}

void EffectConstants::Write(ConstantRing& ring) { ring.Write(address, values, BlockSize, alignment); }

void Effects::WriteConstants(ConstantRing& ring, s32 bufferIndex) {
    const auto write = [&](EffectShape& shape) { shape.WriteConstants(ring, bufferIndex); };
    if (!IsOn()) return;
    if (HasLayer(0) || HasLayer(1) || HasLayer(2)) layerView.WriteConstants(ring);
    for (s32 layer = 0; layer < LayerCount; ++layer) {
        if (!HasLayer(layer)) continue;
        write(*pFirstShapes[layer]);
        write(*pSecondShapes[layer]);
        if ((flags & Flag_EveryFrame) == 0) write(*pLayerShapes[layer]);
        constants[layer].Write(ring);
        if (pSharedConstants[layer] != nullptr) pSharedConstants[layer]->Write(ring);
    }
    if (HasFilter()) write(*pFilterShape);
    pictureView.WriteConstants(ring);
    write(*pPictureShape);
}

}  // namespace ui2d
