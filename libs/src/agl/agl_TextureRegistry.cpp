#include "agl/agl_TextureRegistry.h"
#include "nn/util/util_MinMax.h"

#include <algorithm>
#include <cstring>

#include "engine/engine_Calls.h"
#include "engine/engine_System.h"
#include "nn/os/os_Atomic.h"
#include "nn/os/os_Mutex.h"
#include "nn/gfx/gfx_MemoryPool.h"
#include "nn/gfx/gfx_CommandBuffer.h"
#include "nn/gfx/gfx_Texture.h"
#include "nn/gfx/gfx_Enum.h"
#include "nn/gfx/gfx_Device.h"
#include "nn/gfx/gfx_ResourceBackend.h"
#include "nn/os/os_Tick.h"
#include "sead/sead_SafeString.h"
#include "nn/mem/mem_AlignedAllocate.h"
#include "nn/util/util_BitUtil.h"

extern "C" const agl::TextureFormatInfo hr_pFormatInfos[];

namespace agl {

namespace {

constexpr s32 kNoTexture = -1;
constexpr s32 kFreeSlot = -1;
constexpr u32 kFormatCount = 95;
constexpr u32 kDeviceInfo_LinearAlignment = 0x39;
constexpr u32 kNvnFormat_FirstDepth = 0x32;
constexpr u32 kNvnFormat_DepthCount = 5;
constexpr u32 kClearAllChannels = 0xf;

namespace BuilderFlag {
constexpr u32 Unk1 = 1u << 1;
constexpr u32 Unk2 = 1u << 2;
constexpr u32 Compressible = 1u << 3;
constexpr u32 Unk5 = 1u << 5;
constexpr u32 Linear = 1u << 6;
constexpr u32 Unk7 = 1u << 7;
constexpr u32 Unk9 = 1u << 9;
constexpr u32 Unk10 = 1u << 10;
}  // namespace BuilderFlag

struct Lock {
    explicit Lock(nn::os::MutexType& toLock) : mutex(toLock) { nn::os::LockMutex(&mutex); }
    ~Lock() { nn::os::UnlockMutex(&mutex); }
    Lock(const Lock&) = delete;
    nn::os::MutexType& mutex;
};

template <typename T>
T* TakeUnused(nn::os::MutexType& mutex, UnusedList<T>& list) {
    const Lock lock(mutex);
    return list.count > 0 ? list.ppItems[--list.count] : nullptr;
}

/// The stride a linear texture's rows need
u32 GetLinearStride(const DynamicTextureShape& shape) {
    const auto* pNvnFormats = engine::pNvnFormats;
    const auto* pInfos = hr_pFormatInfos;
    const u32* pEnd = pNvnFormats + kFormatCount;
    const u32* pFound = std::find(pNvnFormats, pEnd, shape.nvnFormat);
    const u32 format = pFound != pEnd ? static_cast<u32>(pFound - pNvnFormats) : 0u;
    const u32 alignment = nn::gfx::GetResourceBackend().GetDeviceInteger(GetGraphicsDevice().pGfxDevice, kDeviceInfo_LinearAlignment);
    const u32 size = pInfos[format].texelBytes * shape.width + alignment - 1;
    return nn::util::AlignDown(size, alignment);
}

bool TakeSlot(RegisteredTexture& texture) {
    s32 expected = kFreeSlot;
    return nn::os::AtomicRef<s32>(texture.references).compare_exchange_strong(expected, 1);
}

/// The index of a slot that was free; -1: all are taken
s64 FindSlot(RenderManager& manager) {
    const auto next = [&] { return nn::os::AtomicRef<u32>(manager.textureCursor).fetch_add(1) & (manager.textureCount - 1); };
    const u32 first = next();
    u32 index = first;
    do {
        if (TakeSlot(manager.pTextures[index < manager.textureCount ? index : 0u])) return index;
        index = next();
    } while (index != first);
    return -1;
}

/// tryOnce(), after releases of the manager's lists in turn; the last result when all fail
template <typename F>
auto TryWithReleases(RenderManager& manager, F&& tryOnce) {
    auto result = tryOnce();
    if (result.isFound) return result;
    for (const bool isOther : {false, true}) {
        {
            const Lock lock(manager.textureMutex);
            DrainReleasedTextures(manager, (manager.otherReleasedList ^ (isOther ? 1u : 0u)) & 1u);
        }
        result = tryOnce();
        if (result.isFound) return result;
    }
    {
        const Lock lock(manager.textureMutex);
        DrainReleasedTextures(manager, manager.otherReleasedList & 1u);
    }
    LogTextureObjects(manager, false);
    return result;
}

void ResetUseRecord(const RenderManager& manager, const TextureObject& object) {
    detail::MemoryPool& pool = *manager.useMemory.GetMemoryPool();
    u64 offset = object.useIndex * sizeof(UseRecord);
    if (const detail::MemoryPoolHeap* pHeap = pool.GetHeap()) {
        offset += static_cast<u64>(static_cast<const u8*>(manager.useMemory.GetMemory()) -
                                   static_cast<const u8*>(pHeap->GetStorage()));
    }
    constexpr u64 kCacheLine = 0x40;
    constexpr u64 kUsedSize = 0x10;
    const u64 begin = nn::util::AlignDown(offset, kCacheLine);
    const u64 end = nn::util::AlignUp(offset + kUsedSize, kCacheLine);
    const auto isCached = [&] { return NN_UTIL_HAS_ANY(nn::gfx::MemoryPool::GetFlags(pool.GetNvnMemoryPool()), nn::gfx::NvnMemoryPoolFlags::CpuCached); };
    if (isCached()) nn::gfx::MemoryPool::InvalidateMappedRange(pool.GetNvnMemoryPool(), static_cast<s64>(begin), end - begin);
    auto& record = *reinterpret_cast<UseRecord*>(static_cast<u8*>(pool.GetCpuAddress()) + offset);
    record.value = 1;
    record.unk08 = 0;
    if (isCached()) nn::gfx::MemoryPool::FlushMappedRange(pool.GetNvnMemoryPool(), static_cast<s64>(begin), end - begin);
}

/// A texture object made over the memory, and its id; -1: none is left
s32 RegisterNewTexture(RenderManager& manager, const GPUMemAddress& memory, const DynamicTextureShape& shape, const NvnTextureViewObject* pView,
                       const char* pName) {
    TextureHandle* pHandle = TakeTextureHandle(manager, kNoTexture);
    if (pHandle == nullptr) return kNoTexture;
    const nn::gfx::TextureDesc desc = MakeTextureDesc(shape);
    TextureObject& object = *pHandle->pObject;
    std::memset(&object.nvnTexture, 0, sizeof(object.nvnTexture));
    nn::gfx::Texture::Init(&object.nvnTexture, GetGraphicsDevice().pGfxDevice, desc,
                           const_cast<detail::MemoryPool*>(memory.pPool)->GetNvnMemoryPool(), static_cast<s64>(memory.offset));
    nn::os::AtomicRef<s32>(manager.textureObjectCount).fetch_add(1);

    const s32 id = RegisterTexture(manager, &object.nvnTexture, pView, pName);
    if (id == kNoTexture) {
        const Lock lock(manager.textureMutex);
        ReleaseTextureHandle(manager, *pHandle);
        return kNoTexture;
    }
    RegisteredTexture& texture = manager.GetTexture(id);
    texture.pHandle = pHandle;
    if ((texture.flags & RegisteredTexture::Flag_ClearAtUse) != 0) ResetUseRecord(manager, object);
    return id;
}

/// Another id for a registered texture, seen through the view; -1: none is left
s32 RegisterAgain(RenderManager& manager, s32 id, const NvnTextureViewObject* pView) {
    TextureHandle* pHandle = TakeTextureHandle(manager, id);
    if (pHandle == nullptr) return kNoTexture;
    const s32 newId = RegisterTexture(manager, &pHandle->pObject->nvnTexture, pView, nullptr);
    if (newId == kNoTexture) {
        const Lock lock(manager.textureMutex);
        ReleaseTextureHandle(manager, *pHandle);
        return kNoTexture;
    }
    manager.GetTexture(newId).pHandle = pHandle;
    return newId;
}

void ReleaseTexture(RenderManager& manager, s32 id) {
    RegisteredTexture& texture = manager.GetTexture(id);
    if (nn::os::AtomicRef<s32>(texture.references).fetch_sub(1) != 1) return;
    nn::os::AtomicRef<s32>(manager.registeredCount).fetch_sub(1);
    const Lock lock(manager.textureMutex);
    manager.releasedTextures[manager.releasedList < 2 ? manager.releasedList : 0].Add(&texture);
}

}  // namespace

void UnregisterTexture(RenderManager& manager, s32 id) { ReleaseTexture(manager, id); }

bool TextureData::IsRegistered(const GPUMemAddress& withMemory) const {
    return registeredMemory.pPool == withMemory.pPool && registeredMemory.offset == withMemory.offset &&
           registeredMemory.poolSerial == withMemory.poolSerial && shape.IsSame(registeredShape);
}

bool TextureData::IsCompressible() const {
    return (shape.flags & DynamicTextureShape::Flag_Compressible) != 0 && format != TextureFormat::Invalid &&
           !IsCompressed(format);
}

void TextureData::Unregister() {
    ReleaseTexture(GetRenderManager(), textureId);
    textureId = NoTexture;
    registeredMemory.offset = 0;
    registeredMemory.pPool = nullptr;
    registeredMemory.pBlock = nullptr;
    registeredShape = {};
}

void TextureData::Reregister(const NvnTextureViewObject* pView, bool isForced) {
    RenderManager& manager = GetRenderManager();
    if (memory.pPool == nullptr) {
        if (textureId != NoTexture) Unregister();
        return;
    }
    if (textureId != NoTexture && IsRegistered(memory) && !(isForced && IsCompressible())) {
        if (pView == nullptr) return;
        const s32 oldId = textureId;
        textureId = RegisterAgain(manager, oldId, pView);
        ReleaseTexture(manager, oldId);
        return;
    }
    if (textureId != NoTexture) Unregister();
    textureId = RegisterNewTexture(manager, memory, shape, pView, nullptr);
    registeredMemory = memory;
    registeredShape = shape;
}

u32 TextureData::GetWidth() const { return nn::util::Max<u32>(shape.width, 1); }

u32 TextureData::GetHeight() const {
    constexpr u16 kType_1dArray = 3;
    const u32 least = shape.type == kType_1dArray ? shape.height : 1;
    return nn::util::Max<u32>(shape.height, least);
}

// (the second memory through a copy of its place, as the game passes it)
void TextureData::InvalidateCpuCache(u64 offset, u64 size) const {
    detail::InvalidateCpuCache(memory.pPool, memory.offset + offset, size);
    if (secondMemory.pPool != nullptr) secondMemory.InvalidateCpuCache(shape.secondSize);
}

void TextureData::FlushCpuCache(u64 offset, u64 size) const {
    detail::FlushCpuCache(memory.pPool, memory.offset + offset, size);
    if (secondMemory.pPool != nullptr) secondMemory.FlushCpuCache(shape.secondSize);
}

void TextureData::Show(const TextureData& texture) {
    RenderManager& manager = GetRenderManager();
    memory = texture.memory;
    secondMemory = texture.secondMemory;
    shape = texture.shape;
    if (textureId != NoTexture) Unregister();
    textureId = texture.textureId;
    registeredMemory = texture.registeredMemory;
    registeredShape = texture.registeredShape;
    if (textureId != NoTexture) {
        nn::os::AtomicRef<s32> references(manager.GetTexture(textureId).references);
        if (references.fetch_add(1) == 0) {   // (it was given up: registered again)
            references.store(0);
            textureId = RegisterTextureView(manager, registeredMemory, registeredShape, nullptr, "countup");
        }
    }
    format = texture.format;
    maxLevels = texture.maxLevels;
    state = texture.state;
}

s32 RegisterTextureView(RenderManager& manager, const GPUMemAddress& memory, const DynamicTextureShape& shape, const NvnTextureViewObject* pView,
                        const char* pName) {
    return RegisterNewTexture(manager, memory, shape, pView, pName);
}

nn::gfx::TextureDesc MakeTextureDesc(const DynamicTextureShape& shape) {
    nn::gfx::TextureDesc desc;
    desc.target = shape.type;
    desc.width = shape.width;
    desc.height = shape.height;
    desc.depth = shape.depth;
    desc.levels = shape.levels;
    desc.format = shape.nvnFormat;
    desc.hasSwizzle = true;
    desc.swizzle[0] = shape.swizzle[0];
    desc.swizzle[1] = shape.swizzle[1];
    desc.swizzle[2] = shape.swizzle[2];
    desc.swizzle[3] = shape.swizzle[3];
    desc.samples = shape.samples;
    desc.depthStencilMode = 0;

    u32 flags = 0;
    if ((shape.flags & DynamicTextureShape::Flag_Linear) != 0) {
        const u32 stride = shape.stride != 0 ? shape.stride : GetLinearStride(shape);
        desc.stride = static_cast<s64>(stride);
        flags |= BuilderFlag::Linear;
    }
    if ((shape.flags & DynamicTextureShape::Flag_Unk2) != 0) flags |= BuilderFlag::Unk9;
    if ((shape.flags & DynamicTextureShape::Flag_Unk3) != 0) flags |= BuilderFlag::Unk1;
    if ((shape.flags & DynamicTextureShape::Flag_Unk4) != 0) flags |= BuilderFlag::Unk5;
    if ((shape.flags & DynamicTextureShape::Flag_Unk5) != 0) flags |= BuilderFlag::Unk2;
    if ((shape.flags & DynamicTextureShape::Flag_Unk7) != 0) flags |= BuilderFlag::Unk10;
    const bool isDepth = shape.nvnFormat - kNvnFormat_FirstDepth < kNvnFormat_DepthCount;
    if (isDepth || (shape.flags & DynamicTextureShape::Flag_Compressible) != 0) flags |= BuilderFlag::Compressible;
    if (isDepth && (GetRenderManager().optionFlags & RenderManager::OptionFlag_DepthUnk10) != 0) flags |= BuilderFlag::Unk7;
    desc.flags = flags;
    return desc;
}

void MeasureTexture(DynamicTextureShape& shape) {
    const nn::gfx::TextureDesc desc = MakeTextureDesc(shape);
    u64 size = 0;
    u64 align = 0;
    u32 builderFlags = 0;
    const bool readFlags = (GetRenderManager().barrierFlags & RenderManager::BarrierFlag_ReadBuilderFlags) != 0;
    nn::gfx::Texture::CalcSizes(GetGraphicsDevice().pGfxDevice, desc, &size, &align, nullptr,
                                readFlags ? &builderFlags : nullptr);
    shape.size = size;
    shape.alignment = static_cast<s32>(align);
    if ((shape.flags & DynamicTextureShape::Flag_Linear) != 0) shape.stride = static_cast<u16>(GetLinearStride(shape));
}

void LogTextureObjects(RenderManager& manager, bool isFiltered) {
    const s64 count = static_cast<s32>(manager.textureCount);
    nn::gfx::ResourceBackend& backend = nn::gfx::GetResourceBackend();
    for (s64 i = 0; i < count; ++i) {
        const RegisteredTexture& texture = manager.pTextures[i];
        if (texture.references < 1) continue;
        const sead::SafeString name(texture.pName != nullptr ? texture.pName : "untitled");
        if (isFiltered) {
            manager.pLogFilter[manager.logFilterSize - 1] = '\0';
            if (name.findIndex(sead::SafeString(manager.pLogFilter)) == -1) continue;
        }
        if (texture.pNvnTexture == nullptr) continue;
        // (its format's agl index, agl_format_index_from_nvn, a table search: the stripped log drops it as the rest)
        backend.TextureGetFormat(texture.pNvnTexture);
        backend.TextureGetWidth(texture.pNvnTexture);
        backend.TextureGetHeight(texture.pNvnTexture);
    }
}

void DrainReleasedTextures(RenderManager& manager, u32 list) {
    const Lock lock(manager.textureMutex);
    UnusedList<RegisteredTexture>& released = manager.releasedTextures[list < 2 ? list : 0];
    for (s32 i = 0; i < released.count; i++) {
        RegisteredTexture& texture = *released.ppItems[i];
        if (texture.pHandle != nullptr) {
            ReleaseTextureHandle(manager, *texture.pHandle);
            texture.pHandle = nullptr;
        }
        s32 expected = 0;
        nn::os::AtomicRef<s32>(texture.references).compare_exchange_strong(expected, kFreeSlot);
    }
    released.count = 0;
}

// texture_object_finalize
void FinalizeTextureObject(RenderManager& manager, TextureObject& object) {
    nn::gfx::Texture::Finalize(&object.nvnTexture);
    nn::os::AtomicRef<s32>(manager.textureObjectCount).fetch_sub(1, nn::os::MemoryOrder_Relaxed);
}

// texture_handle_object_release
void ReleaseHandleObject(TextureHandle& handle, UnusedList<TextureObject>& unusedObjects) {
    if (nn::os::AtomicRef<s32>(handle.pObject->references).fetch_sub(1, nn::os::MemoryOrder_Relaxed) == 1) {
        FinalizeTextureObject(GetRenderManager(), *handle.pObject);
        unusedObjects.Add(handle.pObject);
    }
    handle.pObject = nullptr;
}

void ReleaseTextureHandle(RenderManager& manager, TextureHandle& handle) {
    ReleaseHandleObject(handle, manager.unusedObjects);
    manager.unusedHandles.Add(&handle);
}

void FillTextureBuilder(const DynamicTextureShape& shape, NvnTextureBuilderObject* pBuilder) {
    nn::gfx::GetResourceBackend().TextureBuilderFill(pBuilder, GetGraphicsDevice().pGfxDevice, MakeTextureDesc(shape));
}

TextureHandle* TakeTextureHandle(RenderManager& manager, const s32& id) {
    struct Result {
        TextureHandle* pHandle;
        bool isFound;
    };
    TextureHandle* pHandle = TryWithReleases(manager, [&] {
        TextureHandle* pUnused = TakeUnused(manager.textureMutex, manager.unusedHandles);
        return Result{pUnused, pUnused != nullptr};
    }).pHandle;
    if (pHandle == nullptr) return nullptr;
    TextureObject* pObject = id == kNoTexture ? TakeUnused(manager.textureMutex, manager.unusedObjects)
                                              : manager.GetTexture(id).pHandle->pObject;
    nn::os::AtomicRef<s32>(pObject->references).fetch_add(1);
    pHandle->pObject = pObject;
    return pHandle;
}

s32 RegisterTexture(RenderManager& manager, const NvnTextureObject* pNvnTexture, const NvnTextureViewObject* pView, const char* pName) {
    struct Result {
        s64 index;
        bool isFound;
    };
    const s64 index = TryWithReleases(manager, [&] {
        const s64 found = FindSlot(manager);
        return Result{found, found >= 0};
    }).index;
    if (index < 0) return kNoTexture;

    RegisteredTexture& texture = manager.pTextures[index < manager.textureCount ? index : 0];
    texture.pName = pName;
    texture.pHandle = nullptr;
    texture.pNvnTexture = nullptr;
    // (a slot registered again in the frame it was registered: the log)
    const u32 frame = (static_cast<FrameCounter*>(hr_pFrameCounter))->frame;
    if (frame == texture.lastFrame) LogTextureObjects(manager, false);
    texture.lastFrame = frame;
    const s32 id = static_cast<s32>(index) + manager.firstTextureId;

    GraphicsDevice& device = GetGraphicsDevice();
    {
        const Lock lock(device.texturePoolMutex);
        nn::gfx::RegisterTexture(&device.texturePool, id, pNvnTexture, pView);
    }
    texture.pNvnTexture = pNvnTexture;
    texture.flags = NN_UTIL_HAS_ANY(nn::gfx::Texture::GetFlags(pNvnTexture), nn::gfx::NvnTextureFlags::Compressible) ? RegisteredTexture::Flag_ClearAtUse : 0u;
    nn::os::AtomicRef<s32>(manager.registeredCount).fetch_add(1);
    return id;
}

void ClearTextureAtUse(RenderManager& manager, DrawHolder& holder, const DynamicTexture& texture, const f32 (&color)[4]) {
    if ((manager.clearFlags & RenderManager::ClearFlag_AtUse) == 0) return;
    RegisteredTexture& registered = manager.GetTexture(texture.textureId);
    if ((registered.flags & RegisteredTexture::Flag_ClearAtUse) != 0) registered.flags |= RegisteredTexture::Flag_Used;

    const auto atLeastOne = [](u16 size) { return static_cast<u32>(size < 1 ? 1 : size); };
    const DynamicTextureShape& shape = texture.shape;
    const bool isLayered = shape.type == DynamicTextureShape::Type_2dArray || shape.type == DynamicTextureShape::Type_2dMultisampleArray ||
                           shape.type == DynamicTextureShape::Type_Cube || shape.type == DynamicTextureShape::Type_CubeArray;
    const nn::gfx::CopyRegion region{0, 0, 0, static_cast<s32>(atLeastOne(shape.width)),
                                     static_cast<s32>(shape.type == DynamicTextureShape::Type_1dArray ? shape.height : atLeastOne(shape.height)),
                                     static_cast<s32>(isLayered ? shape.depth : atLeastOne(shape.depth))};
    nn::gfx::CommandBuffer(holder.pCommands).ClearTexture(registered.pNvnTexture, nullptr, &region, color, kClearAllChannels);
}

// desc_pools_create
void GraphicsDevice::CreateDescriptorPools(void* pHeap) {
    constexpr u32 kDeviceInfo_TextureDescriptorSize = 0xf;
    constexpr u32 kDeviceInfo_SamplerDescriptorSize = 0x10;
    constexpr u32 kDeviceInfo_ReservedTextureDescriptors = 0x11;
    constexpr u32 kDeviceInfo_ReservedSamplerDescriptors = 0x12;
    constexpr nn::gfx::NvnMemoryPoolFlags kDescriptorPoolFlags =
        nn::gfx::NvnMemoryPoolFlags::CpuUncached | nn::gfx::NvnMemoryPoolFlags::GpuCached;
    constexpr u32 kPage = 0x1000;
    constexpr u32 kMinFilter_LinearMipmapNearest = 3;
    constexpr u32 kMagFilter_Linear = 1;

    auto* pDevice = static_cast<nn::gfx::Device*>(engine::heap_alloc(sizeof(nn::gfx::Device), pHeap, 8));
    std::memset(pDevice, 0, sizeof(nn::gfx::Device));
    pGfxDevice = pDevice;
    pDevice->pNvnDevice = pNvnDevice;
    pDevice->isInitialized = true;
    pDevice->features = nn::gfx::GetDeviceFeatures(pNvnDevice);

    nn::gfx::ResourceBackend& gfx = nn::gfx::GetResourceBackend();
    s32 textureSize, samplerSize, reservedTextures, reservedSamplers;
    gfx.NvnDeviceGetInteger(pNvnDevice, kDeviceInfo_TextureDescriptorSize, &textureSize);
    gfx.NvnDeviceGetInteger(pNvnDevice, kDeviceInfo_SamplerDescriptorSize, &samplerSize);
    gfx.NvnDeviceGetInteger(pNvnDevice, kDeviceInfo_ReservedTextureDescriptors, &reservedTextures);
    gfx.NvnDeviceGetInteger(pNvnDevice, kDeviceInfo_ReservedSamplerDescriptors, &reservedSamplers);
    pDescriptorPool = static_cast<NvnMemoryPoolObject*>(engine::heap_alloc(sizeof(NvnMemoryPoolObject), pHeap, 8));
    // (whole pages, rounded up in 32 bits; the last page's start where that would wrap)
    const u32 size = static_cast<u32>(samplerSize) * static_cast<u32>(samplerCount) +
               static_cast<u32>(textureSize) * static_cast<u32>(textureCount);
    const nn::mem::AlignedAllocation storage = engine::AlignedAllocate(pHeap, size, kPage);
    NvnObjectStorage<NvnMemoryPoolBuilderObject, 0x100> builder;   // (its defaults fill it)
    gfx.MemoryPoolBuilderSet(&builder.object, pNvnDevice, kDescriptorPoolFlags, storage.pMemory, storage.size);
    engine::BeginPoolRole(engine::PoolRole::Host, "desc_pools_create");
    gfx.MemoryPoolInitialize(pDescriptorPool, &builder.object);
    engine::EndPoolRole();
    gfx.SamplerPoolInitialize(&samplerPool, pDescriptorPool, 0, samplerCount);
    gfx.TexturePoolInitialize(&texturePool, pDescriptorPool, static_cast<s64>(samplerSize) * samplerCount, textureCount);
    nextSamplerId = reservedSamplers;
    nextTextureId = reservedTextures;
    // (the game reads the tick and keeps nothing of it)
    nn::os::GetSystemTick();
    gfx.SamplerInitFiltered(&defaultSampler, pNvnDevice, kMinFilter_LinearMipmapNearest, kMagFilter_Linear);
    nn::os::LockMutex(&samplerPoolMutex);
    defaultSamplerId = nn::os::AtomicRef<s32>(nextSamplerId).fetch_add(1, nn::os::MemoryOrder_Relaxed);
    gfx.RegisterSampler(&samplerPool, defaultSamplerId, &defaultSampler);
    nn::os::UnlockMutex(&samplerPoolMutex);
}

}  // namespace agl
