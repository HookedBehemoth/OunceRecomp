#include "agl/agl_TextureRegistry.h"

#include <algorithm>
#include <atomic>
#include <cstring>

#include "engine/engine_Calls.h"
#include "engine/engine_System.h"
#include "nvn/nvn_Procs.h"

namespace agl {

namespace {

constexpr s32 kNoTexture = -1;
constexpr s32 kFreeSlot = -1;
constexpr u32 kFormatCount = 95;
constexpr u32 kDeviceInfo_LinearAlignment = 0x39;
constexpr u32 kNvnFormat_FirstDepth = 0x32;
constexpr u32 kNvnFormat_DepthCount = 5;
constexpr u32 kNvnTextureFlag_Compressible = 1u << 3;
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

const nvn::Procs& Nvn() { return nvn::GetProcs(); }

struct Lock {
    explicit Lock(nn::os::MutexType& toLock) : mutex(toLock) { engine::LockMutex(&mutex); }
    ~Lock() { engine::UnlockMutex(&mutex); }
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
    const auto* pNvnFormats = static_cast<const u32*>(engine::GetAddresses().pNvnFormats);
    const auto* pInfos = static_cast<const TextureFormatInfo*>(engine::GetAddresses().pFormatInfos);
    const u32* pEnd = pNvnFormats + kFormatCount;
    const u32* pFound = std::find(pNvnFormats, pEnd, shape.nvnFormat);
    const u32 format = pFound != pEnd ? static_cast<u32>(pFound - pNvnFormats) : 0u;
    s32 alignment = 0;
    Nvn().DeviceGetInteger(GetGraphicsDevice().pNvnDevice, kDeviceInfo_LinearAlignment, &alignment);
    const u32 size = pInfos[format].texelBytes * shape.width + static_cast<u32>(alignment) - 1;
    return size & (0u - static_cast<u32>(alignment));
}

bool TakeSlot(RegisteredTexture& texture) {
    s32 expected = kFreeSlot;
    return std::atomic_ref<s32>(texture.references).compare_exchange_strong(expected, 1);
}

/// The index of a slot that was free; -1: all are taken
s64 FindSlot(RenderManager& manager) {
    const auto next = [&] { return std::atomic_ref<u32>(manager.textureCursor).fetch_add(1) & (manager.textureCount - 1); };
    const u32 first = next();
    u32 index = first;
    do {
        if (TakeSlot(manager.pTextures[index < manager.textureCount ? index : 0u])) return index;
        index = next();
    } while (index != first);
    return -1;
}

void FinalizeObject(RenderManager& manager, TextureObject& object) {
    Nvn().TextureFinalize(object.nvnTexture);
    std::atomic_ref<s32>(manager.textureObjectCount).fetch_sub(1);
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
    const Lock lock(manager.textureMutex);
    DrainReleasedTextures(manager, manager.otherReleasedList & 1u);
    return result;
}

void ResetUseRecord(const RenderManager& manager, const TextureObject& object) {
    detail::MemoryPool& pool = *manager.pUsePool;
    u64 offset = object.useIndex * sizeof(UseRecord);
    if (const detail::MemoryPoolHeap* pHeap = pool.GetHeap()) {
        offset += static_cast<u64>(manager.pUseMemory - static_cast<const u8*>(pHeap->GetStorage()));
    }
    constexpr u64 kCacheLine = 0x40;
    constexpr u64 kUsedSize = 0x10;
    const u64 begin = offset & ~(kCacheLine - 1);
    const u64 end = (offset + kUsedSize + kCacheLine - 1) & ~(kCacheLine - 1);
    const auto isCached = [&] { return (Nvn().MemoryPoolGetFlags(&pool) & nvn::MemoryPoolFlags_CpuCached) != 0; };
    if (isCached()) Nvn().MemoryPoolInvalidateMappedRange(&pool, static_cast<s64>(begin), end - begin);
    auto& record = *reinterpret_cast<UseRecord*>(static_cast<u8*>(pool.GetCpuAddress()) + offset);
    record.value = 1;
    record.unk08 = 0;
    if (isCached()) Nvn().MemoryPoolFlushMappedRange(&pool, static_cast<s64>(begin), end - begin);
}

/// A texture object made over the memory, and its id; -1: none is left
s32 RegisterNewTexture(RenderManager& manager, const GPUMemAddress& memory, const DynamicTextureShape& shape, const void* pView,
                       const char* pName) {
    TextureHandle* pHandle = TakeTextureHandle(manager, kNoTexture);
    if (pHandle == nullptr) return kNoTexture;
    TextureBuilder builder;
    SetUpBuilder(builder, shape);
    Nvn().TextureBuilderSetStorage(&builder, const_cast<detail::MemoryPool*>(memory.pPool), static_cast<s64>(memory.offset));
    Nvn().TextureBuilderGetStorageSize(&builder);   // (not used)
    TextureObject& object = *pHandle->pObject;
    std::memset(object.nvnTexture, 0, sizeof(object.nvnTexture));
    Nvn().TextureInitialize(object.nvnTexture, &builder);
    std::atomic_ref<s32>(manager.textureObjectCount).fetch_add(1);

    const s32 id = RegisterTexture(manager, object.nvnTexture, pView, pName);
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
s32 RegisterAgain(RenderManager& manager, s32 id, const void* pView) {
    TextureHandle* pHandle = TakeTextureHandle(manager, id);
    if (pHandle == nullptr) return kNoTexture;
    const s32 newId = RegisterTexture(manager, pHandle->pObject->nvnTexture, pView, nullptr);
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
    if (std::atomic_ref<s32>(texture.references).fetch_sub(1) != 1) return;
    std::atomic_ref<s32>(manager.registeredCount).fetch_sub(1);
    const Lock lock(manager.textureMutex);
    manager.releasedTextures[manager.releasedList < 2 ? manager.releasedList : 0].Add(&texture);
}

}  // namespace

bool RegisteredTextureData::IsRegistered(const GPUMemAddress& withMemory) const {
    return registeredMemory.pPool == withMemory.pPool && registeredMemory.offset == withMemory.offset &&
           registeredMemory.poolSerial == withMemory.poolSerial && shape.IsSame(registeredShape);
}

bool RegisteredTextureData::IsCompressible() const {
    constexpr u8 kFirstBlockFormat = 0x30;
    constexpr u8 kEndBlockFormat = 0x5a;
    const bool isBlockFormat = format >= kFirstBlockFormat && format < kEndBlockFormat;
    return (shape.flags & DynamicTextureShape::Flag_Compressible) != 0 && format != 0 && !isBlockFormat;
}

void RegisteredTextureData::Unregister() {
    ReleaseTexture(GetRenderManager(), textureId);
    textureId = NoTexture;
    registeredMemory.offset = 0;
    registeredMemory.pPool = nullptr;
    registeredMemory.pBlock = nullptr;
    registeredShape = {};
}

void RegisteredTextureData::Reregister(const void* pView, bool isForced) {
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

u32 RegisteredTextureData::GetWidth() const { return std::max<u32>(shape.width, 1); }

u32 RegisteredTextureData::GetHeight() const {
    constexpr u16 kType_1dArray = 3;
    const u32 least = shape.type == kType_1dArray ? shape.height : 1;
    return std::max<u32>(shape.height, least);
}

void RegisteredTextureData::Show(const RegisteredTextureData& texture) {
    RenderManager& manager = GetRenderManager();
    memory = texture.memory;
    secondMemory = texture.secondMemory;
    shape = texture.shape;
    if (textureId != NoTexture) Unregister();
    textureId = texture.textureId;
    registeredMemory = texture.registeredMemory;
    registeredShape = texture.registeredShape;
    if (textureId != NoTexture) {
        std::atomic_ref<s32> references(manager.GetTexture(textureId).references);
        if (references.fetch_add(1) == 0) {   // (it was given up: registered again)
            references.store(0);
            textureId = RegisterTextureView(manager, registeredMemory, registeredShape, nullptr, "countup");
        }
    }
    format = texture.format;
    maxLevels = texture.maxLevels;
    state = texture.state;
}

s32 RegisterTextureView(RenderManager& manager, const GPUMemAddress& memory, const DynamicTextureShape& shape, const void* pView,
                        const char* pName) {
    return RegisterNewTexture(manager, memory, shape, pView, pName);
}

void SetUpBuilder(TextureBuilder& builder, const DynamicTextureShape& shape) {
    const nvn::Procs& nvn = Nvn();
    nvn.TextureBuilderSetDevice(&builder, GetGraphicsDevice().pNvnDevice);
    nvn.TextureBuilderSetDefaults(&builder);
    nvn.TextureBuilderSetTarget(&builder, shape.type);
    nvn.TextureBuilderSetWidth(&builder, shape.width);
    nvn.TextureBuilderSetHeight(&builder, shape.height);
    nvn.TextureBuilderSetDepth(&builder, shape.depth);
    nvn.TextureBuilderSetLevels(&builder, shape.levels);
    nvn.TextureBuilderSetFormat(&builder, shape.nvnFormat);
    nvn.TextureBuilderSetSwizzle(&builder, shape.swizzle[0], shape.swizzle[1], shape.swizzle[2], shape.swizzle[3]);
    nvn.TextureBuilderSetSamples(&builder, shape.samples);
    nvn.TextureBuilderSetDepthStencilMode(&builder, 0);

    u32 flags = 0;
    if ((shape.flags & DynamicTextureShape::Flag_Linear) != 0) {
        const u32 stride = shape.stride != 0 ? shape.stride : GetLinearStride(shape);
        nvn.TextureBuilderSetStride(&builder, static_cast<s32>(stride));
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
    nvn.TextureBuilderSetFlags(&builder, flags);
}

void MeasureTexture(DynamicTextureShape& shape) {
    TextureBuilder builder;
    SetUpBuilder(builder, shape);
    shape.size = Nvn().TextureBuilderGetStorageSize(&builder);
    shape.alignment = static_cast<s32>(Nvn().TextureBuilderGetStorageAlignment(&builder));
    if ((GetRenderManager().barrierFlags & RenderManager::BarrierFlag_ReadBuilderFlags) != 0) {
        Nvn().TextureBuilderGetFlags(&builder);   // (not used)
    }
    if ((shape.flags & DynamicTextureShape::Flag_Linear) != 0) shape.stride = static_cast<u16>(GetLinearStride(shape));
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
        std::atomic_ref<s32>(texture.references).compare_exchange_strong(expected, kFreeSlot);
    }
    released.count = 0;
}

void ReleaseTextureHandle(RenderManager& manager, TextureHandle& handle) {
    TextureObject* pObject = handle.pObject;
    if (std::atomic_ref<s32>(pObject->references).fetch_sub(1) == 1) {
        FinalizeObject(manager, *pObject);
        manager.unusedObjects.Add(pObject);
    }
    handle.pObject = nullptr;
    manager.unusedHandles.Add(&handle);
}

TextureHandle* TakeTextureHandle(RenderManager& manager, s32 id) {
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
    std::atomic_ref<s32>(pObject->references).fetch_add(1);
    pHandle->pObject = pObject;
    return pHandle;
}

s32 RegisterTexture(RenderManager& manager, const void* pNvnTexture, const void* pView, const char* pName) {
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
    texture.lastFrame = (*static_cast<FrameCounter**>(engine::GetAddresses().pFrameCounter))->frame;
    const s32 id = static_cast<s32>(index) + manager.firstTextureId;

    GraphicsDevice& device = GetGraphicsDevice();
    {
        const Lock lock(device.texturePoolMutex);
        Nvn().TexturePoolRegisterTexture(device.texturePool, id, pNvnTexture, pView);
    }
    texture.pNvnTexture = pNvnTexture;
    texture.flags = (Nvn().TextureGetFlags(pNvnTexture) & kNvnTextureFlag_Compressible) != 0 ? RegisteredTexture::Flag_ClearAtUse : 0u;
    std::atomic_ref<s32>(manager.registeredCount).fetch_add(1);
    return id;
}

void ClearTextureAtUse(RenderManager& manager, DrawHolder& holder, const DynamicTexture& texture, const f32 (&color)[4]) {
    if ((manager.clearFlags & RenderManager::ClearFlag_AtUse) == 0) return;
    RegisteredTexture& registered = manager.GetTexture(texture.textureId);
    if ((registered.flags & RegisteredTexture::Flag_ClearAtUse) != 0) registered.flags |= RegisteredTexture::Flag_Used;

    struct Region {
        s32 x, y, z;
        u32 width, height, depth;
    };
    const auto atLeastOne = [](u16 size) { return static_cast<u32>(size < 1 ? 1 : size); };
    const DynamicTextureShape& shape = texture.shape;
    const bool isLayered = shape.type == DynamicTextureShape::Type_2dArray || shape.type == DynamicTextureShape::Type_2dMultisampleArray ||
                           shape.type == DynamicTextureShape::Type_Cube || shape.type == DynamicTextureShape::Type_CubeArray;
    const Region region{0, 0, 0, atLeastOne(shape.width),
                        shape.type == DynamicTextureShape::Type_1dArray ? shape.height : atLeastOne(shape.height),
                        isLayered ? shape.depth : atLeastOne(shape.depth)};
    Nvn().CommandBufferClearTexture(holder.pCommands, registered.pNvnTexture, nullptr, &region, color, kClearAllChannels);
}

}  // namespace agl
