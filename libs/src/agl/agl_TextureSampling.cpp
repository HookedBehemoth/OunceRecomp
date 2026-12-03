#include "agl/agl_TextureSampling.h"

#include <algorithm>
#include <atomic>
#include <cstring>

#include "agl/agl_DirtyWord.h"
#include "agl/agl_StageSlots.h"
#include "agl/agl_TextureRegistry.h"
#include "engine/engine_Calls.h"
#include "nn/util/util_Hash.h"
#include "nvn/nvn_Procs.h"

namespace agl {

namespace {

constexpr s32 kNoSampler = -1;
constexpr u32 kTarget_2dArray = 4;

const nvn::Procs& Nvn() { return nvn::GetProcs(); }

struct Lock {
    explicit Lock(nn::os::MutexType& toLock) : mutex(toLock) { engine::GetCalls().lock_mutex(&mutex); }
    ~Lock() { engine::GetCalls().unlock_mutex(&mutex); }
    Lock(const Lock&) = delete;
    nn::os::MutexType& mutex;
};

struct TextureView {
    u32 words[4] = {};
};

u32 GetFrame() { return (*static_cast<FrameCounter**>(engine::GetAddresses().pFrameCounter))->frame; }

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
        return manager.firstSamplerId + static_cast<s32>(&sampler - manager.pSamplers);
    }
    return kNoSampler;
}

void MakeSampler(RenderManager& manager, RegisteredSampler& sampler, s32 id) {
    const nvn::Procs& nvn = Nvn();
    GraphicsDevice& device = GetGraphicsDevice();
    const SamplerDesc& desc = sampler.desc;
    u8 builder[0x80] = {};
    nvn.SamplerBuilderSetDevice(builder, device.pNvnDevice);
    nvn.SamplerBuilderSetDefaults(builder);
    nvn.SamplerBuilderSetMinMagFilter(builder, desc.minFilter + desc.mipFilter * 2u, desc.magFilter);
    nvn.SamplerBuilderSetWrapMode(builder, desc.wrap[0], desc.wrap[1], desc.wrap[2]);
    nvn.SamplerBuilderSetLodClamp(builder, desc.minLod, desc.maxLod);
    nvn.SamplerBuilderSetLodBias(builder, desc.lodBias);
    nvn.SamplerBuilderSetCompare(builder, desc.flags & SamplerDesc::Flag_Compare, desc.compareFunc);
    nvn.SamplerBuilderSetBorderColor(builder, desc.borderColor);
    nvn.SamplerBuilderSetMaxAnisotropy(builder, static_cast<f32>(desc.maxAnisotropy));
    nvn.SamplerBuilderSetReductionFilter(builder, desc.reductionFilter);
    std::memset(sampler.nvnSampler, 0, sizeof(sampler.nvnSampler));
    nvn.SamplerInitialize(sampler.nvnSampler, builder);
    std::atomic_ref<s32>(manager.samplerObjectCount).fetch_add(1);
    const Lock lock(device.samplerPoolMutex);
    nvn.SamplerPoolRegisterSampler(device.samplerPool, id, sampler.nvnSampler);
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
    RegisteredSampler& sampler = manager.pSamplers[index < manager.samplerCount ? index : 0u];
    if (sampler.references != 0) return kNoSampler;
    const s32 id = static_cast<s32>(index) + manager.firstSamplerId;
    sampler.desc = desc;
    sampler.hash = hash;
    sampler.pName = pName;
    sampler.lastFrame = GetFrame();
    if ((sampler.flags & RegisteredSampler::Flag_Made) != 0) {
        Nvn().SamplerFinalize(sampler.nvnSampler);
        std::atomic_ref<s32>(manager.samplerObjectCount).fetch_sub(1);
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

bool SamplerDesc::IsSame(const SamplerDesc& other) const {
    return flags == other.flags && magFilter == other.magFilter && minFilter == other.minFilter && mipFilter == other.mipFilter &&
           std::equal(wrap, wrap + 3, other.wrap) && minLod == other.minLod && maxLod == other.maxLod && lodBias == other.lodBias &&
           maxAnisotropy == other.maxAnisotropy && compareFunc == other.compareFunc && reductionFilter == other.reductionFilter &&
           std::equal(borderColor, borderColor + 4, other.borderColor);
}

s32 RegisterSampler(RenderManager& manager, const SamplerDesc& desc, const char* pName) {
    const u16 hash = desc.GetHash();
    const Lock lock(manager.samplerMutex);
    if ((manager.clearFlags & RenderManager::ClearFlag_ShareSamplers) != 0) {
        const s32 id = ShareSampler(manager, desc, hash);
        if (id != kNoSampler) return id;
    }
    // From the place after the last one, and then from the beginning
    const u16 last = manager.samplerCursor;
    manager.samplerCursor++;
    while (manager.samplerCursor < manager.samplerCount) {
        const s32 id = RegisterSamplerAt(manager, manager.samplerCursor, desc, hash, pName);
        if (id != kNoSampler) return id;
        manager.samplerCursor++;
    }
    manager.samplerCursor = 0;
    while (manager.samplerCursor < last) {
        const s32 id = RegisterSamplerAt(manager, manager.samplerCursor, desc, hash, pName);
        if (id != kNoSampler) return id;
        manager.samplerCursor++;
    }
    return kNoSampler;
}

void ReleaseSampler(s16& samplerId) {
    if (samplerId == kNoSampler) return;
    RenderManager& manager = GetRenderManager();
    {
        const Lock lock(manager.samplerMutex);
        const s32 index = samplerId - manager.firstSamplerId;
        if (index >= 0) {
            RegisteredSampler& sampler = manager.pSamplers[static_cast<u32>(index) < manager.samplerCount ? index : 0];
            if (sampler.references != 0 && sampler.references-- == 1) manager.usedSamplerCount--;
        }
    }
    samplerId = kNoSampler;
}

void TextureSamplerData::Update(u32 bits, bool isInTable) {
    if ((bits & DirtyBits_Sampler) != 0) {
        const s32 id = RegisterSampler(GetRenderManager(), desc, nullptr);
        ReleaseSampler(samplerId);
        samplerId = static_cast<s16>(id);
    }
    if ((bits & Dirty_Texture) == 0) return;
    if ((flags & Flag_Swizzle) != 0) {
        TextureView view;
        Nvn().TextureViewSetDefaults(&view);
        Nvn().TextureViewSetSwizzle(&view, viewSwizzle[0], viewSwizzle[1], viewSwizzle[2], viewSwizzle[3]);
        const bool isKept = isInTable && engine::GetCalls().table_texture_is_current(this, &view) != 0;
        if (!isKept) {
            Reregister(&view, false);
            if (isInTable) engine::GetCalls().table_texture_registered(this, &view);
        }
        flags |= Flag_SwizzleRegistered;
    } else if ((flags & Flag_SwizzleRegistered) != 0) {
        Reregister(nullptr, false);
        flags &= static_cast<u8>(~Flag_SwizzleRegistered);
    }
}

bool TextureSamplerData::Refresh(bool isInTable) {
    return UpdateDirty(dirty, [&](u32 bits) { Update(bits, isInTable); });
}

u64 TextureSamplerData::GetHandle() const {
    return Nvn().DeviceGetTextureHandle(GetGraphicsDevice().pNvnDevice, textureId, samplerId);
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
    format = 0;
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

void TextureSamplerData::Show(const RegisteredTextureData& texture) {
    RegisteredTextureData::Show(texture);
    dirty |= Dirty_Texture;
}

void TextureSamplerData::ShowDefault() {
    struct Textures {
        u8 unk00[0x18] = {};
        const RegisteredTextureData* pBlack = nullptr;
    };
    const auto* pTextures = *static_cast<const Textures* const*>(engine::GetAddresses().pPrimitiveTextures);
    if (pTextures != nullptr) Show(*pTextures->pBlack);
}

void TextureImage::Show(const RegisteredTextureData& texture, u32 newLevel, u32 newLayer) {
    RegisteredTextureData::Show(texture);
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
    texture.textureId = RegisteredTextureData::NoTexture;
    texture.format = 0;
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

void TargetData::Show(const RegisteredTextureData& newTexture, u32 newLevel, u32 newLayer) {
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

    constexpr usize kVirtual_TextureChanged = 0x10 / 8;
    void* pCode = engine::GetVirtual(this, kVirtual_TextureChanged);
    if (pCode == engine::GetAddresses().pColorTextureChanged) {
        const bool isMultisample = texture.shape.type == DynamicTextureShape::Type_2dMultisample;
        flags = static_cast<u8>((flags & ~Flag_Multisample) | (isMultisample ? Flag_Multisample : 0));
    } else if (pCode == engine::GetAddresses().pDepthTextureChanged) {
        constexpr u32 kDeviceInfo_ZcullAlignment = 0x36;
        s32 alignment = 0;
        Nvn().DeviceGetInteger(GetGraphicsDevice().pNvnDevice, kDeviceInfo_ZcullAlignment, &alignment);
        zcullAlignment = static_cast<u32>(alignment);
        TextureBuilder builder;
        SetUpBuilder(builder, texture.shape);
        zcullSize = static_cast<u32>(Nvn().TextureBuilderGetZCullStorageSize(&builder));
    } else {
        engine::GetCalls().render_target_update(pCode, this);
    }
}

bool BindImage(DrawHolder& holder, TextureImage& image, u32 location, s32 firstSlot) {
    if (location == LocationWord::kNone) return false;
    UpdateDirty(image.dirty, [&](u32) {
        const DynamicTextureShape& shape = image.shape;
        const bool isCube = shape.type == DynamicTextureShape::Type_Cube || shape.type == DynamicTextureShape::Type_CubeArray;
        const bool isLayered = isCube || shape.type == DynamicTextureShape::Type_2dArray ||
                               shape.type == DynamicTextureShape::Type_2dMultisampleArray;
        TextureView view;
        Nvn().TextureViewSetDefaults(&view);
        if (isCube) Nvn().TextureViewSetTarget(&view, kTarget_2dArray);
        Nvn().TextureViewSetLevels(&view, image.level, 1);
        if (shape.type != DynamicTextureShape::Type_3d) {
            Nvn().TextureViewSetLayers(&view, image.layer, isLayered ? shape.depth : std::max<s32>(shape.depth, 1));
        }
        image.Reregister(&view, false);
        image.imageId = image.textureId;
    });
    if (image.textureId == RegisteredTextureData::NoTexture) return false;
    const u64 handle = Nvn().DeviceGetImageHandle(GetGraphicsDevice().pNvnDevice, image.imageId);
    ForEachStage(location, [&](nvn::ShaderStage stage, s32 slot) {
        Nvn().CommandBufferBindImage(holder.pCommands, static_cast<u32>(stage), firstSlot + slot, handle);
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
        sampler.Refresh(true);
        if (sampler.HasIds()) pHandles[slot.index] = sampler.GetHandle();
        isWritten[slot.index] = true;
    }
    target.flags |= Table::Flag_Written;
}

}  // namespace agl
