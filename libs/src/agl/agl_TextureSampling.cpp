#include "agl/agl_TextureSampling.h"
#include "agl/agl_RenderTarget.h"
#include "nn/util/util_MinMax.h"

#include <algorithm>
#include <cstring>

#include "agl/agl_DirtyWord.h"
#include "agl/agl_StageSlots.h"
#include "agl/agl_TextureRegistry.h"
#include "engine/engine_Calls.h"
#include "engine/engine_System.h"
#include "nn/os/os_Atomic.h"
#include "nn/os/os_Mutex.h"
#include "nn/util/util_Hash.h"
#include "nn/gfx/gfx_CommandBuffer.h"
#include "nn/gfx/gfx_Texture.h"

namespace agl {

namespace {

constexpr s32 kNoSampler = -1;

struct Lock {
    explicit Lock(nn::os::MutexType& toLock) : mutex(toLock) { nn::os::LockMutex(&mutex); }
    ~Lock() { nn::os::UnlockMutex(&mutex); }
    Lock(const Lock&) = delete;
    nn::os::MutexType& mutex;
};

u32 GetFrame() { return (static_cast<FrameCounter*>(hr_pFrameCounter))->frame; }

/// An equal sampler, its id given out once more
s32 ShareSampler(RenderManager& manager, const SamplerDesc& desc, u16 hash) {
    const UnusedList<RegisteredSampler>& sorted = manager.sortedSamplers;
    if (sorted.count == 0) return kNoSampler;
    s32 index = 0;
    s32 last = sorted.count - 1;
    while (index < last) {
        const s32 middle = (index + last) >> 1;
        const u16 middleHash = sorted.ppItems[middle]->hash;
        if (middleHash == hash) {
            index = middle;
            break;
        }
        if (hash < middleHash) {
            last = middle - 1;
        } else {
            index = middle + 1;
        }
    }
    for (; index < sorted.count && sorted.ppItems[index]->hash == hash; index++) {
        RegisteredSampler& sampler = *sorted.ppItems[index];
        if (!desc.IsSame(sampler.desc)) continue;
        if (sampler.references++ == 0) {
            sampler.lastFrame = GetFrame();
            manager.usedSamplerCount++;
        }
        return manager.firstSamplerId + static_cast<s32>(&sampler - manager.samplers.pItems);
    }
    return kNoSampler;
}

void MakeSampler(RenderManager& manager, RegisteredSampler& sampler, s32 id) {
    GraphicsDevice& device = GetGraphicsDevice();
    const SamplerDesc& src = sampler.desc;
    nn::gfx::SamplerDesc desc;
    desc.minFilter = src.minFilter + src.mipFilter * 2u;
    desc.magFilter = src.magFilter;
    desc.wrapS = src.wrap[0];
    desc.wrapT = src.wrap[1];
    desc.wrapR = src.wrap[2];
    desc.minLod = src.minLod;
    desc.maxLod = src.maxLod;
    desc.lodBias = src.lodBias;
    desc.compareMode = src.flags & SamplerDesc::Flag_Compare;
    desc.compareFunc = src.compareFunc;
    for (s32 i = 0; i < 4; ++i) desc.borderColor[i] = src.borderColor[i];
    desc.maxAnisotropy = static_cast<f32>(src.maxAnisotropy);
    desc.reductionFilter = src.reductionFilter;
    std::memset(&sampler.nvnSampler, 0, sizeof(sampler.nvnSampler));
    nn::gfx::Sampler::Init(&sampler.nvnSampler, device.pGfxDevice, desc);
    nn::os::AtomicRef<s32>(manager.samplerObjectCount).fetch_add(1);
    const Lock lock(device.samplerPoolMutex);
    nn::gfx::RegisterSampler(&device.samplerPool, id, &sampler.nvnSampler);
}

void SortByHash(UnusedList<RegisteredSampler>& samplers) {
    for (s32 i = 1; i < samplers.count; i++) {
        RegisteredSampler* pSampler = samplers.ppItems[i];
        s32 at = i;
        for (; at > 0 && pSampler->hash < samplers.ppItems[at - 1]->hash; at--) samplers.ppItems[at] = samplers.ppItems[at - 1];
        samplers.ppItems[at] = pSampler;
    }
}

}  // namespace

s32 RegisterSamplerAt(RenderManager& manager, u32 index, const SamplerDesc& desc, u16 hash, const char* pName) {
    RegisteredSampler& sampler = manager.samplers.pItems[index < manager.samplers.count ? index : 0u];
    if (sampler.references != 0) return kNoSampler;
    const s32 id = static_cast<s32>(index) + manager.firstSamplerId;
    sampler.desc = desc;
    sampler.hash = hash;
    sampler.pName = pName;
    sampler.lastFrame = GetFrame();
    if ((sampler.flags & RegisteredSampler::Flag_Made) != 0) {
        nn::gfx::Sampler::Finalize(&sampler.nvnSampler);
        nn::os::AtomicRef<s32>(manager.samplerObjectCount).fetch_sub(1);
    }
    MakeSampler(manager, sampler, id);
    manager.usedSamplerCount++;
    sampler.references++;
    if ((sampler.flags & RegisteredSampler::Flag_Made) == 0) {
        manager.sortedSamplers.Add(&sampler);
        sampler.flags |= RegisteredSampler::Flag_Made;
    }
    SortByHash(manager.sortedSamplers);
    return id;
}

u16 SamplerDesc::GetHash() const {
    constexpr usize kHashedSize = 0x26;   // (the flags are not)
    u8 bytes[sizeof(SamplerDesc)];
    std::memcpy(bytes, this, sizeof(bytes));
    u32 crc = nn::util::Crc32InitialValue;
    for (usize i = 0; i < kHashedSize; i++) crc = nn::util::UpdateCrc32c(crc, bytes[i]);
    return static_cast<u16>(~crc);
}

// sampler_desc_from_nvn
void SamplerDesc::SetFromNvnSampler(const NvnSamplerObject* pNvnSampler) {
    using MinFilter = nn::gfx::NvnMinFilter;
    constexpr u32 kNearestMipmapNearest = nn::util::ToUnderlying(MinFilter::NearestMipmapNearest);   // from here on with mipmaps
    constexpr u32 kNearestMipmapLinear = nn::util::ToUnderlying(MinFilter::NearestMipmapLinear);
    constexpr u32 kCompareRToTexture = nn::util::ToUnderlying(nn::gfx::NvnCompareMode::CompareRToTexture);
    nn::gfx::ResourceBackend& gfx = nn::gfx::GetResourceBackend();
    u32 nvnMin, nvnMag;
    gfx.SamplerGetMinMagFilter(pNvnSampler, &nvnMin, &nvnMag);
    // (linear: NVN's 1, 3 and 5; the nearest ones are 0, 2 and 4)
    minFilter = (nvnMin & ~kNearestMipmapNearest) != 0 && nvnMin != kNearestMipmapLinear;
    magFilter = static_cast<u8>(nvnMag);
    // (0: no mipmaps; 1: the nearest level; 2: between levels)
    mipFilter = nvnMin < kNearestMipmapNearest ? 0 : (nvnMin & ~1u) == kNearestMipmapNearest ? 1 : 2;
    u32 wrapS, wrapT, wrapR;
    gfx.SamplerGetWrapMode(pNvnSampler, &wrapS, &wrapT, &wrapR);
    wrap[0] = static_cast<u8>(wrapS);
    wrap[1] = static_cast<u8>(wrapT);
    wrap[2] = static_cast<u8>(wrapR);
    gfx.SamplerGetLodClamp(pNvnSampler, &minLod, &maxLod);
    lodBias = gfx.SamplerGetLodBias(pNvnSampler);
    u32 compareMode, compareFunction;
    gfx.SamplerGetCompare(pNvnSampler, &compareMode, &compareFunction);
    flags = compareMode == kCompareRToTexture ? Flag_Compare : 0;
    compareFunc = static_cast<u8>(compareFunction);
    gfx.SamplerGetBorderColor(pNvnSampler, borderColor);
    maxAnisotropy = static_cast<u8>(static_cast<s32>(gfx.SamplerGetMaxAnisotropy(pNvnSampler)));
    reductionFilter = static_cast<u8>(gfx.SamplerGetReductionFilter(pNvnSampler));
}

bool SamplerDesc::IsSame(const SamplerDesc& other) const {
    return flags == other.flags && magFilter == other.magFilter && minFilter == other.minFilter && mipFilter == other.mipFilter &&
           std::equal(wrap, wrap + 3, other.wrap) && minLod == other.minLod && maxLod == other.maxLod && lodBias == other.lodBias &&
           maxAnisotropy == other.maxAnisotropy && compareFunc == other.compareFunc && reductionFilter == other.reductionFilter &&
           std::equal(borderColor, borderColor + 4, other.borderColor);
}

u16 RegisterSampler(RenderManager& manager, const SamplerDesc& desc, const char* pName) {
    const u16 hash = desc.GetHash();
    const Lock lock(manager.samplerMutex);
    if ((manager.clearFlags & RenderManager::ClearFlag_ShareSamplers) != 0) {
        const s32 id = ShareSampler(manager, desc, hash);
        if (id != kNoSampler) return static_cast<u16>(id);
    }
    // From the place after the last one, and then from the beginning
    const u16 last = manager.samplerCursor;
    manager.samplerCursor++;
    while (manager.samplerCursor < manager.samplers.count) {
        const s32 id = RegisterSamplerAt(manager, manager.samplerCursor, desc, hash, pName);
        if (id != kNoSampler) return static_cast<u16>(id);
        manager.samplerCursor++;
    }
    manager.samplerCursor = 0;
    while (manager.samplerCursor < last) {
        const s32 id = RegisterSamplerAt(manager, manager.samplerCursor, desc, hash, pName);
        if (id != kNoSampler) return static_cast<u16>(id);
        manager.samplerCursor++;
    }
    return static_cast<u16>(kNoSampler);
}

void ReleaseSampler(s16& samplerId) {
    if (samplerId == kNoSampler) return;
    RenderManager& manager = GetRenderManager();
    {
        const Lock lock(manager.samplerMutex);
        const s32 index = samplerId - manager.firstSamplerId;
        if (index >= 0) {
            RegisteredSampler& sampler = manager.samplers.pItems[static_cast<u32>(index) < manager.samplers.count ? index : 0];
            if (sampler.references != 0 && sampler.references-- == 1) manager.usedSamplerCount--;
        }
    }
    samplerId = kNoSampler;
}

void TextureSamplerData::Update(u32 bits) {
    if ((bits & DirtyBits_Sampler) != 0) {
        const s32 id = RegisterSampler(GetRenderManager(), desc, nullptr);
        ReleaseSampler(samplerId);
        samplerId = static_cast<s16>(id);
    }
    if ((bits & Dirty_Texture) == 0) return;
    if ((flags & Flag_Swizzle) != 0) {
        NvnTextureViewObject view = {};
        nn::gfx::TextureView::SetDefaults(&view);
        nn::gfx::TextureView::SetSwizzle(&view, static_cast<nn::gfx::NvnTextureSwizzle>(viewSwizzle[0]),
                                         static_cast<nn::gfx::NvnTextureSwizzle>(viewSwizzle[1]),
                                         static_cast<nn::gfx::NvnTextureSwizzle>(viewSwizzle[2]),
                                         static_cast<nn::gfx::NvnTextureSwizzle>(viewSwizzle[3]));
        Reregister(&view, false);
        flags |= Flag_SwizzleRegistered;
    } else if ((flags & Flag_SwizzleRegistered) != 0) {
        Reregister(nullptr, false);
        flags &= static_cast<u8>(~Flag_SwizzleRegistered);
    }
}

bool TextureSamplerData::Refresh(u32& dirtyWord, TextureSamplerData& sampler) {
    return UpdateDirty(dirtyWord, [&](u32 bits) { sampler.Update(bits); });
}

u64 TextureSamplerData::GetHandle() const {
    return nn::gfx::GetTextureHandle(GetGraphicsDevice().pGfxDevice, textureId, samplerId);
}

void TextureSamplerData::InitializeState() {
    constexpr u8 kLinear = 1;
    constexpr u8 kMipLinear = 2;
    constexpr u8 kClamp = 7;
    memory.offset = secondMemory.offset = registeredMemory.offset = 0;
    memory.poolSerial = secondMemory.poolSerial = registeredMemory.poolSerial = 0;
    memory.pPool = secondMemory.pPool = registeredMemory.pPool = nullptr;
    memory.pBlock = secondMemory.pBlock = registeredMemory.pBlock = nullptr;
    shape = {};
    registeredShape = {};
    textureId = NoTexture;
    format = TextureFormat::Invalid;
    maxLevels = 1;
    state = 0;
    for (f32& channel : desc.borderColor) channel = 0.0f;
    desc.borderColor[3] = 1.0f;
    desc.minLod = 0.0f;
    desc.maxLod = 15.0f;
    desc.lodBias = 0.0f;
    desc.magFilter = desc.minFilter = kLinear;
    desc.mipFilter = kMipLinear;
    for (u8& wrap : desc.wrap) wrap = kClamp;
    desc.maxAnisotropy = 1;
    desc.compareFunc = 1;
    desc.reductionFilter = 0;
    desc.flags = 0;
    for (u8 i = 0; i < 4; i++) viewSwizzle[i] = static_cast<u8>(i + 2);
    dirty = 0xff;
    flags = 0;
    samplerId = NoSampler;
}

void TextureSamplerData::Initialize(const TextureData& texture) {
    InitializeState();
    Show(texture);
}

void TextureSamplerData::Show(const TextureData& texture) {
    TextureData::Show(texture);
    dirty |= Dirty_Texture;
}

// (gpu_mem_block_new, gpu_storage_cpu_flush, texture_sampler_set and the local texture's end are inlined in the game)
void TextureSamplerData::CreateRgba16Float(sead::Heap* pHeap, u16 width, u16 height) {
    constexpr u8 kSwizzle_Rgba[4] = {static_cast<u8>(nn::gfx::NvnTextureSwizzle::R), static_cast<u8>(nn::gfx::NvnTextureSwizzle::G),
                                     static_cast<u8>(nn::gfx::NvnTextureSwizzle::B), static_cast<u8>(nn::gfx::NvnTextureSwizzle::A)};
    constexpr u32 kMemoryKind = 8;
    TextureData texture;
    texture.shape.depth = 1;
    texture.shape.nvnFormat = static_cast<u16>(nn::gfx::NvnFormat::Rgba16f);
    for (s32 i = 0; i < 4; i++) texture.shape.swizzle[i] = kSwizzle_Rgba[i];
    const u32 levels = DynamicTextureShape::CountLevels(width, height);
    texture.maxLevels = static_cast<u8>(levels);
    texture.format = TextureFormat::R16_G16_B16_A16_Float;
    texture.state = 0;
    texture.shape.samples = 0;
    texture.shape.levels = static_cast<u8>(levels) != 0;   // (the game stores whether there are levels)
    texture.shape.type = DynamicTextureShape::Type_2d;
    texture.shape.width = width;
    texture.shape.height = height;
    MeasureTexture(texture.shape);

    GPUMemBlockDesc desc;
    desc.size = texture.shape.size;
    desc.pHeap = pHeap;
    desc.alignment = static_cast<u32>(texture.shape.alignment);
    desc.kind = kMemoryKind;
    desc.pName = engine::pUnknownName;
    texture.Place(NewGPUMemBlock(desc), 0);
    texture.FlushCpuCache(0, texture.shape.size);
    Show(texture);
    if (texture.textureId != NoTexture) UnregisterTexture(GetRenderManager(), texture.textureId);
}

namespace {

/// The engine's table of them ([g_84ca2d50])
struct PrimitiveTextures {
    u8 unk00[8] = {};
    TextureSamplerData* pTextures[static_cast<s32>(PrimitiveTexture::Count)] = {};   // +0x08
};
static_assert(NN_OFFSETOF(PrimitiveTextures, pTextures) == 0x8);

}  // namespace

TextureSamplerData* GetPrimitiveTexture(PrimitiveTexture texture) {
    const auto* pTextures = static_cast<const PrimitiveTextures*>(hr_pSystemTextures);
    return pTextures != nullptr ? pTextures->pTextures[static_cast<s32>(texture)] : nullptr;
}

void TextureSamplerData::ShowDefault() {
    if (const TextureSamplerData* pBlack = GetPrimitiveTexture(PrimitiveTexture::Black2D); pBlack != nullptr) Show(*pBlack);
}

void TextureImage::Show(const TextureData& texture, u32 newLevel, u32 newLayer) {
    TextureData::Show(texture);
    dirty |= Dirty_Texture;
    if (newLayer != layer) {
        dirty |= Dirty_Layer;
        layer = static_cast<u16>(newLayer);
    }
    if (newLevel != level) {
        dirty |= Dirty_Level;
        level = static_cast<u8>(newLevel);
    }
}

void TargetData::InitializeColor(const TextureData& newTexture, u32 newLevel, u32 newLayer) {
    Initialize(engine::pColorTargetVirtuals + kVirtualTableHeader, newLevel, newLayer);
    Show(newTexture, newLevel, newLayer);
}

void TargetData::Initialize(const void* pNewVirtuals, u32 newLevel, u32 newLayer) {
    constexpr u32 kZcullAlignment = 0x800;
    pVirtuals = pNewVirtuals;
    for (GPUMemAddress* pAddress : {&texture.memory, &texture.secondMemory, &texture.registeredMemory}) {
        pAddress->offset = 0;
        pAddress->poolSerial = 0;
        pAddress->pPool = nullptr;
        pAddress->pBlock = nullptr;
    }
    texture.shape = {};
    texture.registeredShape = {};
    texture.textureId = TextureData::NoTexture;
    texture.format = TextureFormat::Invalid;
    texture.maxLevels = 1;
    texture.state = 0;
    dirty = 0xff;
    layer = static_cast<u16>(newLayer);
    level = static_cast<u8>(newLevel);
    flags = 0;
    zcullSize = 0;
    zcullAlignment = kZcullAlignment;
    zcullMemory.offset = 0;
    zcullMemory.poolSerial = 0;
    zcullMemory.pPool = nullptr;
    zcullMemory.pBlock = nullptr;
}

void TargetData::SetZcullMemory(const GPUMemAddress& newMemory) {
    const GPUMemAddress& old = zcullMemory;
    if (newMemory.pPool == old.pPool && newMemory.offset == old.offset && newMemory.poolSerial == old.poolSerial) return;
    zcullMemory = newMemory;
    dirty |= Dirty_Zcull;
}

void RenderTarget::Show(const TextureData& newTexture, u32 newLevel, u32 newLayer) {
    texture.Show(newTexture);
    dirty |= Dirty_Texture;
    if (newLayer != layer) {
        dirty |= Dirty_Layer;
        layer = static_cast<u16>(newLayer);
    }
    if (newLevel != level) {
        dirty |= Dirty_Level;
        level = static_cast<u8>(newLevel);
    }

    TellTextureChanged();
}

void RenderTarget::TellTextureChanged() {
    if (static_cast<const RenderTargetColor*>(this)->HasOwnTextureChanged()) {
        const bool isMultisample = texture.shape.type == DynamicTextureShape::Type_2dMultisample;
        flags = static_cast<u8>((flags & ~Flag_Multisample) | (isMultisample ? Flag_Multisample : 0));
    } else if (static_cast<const RenderTargetDepth*>(this)->HasOwnTextureChanged()) {
        static_cast<RenderTargetDepth*>(this)->MeasureZcull();
    } else {
        engine::Fatal("a render target of an unknown class");   // DEVIATION(engine-classes-known-only)
    }
}

bool BindImage(TextureImage& image, DrawHolder& holder, u32 location, s32 firstSlot) {
    if (location == LocationWord::kNone) return false;
    UpdateDirty(image.dirty, [&](u32) {
        const DynamicTextureShape& shape = image.shape;
        const bool isCube = shape.type == DynamicTextureShape::Type_Cube || shape.type == DynamicTextureShape::Type_CubeArray;
        const bool isLayered = isCube || shape.type == DynamicTextureShape::Type_2dArray ||
                               shape.type == DynamicTextureShape::Type_2dMultisampleArray;
        NvnTextureViewObject view = {};
        nn::gfx::TextureView::SetDefaults(&view);
        if (isCube) nn::gfx::TextureView::SetTarget(&view, nn::gfx::NvnTextureTarget::Target2dArray);
        nn::gfx::TextureView::SetLevels(&view, image.level, 1);
        if (shape.type != DynamicTextureShape::Type_3d) {
            nn::gfx::TextureView::SetLayers(&view, image.layer, isLayered ? shape.depth : nn::util::Max<s32>(shape.depth, 1));
        }
        image.Reregister(&view, false);
        image.imageId = image.textureId;
    });
    if (image.textureId == TextureData::NoTexture) return false;
    const u64 handle = nn::gfx::GetImageHandle(GetGraphicsDevice().pGfxDevice, image.imageId);
    nn::gfx::CommandBuffer cmd(holder.pCommands);
    ForEachStage(location, [&](agl::ShaderStage stage, s32 slot) {
        cmd.BindImage(static_cast<u32>(stage), firstSlot + slot, handle);
    });
    return true;
}

void SystemTextureTable::Write(u32 table) {
    constexpr usize kHandleCount = 128;
    bool isWritten[kHandleCount] = {};
    Table& target = pTables[table < tableCount ? table : 0u];
    u64* pHandles = target.ppCopies[target.currentCopy < target.copyCount ? target.currentCopy : 0];
    for (s32 i = 0; i < TextureCount; i++) {
        const Slot& slot = slots[i];
        if (slot.index < 0) continue;
        if (isWritten[slot.index] && (slot.flags & Slot::Flag_Fallback) != 0) continue;
        TextureSamplerData& sampler = *pSamplers[i];
        sampler.Refresh();
        if (sampler.HasIds()) pHandles[slot.index] = sampler.GetHandle();
        isWritten[slot.index] = true;
    }
    target.flags |= Table::Flag_Written;
}

}  // namespace agl
