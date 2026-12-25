#include "agl/agl_TextureDataInitializer.h"

#include <bit>
#include <cstring>

#include "agl/agl_GameLayer.h"
#include "agl/agl_TextureRegistry.h"
#include "agl/agl_TextureTexels.h"
#include "engine/engine_Calls.h"
#include "engine/engine_Deviation.h"
#include "nn/image/image_JpegDecoder.h"
#include "nn/util/util_BitUtil.h"
#include "nn/util/util_MinMax.h"
#include "ounce/ounce_Texels.h"

namespace agl {

namespace utl {

namespace {

constexpr u32 kBlockAlignment = 0x2000;
constexpr u8 kSwizzle_Rgba[4] = {static_cast<u8>(nn::gfx::NvnTextureSwizzle::R), static_cast<u8>(nn::gfx::NvnTextureSwizzle::G),
                                 static_cast<u8>(nn::gfx::NvnTextureSwizzle::B), static_cast<u8>(nn::gfx::NvnTextureSwizzle::A)};

/// A sead heap as an nn::MemoryResource (the engine's adapter: its table, then the heap)
struct HeapMemoryResource {
    const void* pVirtuals;
    sead::Heap* pHeap;
};
static_assert(sizeof(HeapMemoryResource) == 0x10);

/// The decoder's row alignment in texels for rows padded by so many texels: 1 for none, else the padding's power of two
/// at or above it, at least 2 and at most 2^31
u32 GetRowAlignment(u32 padding) {
    if (padding == 0) return 1;
    const u32 shift = static_cast<u32>(std::countl_zero(padding - 1) - 1) & 31u;
    const u32 power = 0x80000000u >> shift;
    const u32 atLeast = power > 2 ? power : 2u;
    return padding > 0x80000000u ? 0x80000000u : atLeast;
}

/// A block of its own of the heap for the texture work
GPUMemAddress NewBlock(u64 size, sead::Heap* pHeap) {
    GPUMemBlockDesc desc;
    desc.size = size;
    desc.pHeap = pHeap;
    desc.alignment = kBlockAlignment;
    desc.kind = nn::util::ToUnderlying(detail::MemoryAttribute::CpuCached);
    desc.pName = engine::pTextureJpgInitializerName;
    return NewGPUMemBlock(desc);
}

void ReleaseId(const TextureData& texture) {
    if (texture.textureId != TextureData::NoTexture) UnregisterTexture(GetRenderManager(), texture.textureId);
}

/// The analysed picture into the texture (the decoder's work)
void Decode(nn::image::JpegDecoder& decoder, TextureData& texture, sead::Heap* pHeap, bool isConverted, sead::Heap* pWorkHeap,
            bool isSrgb) {
    const u64 dimension = nn::image::GetJpegAnalyzedDimension(&decoder);
    const u32 width = static_cast<u32>(dimension);
    const u32 height = static_cast<u32>(dimension >> 32);

    // The decoded rows' layout: a linear RGBA8 texture of the picture's size
    TextureData rows;
    rows.shape.width = static_cast<u16>(width);
    rows.shape.height = static_cast<u16>(height);
    rows.shape.depth = 1;
    rows.shape.nvnFormat = static_cast<u16>(nn::gfx::NvnFormat::Rgba8);
    rows.format = TextureFormat::R8_G8_B8_A8_Unorm;
    for (s32 i = 0; i < 4; i++) rows.shape.swizzle[i] = kSwizzle_Rgba[i];
    rows.shape.flags = DynamicTextureShapeFlag::Linear;
    rows.shape.unk25 = 0;
    rows.shape.stride = 0;
    const u32 levels = DynamicTextureShape::CountLevels(width & 0xffffu, height & 0xffffu);
    rows.maxLevels = static_cast<u8>(levels);
    rows.state = 0;
    rows.shape.samples = 0;
    rows.shape.levels = static_cast<u8>(levels) != 0;   // (one level)
    rows.shape.type = DynamicTextureShape::Type_2d;
    MeasureTexture(rows.shape);
    const u64 decodedSize = rows.shape.size;

    u32 alignment = 1;
    sead::Heap* pDecodeHeap = pWorkHeap;
    if (!isConverted) {
        u32 stride = rows.shape.stride;
        if (stride == 0) stride = rows.shape.GetLinearStride();
        const u32 texelBytes = s_TextureFormatInfos[static_cast<u8>(rows.format)].texelBytes;
        const u32 rowTexels = texelBytes != 0 ? stride / texelBytes : 0u;
        alignment = GetRowAlignment(rowTexels - width);
        pDecodeHeap = pHeap;
    }

    GPUMemAddress decoded = NewBlock(decodedSize, pDecodeHeap);
    if (decoded.pPool == nullptr) {
        ReleaseId(rows);
        return;
    }
    const uintptr_t cpu = reinterpret_cast<uintptr_t>(decoded.pPool->GetCpuAddress());
    if (cpu == 0 || cpu + decoded.offset == 0) {
        ReleaseId(rows);
        return;
    }
    void* pDecoded = reinterpret_cast<void*>(cpu + decoded.offset);
    const nn::image::JpegStatus status = nn::image::DecodeJpeg(&decoder, pDecoded, decodedSize, static_cast<s32>(alignment));
    ScratchHeap& scratch = *s_pScratchHeap;
    if (pWorkHeap == scratch.pHeap) scratch.NotePeak();
    if (status != 0) {
        ReleaseGpuMemory(&decoded);
        ReleaseId(rows);
        return;
    }
    ReleaseId(rows);

    const TextureFormat format = isSrgb ? TextureFormat::R8_G8_B8_A8_UnormSrgb : TextureFormat::R8_G8_B8_A8_Unorm;
    texture.format = format;
    if (isConverted) {
        // (gfx_texture_info_init inlined)
        texture.SetUpShape(DynamicTextureShape::Type_2d, width, height, 1, 1, DynamicTextureShapeFlag::None, 0);
        texture.Place(NewBlock(texture.shape.size, pHeap), 0);
        WriteLevelTexels(&GetRenderManager(), texture, pDecoded, 0);
        ReleaseGpuMemory(&decoded);
    } else {
        texture.SetUpShape(DynamicTextureShape::Type_2d, width, height, 1, 1, DynamicTextureShapeFlag::Linear, 0);
        texture.Place(decoded, 0);
        ounce::HandOverWrittenStorage(texture);   // DEVIATION(texture-storage-handed-over)
        OUNCE_DEVIATION(texture-storage-handed-over);
    }
    texture.FlushCpuCache(0, texture.shape.size);
}

}  // namespace

// (gpu_mem_block_new, gpu_storage_cpu_flush, the releases of the rows' id and the decoded block are inlined in the game)
void InitializeTextureFromJpg(TextureData& texture, sead::Heap* pHeap, const void* pData, u64 size, bool isConverted,
                              sead::Heap* pWorkHeap, bool isSrgb) {
    if (pWorkHeap == nullptr) pWorkHeap = s_pScratchHeap->pHeap;
    HeapMemoryResource resource{engine::pHeapMemoryResourceVirtuals, pWorkHeap};
    nn::image::JpegDecoder decoder;
    nn::image::ConstructJpegDecoder(&decoder, &resource);
    nn::image::SetJpegImageData(&decoder, pData, size);
    nn::image::SetJpegResolutionDenominator(&decoder, 1);
    if (nn::image::AnalyzeJpeg(&decoder) == 0) Decode(decoder, texture, pHeap, isConverted, pWorkHeap, isSrgb);
    nn::image::DestructJpegDecoder(&decoder);
}

// (gfx_texture_info_init is inlined in the game, and for one level texdata_block_alloc)
bool CreateTexture2D(TextureData& texture, sead::Heap* pHeap, u32 alignment, TextureFormat format, u16 width, u16 height, s32 levels,
                     DynamicTextureShapeFlag flags, bool isCleared, bool isLinear) {
    texture.format = format;
    texture.SetUpShape(DynamicTextureShape::Type_2d, width, height, 1, static_cast<u32>(levels), flags, 0);
    const u32 blockAlignment = nn::util::Max(alignment, static_cast<u32>(texture.shape.alignment));
    const bool hasOneLevel = levels == 1;
    u64 secondOffset = 0;
    const bool isCpuCached = isLinear || NN_UTIL_HAS_ANY(flags, DynamicTextureShapeFlag::Linear);
    GPUMemBlockDesc desc = MakeBlockDesc(texture.shape, isCpuCached ? detail::MemoryAttribute::CpuCached : detail::MemoryAttribute::Compressible, pHeap);
    desc.alignment = blockAlignment;
    if (!hasOneLevel) {
        secondOffset = nn::util::AlignUpToMultipleSaturated<u32>(static_cast<u32>(texture.shape.size), blockAlignment);
        desc.size = static_cast<u32>(secondOffset) + texture.shape.secondSize;
    }
    GPUMemAddress place = NewTextureBlock(desc);
    if (place.pPool == nullptr) return false;
    texture.Place(place, 0);
    if (!hasOneLevel) {
        place.offset += secondOffset;
        texture.secondMemory = place;
    }
    if (!isCleared) return true;
    u8* pStorage = texture.GetCpuAddress();
    if (pStorage == nullptr) return true;
    std::memset(pStorage, 0, desc.size);
    ounce::HandOverWrittenStorage(texture);   // DEVIATION(texture-storage-handed-over)
    OUNCE_DEVIATION(texture-storage-handed-over);
    texture.FlushCpuCache(0, texture.shape.size);
    return true;
}

}  // namespace utl

}  // namespace agl
