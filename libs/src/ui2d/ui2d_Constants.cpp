#include "ui2d/ui2d_Constants.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <iterator>

#include "agl/agl_DrawHolder.h"
#include "engine/engine_Calls.h"
#include "nn/os/os_Atomic.h"
#include "nn/util/util_Math.h"
#include "sead/sead_Heap.h"
#include "nn/gfx/gfx_CommandBuffer.h"
#include "nn/util/util_Trigonometric.h"
#include "nn/gfx/gfx_Buffer.h"
#include "ui2d/ui2d_Effects.h"
#include "ui2d/ui2d_Picture.h"
#include "ui2d/ui2d_TextBox.h"
#include "ui2d/ui2d_View.h"
#include "nn/util/util_BitUtil.h"
#include "ounce/ounce_Hud.h"

namespace ui2d {

namespace {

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
    matrix[4] = nn::util::math::fma(-(axisXy + axisXx), 0.5f, transform.translate[0] + 0.5f);
    matrix[5] = nn::util::math::fma(-(axisYx + axisYy), 0.5f, transform.translate[1] + 0.5f);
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
    nn::os::AtomicRef<u64> end(used);
    u64 before = end.load(nn::os::MemoryOrder_Relaxed);
    u64 offset;
    do {
        offset = nn::util::AlignUp<usize>(before, alignment);
    } while (!end.compare_exchange_weak(before, offset + blockSize, nn::os::MemoryOrder_Relaxed));
    Block block;
    if (offset + blockSize >= size) return block;
    block.pData = static_cast<u8*>(nn::gfx::Buffer::Map(pBuffer->GetHandle())) + offset;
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
    const usize texturesSpace = nn::util::AlignUp<usize>(texturesSize, 0x10);
    const usize extraSize = static_cast<usize>(GetExtraVectorCount()) * sizeof(extraVectors[0]);
    usize storageSize = sizeof(base) + texturesSpace + extraSize;
    if ((flags & Flag_Text) != 0) storageSize += sizeof(text);
    if ((flags & Flag_Mask) != 0) storageSize += sizeof(mask);
    if ((flags & Flag_Combiner) != 0) storageSize += sizeof(combiner);
    if ((flags & Flag_Projection) != 0) storageSize += sizeof(projection);

    ConstantsRef written;
    written.storageOffset = static_cast<s32>(nn::util::AlignUp<usize>(sizeof(uniform), alignment));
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
    constexpr s32 kScratchAlignment = 0x10;
    constexpr s32 kPoolAlignment = 0x1000;
    constexpr u32 kPoolFlags = nn::util::ToUnderlying(nn::gfx::NvnMemoryPoolFlags::CpuUncached | nn::gfx::NvnMemoryPoolFlags::GpuCached);
    const auto allocate = [&](u64 size, s32 alignment) {
        return static_cast<sead::Heap*>(pHeap)->TryAlloc(size, alignment);
    };
    const auto* pDevice = static_cast<const nn::gfx::Device*>(agl::GetGraphicsDevice().pGfxDevice);
    scratch = {allocate(sizes.scratch, kScratchAlignment), sizes.scratch, 0};
    const u64 poolSize = sizes.frame * FrameCount;
    pool.Init(pDevice, {.flags = kPoolFlags, .size = static_cast<u32>(poolSize), .pMemory = allocate(poolSize, kPoolAlignment), .largeSize = poolSize},
              {nn::gfx::PoolRole::Dynamic, "ui2d::ConstantMemory"});
    for (u32 i = 0; i < FrameCount; ++i) {
        nn::gfx::Buffer& buffer = buffers[i];
        buffer.Init(pDevice, {.size = static_cast<u32>(sizes.frame)}, &pool, static_cast<s64>(sizes.frame * i));
        ConstantRing& ring = rings[i];
        ring.pBuffer = &buffer;
        ring.address = nn::gfx::GpuAddress(buffer.GetGpuAddress());
        ring.size = sizes.frame;
        ring.alignment = nn::gfx::GetBufferAlignment(pDevice, nn::gfx::BufferUsage_Constant);
        ring.used = 0;
    }
}

void View::WriteConstants(ConstantRing& ring) { ring.Write(address, &block, sizeof(block), blockAlignment); }

void View::SetMatrices(const f32 (&camera)[4][4], const f32 (&projection)[4][4]) {
    // DEVIATION(hud-shape): the game's grid fills the frame, whatever its shape
    const nn::util::Float2 scale = ounce::GetHud().GetCanvasScale(*this, projection);
    for (s32 column = 0; column < 4; ++column) {
        const f32 last = column == 3 ? 1.0f : 0.0f;
        f32 values[4];
        for (s32 row = 0; row < 4; ++row) {
            values[row] = std::fma(last, projection[3][row],
                                   std::fma(camera[column][2], projection[2][row], std::fma(camera[column][1], projection[1][row], camera[column][0] * projection[0][row])));
        }
        values[0] *= scale.x, values[1] *= scale.y;
        std::ranges::copy(values, block.viewProjection[column]);
        values[1] = 0.0f - values[1];
        std::ranges::copy(values, block.viewProjectionYDown[column]);
    }
}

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
        if (!NN_UTIL_HAS_ANY(flags, EffectsFlag::EveryFrame)) write(*pLayerShapes[layer]);
        constants[layer].Write(ring);
        if (pSharedConstants[layer] != nullptr) pSharedConstants[layer]->Write(ring);
    }
    if (HasFilter()) write(*pFilterShape);
    pictureView.WriteConstants(ring);
    write(*pPictureShape);
}

}  // namespace ui2d
