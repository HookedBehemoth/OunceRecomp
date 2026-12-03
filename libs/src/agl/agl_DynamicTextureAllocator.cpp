#include "agl/agl_DynamicTextureAllocator.h"

#include <algorithm>
#include <atomic>
#include <cstring>

#include "agl/agl_TextureRegistry.h"
#include "engine/engine_Calls.h"
#include "nn/util/util_Hash.h"
#include "nvn/nvn_Enum.h"
#include "nvn/nvn_Procs.h"

namespace agl {

namespace {

constexpr u64 kLargePage = 0x10000;
constexpr s16 kNoClass = -1;
constexpr s32 kBarrierOnReuse = 0x101;
constexpr u8 kFormat_FirstCompressed = 0x30;
constexpr u8 kFormat_EndCompressed = 0x5a;
constexpr u8 kFormat_FirstDepth = 0x5a;
constexpr u8 kFormat_EndDepth = 0x5f;
constexpr usize kVirtual_HeapAllocate = 0x30 / 8;
constexpr u32 kRecordFlags = 4;
constexpr u32 kRecordFlag_VirtualPools = 1u << 8;

const nvn::Procs& Nvn() { return nvn::GetProcs(); }

u64 AlignUp(u64 value, s32 alignment) {
    const u64 size = static_cast<u64>(static_cast<s64>(alignment));
    return (value + size - 1) & (u64{0} - size);
}

struct Lock {
    explicit Lock(nn::os::MutexType& toLock) : mutex(toLock) { engine::GetCalls().lock_mutex(&mutex); }
    ~Lock() { engine::GetCalls().unlock_mutex(&mutex); }
    Lock(const Lock&) = delete;
    nn::os::MutexType& mutex;
};

/// The last of a list taken off it; null: empty
template <typename T>
T* PopBack(sead::OffsetList<T>& list) {
    if (static_cast<s32>(list.count) < 1) return nullptr;
    T* pItem = list.itemOf(list.head.prev);
    list.erase(pItem);
    return pItem;
}

template <typename T>
T* GetFirst(const sead::OffsetList<T>& list) {
    if (static_cast<s32>(list.count) < 1) return nullptr;
    return const_cast<sead::OffsetList<T>&>(list).itemOf(list.head.next);
}

template <typename T>
T* GetLast(const sead::OffsetList<T>& list) {
    if (static_cast<s32>(list.count) < 1) return nullptr;
    return const_cast<sead::OffsetList<T>&>(list).itemOf(list.head.prev);
}

template <typename T>
T* GetNext(sead::OffsetList<T>& list, T& item) {
    sead::ListNode* pNode = list.nodeOf(&item)->next;
    return pNode != &list.head ? list.itemOf(pNode) : nullptr;
}

template <typename T>
T* GetPrev(sead::OffsetList<T>& list, T& item) {
    sead::ListNode* pNode = list.nodeOf(&item)->prev;
    return pNode != &list.head ? list.itemOf(pNode) : nullptr;
}

template <typename T>
void InsertBefore(sead::OffsetList<T>& list, T& item, T& next) {
    list.nodeOf(&item)->insertBefore(*list.nodeOf(&next));
    list.count++;
}

template <typename T>
void InsertAfter(sead::OffsetList<T>& list, T& item, T& previous) {
    list.nodeOf(&item)->insertAfter(*list.nodeOf(&previous));
    list.count++;
}

bool IsCompressedFormat(u8 format) { return format >= kFormat_FirstCompressed && format < kFormat_EndCompressed; }
bool IsDepthFormat(u8 format) { return format >= kFormat_FirstDepth && format < kFormat_EndDepth; }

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

}  // namespace

u64 DynamicTexturePool::GetOffset() const {
    const detail::MemoryPoolHeap* pHeap = pPool->GetHeap();
    if (pHeap == nullptr) return 0;
    return static_cast<u64>(pMemory - static_cast<const u8*>(pHeap->GetStorage()));
}

u64 DynamicTextureArena::GetLastFreeOffset() const {
    const DynamicTextureBlock* pBlock = GetLast(free);
    return pBlock != nullptr ? pBlock->address.offset : 0;
}

u64 DynamicTextureArena::GetFirstFreeEnd() const {
    const DynamicTextureBlock* pBlock = GetFirst(free);
    return pBlock != nullptr ? pBlock->address.offset + pBlock->size : 0;
}

DynamicTextureBlock* DynamicTextureArena::Allocate(const TextureStorage& storage, const char* pName, GPUMemAddress* pExtra) {
    if (pPool == nullptr) return nullptr;
    for (DynamicTextureBlock* pBlock = GetFirst(free); pBlock != nullptr; pBlock = GetNext(free, *pBlock)) {
        if (Take(*pBlock, storage, pName, pExtra, false)) return pBlock;
    }
    return nullptr;
}

DynamicTextureBlock* DynamicTextureArena::AllocateFromEnd(const TextureStorage& storage, const char* pName, GPUMemAddress* pExtra) {
    if (pPool == nullptr) return nullptr;
    for (DynamicTextureBlock* pBlock = GetLast(free); pBlock != nullptr; pBlock = GetPrev(free, *pBlock)) {
        if (Take(*pBlock, storage, pName, pExtra, true)) return pBlock;
    }
    return nullptr;
}

bool DynamicTextureArena::Take(DynamicTextureBlock& block, const TextureStorage& storage, const char* pName, GPUMemAddress* pExtra,
                               bool isFromEnd) {
    u64 size = storage.totalSize;
    if ((flags & Flag_LargePages) != 0) size = (size + kLargePage - 1) & ~(kLargePage - 1);
    if (size > block.size) return false;
    if (size < block.size) {
        DynamicTextureBlock* pRest = PopBack(spare);
        if (pRest == nullptr) engine::GetCalls().fatal("agl::DynamicTextureArena: no spare block");
        pRest->size = block.size - size;
        pRest->address = block.address;
        if (isFromEnd) {
            block.address.offset += pRest->size;
            InsertBefore(free, *pRest, block);
        } else {
            pRest->address.offset += size;
            InsertAfter(free, *pRest, block);
        }
    }
    block.size = size;
    block.ownMemory.offset = 0;
    block.ownMemory.pPool = nullptr;
    block.ownMemory.pBlock = nullptr;
    block.pName = pName;
    PlaceTexture(block, storage, pExtra, isFromEnd);
    block.unk9c = storage.unk00;

    free.erase(&block);
    used.pushBack(&block);
    usedSize += block.size;
    if (usedSize > peakSize) peakSize = usedSize;
    FindReuse(block);
    return true;
}

void DynamicTextureArena::PlaceTexture(DynamicTextureBlock& block, const TextureStorage& storage, GPUMemAddress* pExtra, bool isFromEnd) {
    GPUMemAddress place = block.address;
    if (pClassPools != nullptr && pClassPools->count > 0) {
        block.storageClass = kNoClass;
        for (s32 i = 0; i < pClassPools->count; i++) {
            const ClassPool& item = pClassPools->pItems[i];
            if (item.storageClass != storage.storageClass) continue;
            block.storageClass = item.storageClass;
            const DynamicTexturePool* pClassPool = item.pPool;
            if (pClassPool->size != 0) {
                place.pPool = pClassPool->pPool;
                place.pBlock = reinterpret_cast<const GPUMemBlockBase*>(pClassPool);
                place.poolSerial = 0;
                if (pClassPool->pPool != nullptr) {
                    place.offset += pClassPool->GetOffset();
                    place.poolSerial = pClassPool->pPool->GetSerial();
                }
            }
            break;
        }
        block.kind = storage.kind;
    }
    block.memory = place;
    block.memory.offset = AlignUp(place.offset, storage.alignment);
    if (!isFromEnd) {
        block.memory.offset = engine::GetCalls().place_dynamic_texture(place.pPool, &block, block.memory.offset, storage.alignment);
    }
    u64 end = block.memory.offset + storage.size;
    block.secondMemory.offset = 0;
    block.secondMemory.pPool = nullptr;
    block.secondMemory.pBlock = nullptr;
    if (storage.secondSize != 0) {
        end = AlignUp(end, storage.alignment);
        block.secondMemory = place;
        block.secondMemory.offset = end;
    }
    if (pExtra != nullptr && storage.extraSize != 0) {
        *pExtra = place;
        pExtra->offset = AlignUp(end, storage.extraAlignment);   // (the second part's size is not counted, as in the game)
    }
}

/// What the block's memory was before
void DynamicTextureArena::FindReuse(DynamicTextureBlock& block) const {
    if (block.ownMemory.pPool != nullptr) {
        block.isReusedOtherwise = 1;
        return;
    }
    block.isReusedOtherwise = 0;
    block.isReusedAsOtherKind = 0;
    const u64 begin = block.address.offset;
    const u64 end = begin + block.size;
    for (const DynamicTextureUse* pUse : uses) {
        const bool isOverlap = (pUse->begin <= begin && begin < pUse->end) || (pUse->begin < end && end <= pUse->end) ||
                               (begin <= pUse->begin && pUse->end <= end);
        if (!isOverlap) continue;
        if (pUse->storageClass != block.storageClass || pUse->unk24 != block.unk9c) block.isReusedOtherwise = 1;
        if (pUse->kind != block.kind) block.isReusedAsOtherKind = 1;
    }
}

void DynamicTextureArena::RemoveUse(DynamicTextureUse& use) {
    uses.erase(&use);
    spareUses.pushBack(&use);
}

void DynamicTextureArena::RecordUse(const DynamicTextureBlock& block) {
    DynamicTextureUse* pUse = PopBack(spareUses);
    if (pUse == nullptr) return;
    pUse->begin = block.address.offset;
    pUse->end = block.address.offset + block.size;
    pUse->storageClass = block.storageClass;
    pUse->kind = block.kind;
    pUse->unk24 = block.unk9c;

    DynamicTextureUse* pNext = GetFirst(uses);
    while (pNext != nullptr && pNext->begin < pUse->begin) pNext = GetNext(uses, *pNext);
    while (pNext != nullptr && pNext->end <= pUse->end) {
        DynamicTextureUse* pAfter = GetNext(uses, *pNext);
        RemoveUse(*pNext);
        pNext = pAfter;
    }
    if (pNext != nullptr) {
        if (pNext->begin < pUse->end) pNext->begin = pUse->end;
        InsertBefore(uses, *pUse, *pNext);
    } else {
        uses.pushBack(pUse);
    }
    DynamicTextureUse* pPrevious = GetPrev(uses, *pUse);
    if (pPrevious != nullptr && pUse->begin < pPrevious->end) pPrevious->end = pUse->begin;
}

void DynamicTextureArena::RemoveFree(DynamicTextureBlock& block) {
    free.erase(&block);
    spare.pushBack(&block);
}

void DynamicTextureArena::Free(DynamicTextureBlock& block) {
    usedSize -= block.size;
    if (block.ownMemory.pPool != nullptr) {
        engine::GetCalls().gpu_memory_release(&block.ownMemory);
    } else {
        RecordUse(block);
    }
    used.erase(&block);

    const u64 end = block.address.offset + block.size;
    DynamicTextureBlock* pNext = GetFirst(free);
    while (pNext != nullptr && pNext->address.offset < end) pNext = GetNext(free, *pNext);
    if (pNext != nullptr) {
        InsertBefore(free, block, *pNext);
        if (pNext->address.offset == end) {
            block.size += pNext->size;
            RemoveFree(*pNext);
        }
    } else {
        free.pushBack(&block);
    }
    DynamicTextureBlock* pPrevious = GetPrev(free, block);
    if (pPrevious != nullptr && pPrevious->address.offset + pPrevious->size == block.address.offset) {
        block.address = pPrevious->address;
        block.size += pPrevious->size;
        RemoveFree(*pPrevious);
    }
}

bool DynamicTextureShape::IsSame(const DynamicTextureShape& other) const {
    return width == other.width && height == other.height && depth == other.depth && nvnFormat == other.nvnFormat &&
           samples == other.samples && levels == other.levels && type == other.type && flags == other.flags &&
           std::memcmp(swizzle, other.swizzle, sizeof(swizzle)) == 0;
}

bool DynamicTextureKey::IsSame(const DynamicTextureKey& other) const {
    return hash == other.hash && format == other.format && type == other.type && width == other.width && height == other.height &&
           samples == other.samples && depth == other.depth && mipLevels == other.mipLevels && flags == other.flags;
}

bool DynamicTexture::IsRegistered(const GPUMemAddress& withMemory) const {
    return registeredMemory.pPool == withMemory.pPool && registeredMemory.offset == withMemory.offset &&
           registeredMemory.poolSerial == withMemory.poolSerial && shape.IsSame(registeredShape);
}

void DynamicTexture::Unregister() {
    RenderManager& manager = GetRenderManager();
    RegisteredTexture& texture = manager.GetTexture(textureId);
    if (std::atomic_ref<s32>(texture.references).fetch_sub(1) == 1) {
        std::atomic_ref<s32>(manager.registeredCount).fetch_sub(1);
        const Lock lock(manager.textureMutex);
        manager.releasedTextures[manager.releasedList < 2 ? manager.releasedList : 0].Add(&texture);
    }
    textureId = NoTexture;
    registeredMemory.offset = 0;
    registeredMemory.pPool = nullptr;
    registeredMemory.pBlock = nullptr;
    registeredShape = {};
}

void DynamicTexture::Register(const GPUMemAddress& newMemory) {
    RenderManager& manager = GetRenderManager();
    s32 id = NoTexture;
    TextureHandle* pHandle = TakeTextureHandle(manager, NoTexture);
    if (pHandle != nullptr) {
        TextureBuilder builder;
        SetUpBuilder(builder, shape);
        Nvn().TextureBuilderSetStorage(&builder, const_cast<detail::MemoryPool*>(newMemory.pPool), static_cast<s64>(newMemory.offset));
        Nvn().TextureBuilderGetStorageSize(&builder);   // (not used)
        TextureObject* pObject = pHandle->pObject;
        std::memset(pObject->nvnTexture, 0, sizeof(pObject->nvnTexture));
        Nvn().TextureInitialize(pObject->nvnTexture, &builder);
        std::atomic_ref<s32>(manager.textureObjectCount).fetch_add(1);

        id = RegisterTexture(manager, pObject->nvnTexture, nullptr, nullptr);
        if (id == NoTexture) {
            const Lock lock(manager.textureMutex);
            ReleaseTextureHandle(manager, *pHandle);
        } else {
            RegisteredTexture& texture = manager.GetTexture(id);
            texture.pHandle = pHandle;
            if ((texture.flags & RegisteredTexture::Flag_ClearAtUse) != 0) ResetUseRecord(manager, *pObject);
        }
    }
    textureId = id;
    registeredMemory = newMemory;
    registeredShape = shape;
}

void DynamicTexture::SetFormatSwizzle() {
    struct FormatSwizzle {
        u32 components[4];
    };
    const auto* pSwizzles = static_cast<const FormatSwizzle*>(engine::GetAddresses().pFormatSwizzles);
    for (s32 i = 0; i < 4; i++) shape.swizzle[i] = static_cast<u8>(pSwizzles[format].components[i]);
}

void DynamicTexture::SetUpShape(u16 type, u32 width, u32 height, u32 depth, u32 mipLevels, u8 shapeFlags, u8 samples) {
    using Shape = DynamicTextureShape;
    const auto clearMemory = [](GPUMemAddress& address) {
        address.offset = 0;
        address.pPool = nullptr;
        address.pBlock = nullptr;
    };
    clearMemory(memory);
    clearMemory(secondMemory);
    shape.width = static_cast<u16>(width);
    shape.height = static_cast<u16>(height);
    shape.depth = static_cast<u16>(depth);
    shape.nvnFormat = static_cast<u16>(static_cast<const u32*>(engine::GetAddresses().pNvnFormats)[format]);
    shape.samples = samples;
    shape.type = type;
    SetFormatSwizzle();
    shape.flags = shapeFlags;
    shape.stride = 0;

    if (type == Shape::Type_2dMultisample || type == Shape::Type_2dMultisampleArray) {
        maxLevels = 1;
        shape.levels = 1;
    } else {
        // Levels go on until the size stops changing
        const auto atLevel = [](u32 size, u32 level, u32 minimum) { return std::max(size >> level, minimum); };
        const u32 minHeight = type == Shape::Type_1dArray ? shape.height : 1u;
        const bool isDepthKept = type == Shape::Type_2dArray || type == Shape::Type_Cube || type == Shape::Type_CubeArray;
        u32 level = 1;
        while (atLevel(shape.width, level, 1) != atLevel(shape.width, level - 1, 1) ||
               atLevel(shape.height, level, minHeight) != atLevel(shape.height, level - 1, minHeight) ||
               (!isDepthKept && atLevel(shape.depth, level, 1) != atLevel(shape.depth, level - 1, 1))) {
            level++;
        }
        maxLevels = static_cast<u8>(level);
        shape.levels = static_cast<u8>(mipLevels == 0 ? 1u : std::min<u32>(mipLevels, maxLevels));
    }
    MeasureTexture(shape);
}

void DynamicTexture::SetUpStorage() {
    const RenderManager& manager = GetRenderManager();
    const auto* pSampleOffsets = static_cast<const s32*>(engine::GetAddresses().pSampleClassOffsets);
    constexpr u32 kFirstSamples = 2;
    constexpr u32 kSampleOffsetCount = 7;
    const u32 sampleIndex = shape.samples - kFirstSamples;
    const s32 sampleOffset = sampleIndex < kSampleOffsetCount ? pSampleOffsets[sampleIndex] : 0;
    const u32 classIndex = static_cast<u32>(format + sampleOffset - 1);
    const TextureStorageClasses& classes = manager.pStorageClasses[classIndex < manager.storageClassCount ? classIndex : 0u];

    storage.unk00 = key.format;
    storage.kind = 0;
    storage.storageClass = (shape.flags & DynamicTextureShape::Flag_Compressible) != 0 ? classes.compressible
                           : (shape.flags & DynamicTextureShape::Flag_Linear) != 0     ? classes.linear
                                                                                       : classes.plain;
    storage.alignment = shape.alignment;
    storage.size = shape.size;
    storage.secondSize = shape.levels < 2 ? 0u : shape.secondSize;
    storage.extraSize = 0;
    storage.extraAlignment = 4;
    storage.totalSize = storage.size;
    if (storage.secondSize != 0) storage.totalSize = storage.secondSize + AlignUp(storage.size, storage.alignment);
    storage.totalSize += static_cast<u64>(static_cast<s64>(storage.alignment));
}

void DynamicTexture::Initialize(const DynamicTextureKey& newKey) {
    using Shape = DynamicTextureShape;
    pBlock = nullptr;
    pLane = nullptr;
    references = 0;
    unk139 = 0;
    recordIndex = 0;
    unk13c |= 1;
    key = newKey;

    const u8 keyFormat = static_cast<u8>(key.format);
    const auto* pInfos = static_cast<const TextureFormatInfo*>(engine::GetAddresses().pFormatInfos);
    const bool isVirtual = (key.flags & DynamicTextureKey::Flag_Virtual) != 0 && keyFormat != 0 && !IsCompressedFormat(keyFormat) &&
                           (unk13b & Flag13b_NotCompressible) == 0;
    u8 shapeFlags = 0;
    if ((key.flags & DynamicTextureKey::Flag_Linear) != 0) shapeFlags |= Shape::Flag_Linear;
    if (isVirtual || pInfos[keyFormat].isBlockCompressed == 1) shapeFlags |= Shape::Flag_Compressible;
    if ((key.flags & DynamicTextureKey::Flag_Unk3) != 0) shapeFlags |= Shape::Flag_Unk2;
    if ((key.flags & DynamicTextureKey::Flag_Unk4) != 0) shapeFlags |= Shape::Flag_Unk5;
    if ((key.flags & DynamicTextureKey::Flag_Unk5) != 0) shapeFlags |= Shape::Flag_Unk7;

    const auto setUp = [&](u16 type, u32 height, u32 depth, u32 mipLevels, u8 samples) {
        format = keyFormat;
        SetUpShape(type, key.width, height, depth, mipLevels, shapeFlags, samples);
    };
    switch (key.type) {
    case Shape::Type_1d: setUp(Shape::Type_1d, 1, 1, key.mipLevels, 0); break;
    case Shape::Type_2d: setUp(Shape::Type_2d, key.height, 1, key.mipLevels, 0); break;
    case Shape::Type_3d: setUp(Shape::Type_3d, key.height, key.depth, key.mipLevels, 0); break;
    case Shape::Type_1dArray: setUp(Shape::Type_1dArray, key.depth, 1, key.mipLevels, 0); break;
    case Shape::Type_2dArray: setUp(Shape::Type_2dArray, key.height, key.depth, key.mipLevels, 0); break;
    case Shape::Type_2dMultisample:
        if (static_cast<s32>(key.samples) < 1) {
            setUp(Shape::Type_2d, key.height, 1, 1, 0);
        } else {
            setUp(Shape::Type_2dMultisample, key.height, 1, 1, static_cast<u8>(key.samples));
        }
        break;
    case Shape::Type_Cube: setUp(Shape::Type_Cube, key.height, 6, key.mipLevels, 0); break;
    case Shape::Type_CubeArray: setUp(Shape::Type_CubeArray, key.height, key.depth * 6u, key.mipLevels, 0); break;
    default: break;
    }
    SetUpStorage();
}

void DynamicTexture::ResetSwizzle() {
    SetFormatSwizzle();
    if (memory.pPool != nullptr && textureId != NoTexture && IsRegistered(memory)) return;
    if (textureId != NoTexture) Unregister();
    if (memory.pPool != nullptr) Register(memory);
}

void DynamicTexture::SetMemory(const GPUMemAddress& newMemory, bool isForced) {
    memory = newMemory;
    const bool isCompressible = (shape.flags & DynamicTextureShape::Flag_Compressible) != 0 && format != 0 && !IsCompressedFormat(format);
    if (memory.pPool != nullptr && textureId != NoTexture && IsRegistered(memory) && !(isCompressible && isForced)) return;
    if (textureId != NoTexture) Unregister();
    if (memory.pPool != nullptr) Register(memory);
}

DynamicTextureKey DynamicTextureAllocator::MakeKey(const DynamicTextureDesc& desc) const {
    constexpr u32 kDesc_Linear = 1u << 0;
    constexpr u32 kDesc_Unk4 = 1u << 1;
    constexpr u32 kDesc_Unk5 = 1u << 3;
    constexpr u32 kDesc_NotVirtual = 1u << 4;

    DynamicTextureKey key;
    key.format = desc.format;
    key.type = desc.type;
    key.width = desc.width;
    key.height = desc.height;
    key.samples = desc.samples;
    key.depth = static_cast<u16>(desc.depth);
    key.mipLevels = static_cast<u16>(desc.mipLevels);
    if ((desc.unk30 & kDesc_Linear) != 0 || (flags & Flag_Linear) != 0) key.flags |= DynamicTextureKey::Flag_Linear;
    if (desc.pExtra != nullptr) key.flags |= DynamicTextureKey::Flag_Extra;
    if ((flags & Flag_VirtualPools) != 0 && (desc.unk30 & kDesc_NotVirtual) == 0) key.flags |= DynamicTextureKey::Flag_Virtual;
    if ((flags & Flag_Key3) != 0) key.flags |= DynamicTextureKey::Flag_Unk3;
    if ((desc.unk30 & kDesc_Unk4) != 0) key.flags |= DynamicTextureKey::Flag_Unk4;
    if ((desc.unk30 & kDesc_Unk5) != 0) key.flags |= DynamicTextureKey::Flag_Unk5;

    const auto hashWords = [](u32 crc, u32 low, u32 high) { return nn::util::UpdateCrc32c(crc, static_cast<u64>(high) << 32 | low); };
    u32 crc = hashWords(nn::util::Crc32InitialValue, key.format, key.type);
    crc = hashWords(crc, key.width, key.height);
    crc = hashWords(crc, key.samples, static_cast<u32>(key.mipLevels) << 16 | key.depth);
    for (u32 shift = 0; shift < 32; shift += 8) crc = nn::util::UpdateCrc32c(crc, static_cast<u8>(key.flags >> shift));
    key.hash = ~crc;
    return key;
}

DynamicTexture* DynamicTextureAllocator::FindKept(const DynamicTextureKey& key) {
    for (DynamicTexture* pTexture : GetBucket(key.hash)) {
        if (pTexture->key.IsSame(key)) return pTexture;
    }
    return nullptr;
}

void DynamicTextureAllocator::RemoveFromBucket(DynamicTexture& texture) {
    sead::OffsetList<DynamicTexture>& bucket = GetBucket(texture.key.hash);
    if (bucket.nodeOf(&texture)->isLinked()) bucket.erase(&texture);
}

DynamicTexture& DynamicTextureAllocator::TakeFree() {
    DynamicTexture* pFound = nullptr;
    for (DynamicTexture* pTexture : freeTextures) {
        if (pTexture->references == 0) {
            pFound = pTexture;
            break;
        }
    }
    if (pFound == nullptr) engine::GetCalls().fatal("agl::DynamicTextureAllocator: all textures are in use");
    freeTextures.erase(pFound);
    const s32 usedCount = static_cast<s32>(textureCount - freeTextures.count);
    if (usedCount > peakTextures) peakTextures = static_cast<u16>(usedCount);
    RemoveFromBucket(*pFound);
    return *pFound;
}

bool DynamicTextureAllocator::Collides(u32 arenaIndex) const {
    for (u32 i = 0; i < recordCount; i++) {
        DynamicTextureRecord* pRecord = ppRecords[i];
        if (pRecord == nullptr) continue;
        const u64 persistentEnd = pRecord->GetArena(DynamicTextureRecord::PersistentArena).GetFirstFreeEnd();
        if (persistentEnd < pRecord->GetArena(arenaIndex).GetLastFreeOffset()) return true;
    }
    return false;
}

DynamicTextureRecord* DynamicTextureAllocator::AddRecord(u32 index, u64 size) {
    const engine::Calls& calls = engine::GetCalls();
    constexpr u64 kMaxSize = ~(kLargePage - 1);
    u64 recordSize = size > growSize ? size : growSize;
    if ((recordSize & (kLargePage - 1)) != 0) recordSize = recordSize > kMaxSize ? kMaxSize : (recordSize & kMaxSize) + kLargePage;
    u32 recordFlags = kRecordFlags;
    if ((flags & Flag_VirtualPools) != 0) recordFlags |= kRecordFlag_VirtualPools;
    auto* pRecord = reinterpret_cast<DynamicTextureRecord*>(calls.heap_allocate(
        engine::GetVirtual(pGrowHeap, kVirtual_HeapAllocate), pGrowHeap, sizeof(DynamicTextureRecord), alignof(DynamicTextureRecord)));
    calls.dta_pool_record_create(pRecord, 1, index, LaneCount, textureCount, recordSize, recordFlags, pGrowHeap);
    GetRecord(index) = pRecord;
    return pRecord;
}

DynamicTextureBlock* DynamicTextureAllocator::AllocateBlock(const DynamicTextureLane& lane, bool isTransient, const TextureStorage& storage,
                                                            const char* pName, GPUMemAddress* pExtra, u32* pRecordIndex) {
    const auto allocateIn = [&](DynamicTextureRecord& record) {
        DynamicTextureArena& arena = record.GetArena(lane.arenaIndex);
        return isTransient ? arena.Allocate(storage, pName, pExtra) : arena.AllocateFromEnd(storage, pName, pExtra);
    };
    const auto isBlocked = [&] {
        if (isTransient) return Collides(lane.arenaIndex);
        for (u32 i = 0; i < DynamicTextureRecord::PersistentArena; i++) {
            if (Collides(lanes[i].arenaIndex)) return true;
        }
        return false;
    };

    u32 emptyIndex = ~0u;
    for (u32 i = 0; i < recordCount; i++) {
        DynamicTextureRecord* pRecord = ppRecords[i];
        if (pRecord == nullptr) {
            if (emptyIndex == ~0u) emptyIndex = i;
            continue;
        }
        DynamicTextureBlock* pBlock = allocateIn(*pRecord);
        if (pBlock == nullptr) continue;
        if (!isBlocked()) {
            *pRecordIndex = i;
            return pBlock;
        }
        pRecord->GetArena(lane.arenaIndex).Free(*pBlock);
    }
    if (growSize == 0 || pGrowHeap == nullptr || emptyIndex == ~0u) return nullptr;
    *pRecordIndex = emptyIndex;
    return allocateIn(*AddRecord(emptyIndex, storage.totalSize));
}

/// The first from `first` on with the key, whose memory is the block's
DynamicTexture* DynamicTextureAllocator::FindKeptOver(DynamicTexture& first, const DynamicTextureKey& key, const DynamicTextureBlock& block) {
    const auto isOver = [](const GPUMemAddress& a, const GPUMemAddress& b) {
        return a.pPool == b.pPool && a.offset == b.offset && a.poolSerial == b.poolSerial;
    };
    sead::OffsetList<DynamicTexture>& bucket = GetBucket(first.key.hash);
    DynamicTexture* pTexture = bucket.nodeOf(&first)->isLinked() ? &first : GetFirst(bucket);
    for (; pTexture != nullptr && pTexture->key.hash == key.hash; pTexture = GetNext(bucket, *pTexture)) {
        if (pTexture->key.IsSame(key) && isOver(pTexture->memory, block.memory) && pTexture->secondMemory.pPool == block.secondMemory.pPool &&
            pTexture->secondMemory.offset == block.secondMemory.offset &&
            pTexture->secondMemory.poolSerial == block.secondMemory.poolSerial) {
            return pTexture;
        }
    }
    return nullptr;
}

bool DynamicTextureAllocator::ChooseTexture(DynamicTexture*& pTexture, const DynamicTextureKey& key, const DynamicTextureBlock& block) {
    {
        const Lock lock(textureMutex);
        pTexture->references--;
        DynamicTexture* pKept = (flags & Flag_NoSearch) == 0 ? FindKeptOver(*pTexture, key, block) : nullptr;
        if (pKept != nullptr) {
            pTexture = pKept;
            freeTextures.erase(pKept);
            GetBucket(pKept->key.hash).erase(pKept);
            if ((pKept->unk13b & DynamicTexture::Flag13b_Unregister) == 0 && (flags & Flag_UnregisterOnTake) == 0) return false;
            pKept->SetMemory({}, true);
        } else {
            pTexture = &TakeFree();
        }
    }
    pTexture->Initialize(key);
    return true;
}

DynamicTexture* DynamicTextureAllocator::Allocate(DrawHolder* pHolder, const DynamicTextureDesc& desc, u32 allocFlags) {
    const engine::Calls& calls = engine::GetCalls();
    const bool isTransient = (allocFlags & AllocFlag_Transient) != 0;
    const u32 worker = pHolder != nullptr ? pHolder->worker : calls.worker_index();
    DynamicTextureLane& lane = lanes[isTransient ? worker : DynamicTextureRecord::PersistentArena];
    const DynamicTextureKey key = MakeKey(desc);

    DynamicTexture* pTexture = nullptr;
    bool isKept = false;
    {
        const Lock lock(textureMutex);
        pTexture = FindKept(key);
        isKept = pTexture != nullptr;
        if (isKept) {
            pTexture->references++;
        } else {
            pTexture = &TakeFree();
        }
    }
    if (!isKept) pTexture->Initialize(key);

    const TextureStorage storage = pTexture->storage;
    DynamicTextureBlock* pBlock = nullptr;
    u32 recordIndex = 0;
    {
        const Lock lock(memoryMutex);
        pBlock = AllocateBlock(lane, isTransient, storage, desc.pName, desc.pExtra, &recordIndex);
        if (pBlock == nullptr) calls.fatal("agl::DynamicTextureAllocator: no memory");
        GetRecord(recordIndex)->lastUse = (*static_cast<FrameCounter**>(engine::GetAddresses().pFrameCounter))->frame;
        if ((flags & Flag_ReuseAlways) != 0) {
            pBlock->isReusedOtherwise = 1;
        } else if ((flags & Flag_ReuseNever) != 0) {
            pBlock->isReusedOtherwise = 0;
        }
    }

    const bool isNew = isKept ? ChooseTexture(pTexture, key, *pBlock) : true;
    pTexture->pLane = &lane;
    pTexture->unk139 = 0;
    pTexture->recordIndex = static_cast<u8>(recordIndex);
    pTexture->pBlock = pBlock;

    const bool isReused = pBlock->isReusedOtherwise != 0;
    if (pHolder != nullptr && (flags & Flag_BarrierOnReuse) != 0 && pBlock->isReusedAsOtherKind != 0) {
        Nvn().CommandBufferBarrier(pHolder->pCommands, kBarrierOnReuse);
    }
    const bool isRegisteredOnReuse = pHolder != nullptr && (flags & Flag_RegisterOnReuse) != 0 && isReused;
    const bool isForced = isRegisteredOnReuse ? IsDepthFormat(pTexture->format) : isReused;

    pTexture->ResetSwizzle();
    if (isNew || isForced) {
        pTexture->SetMemory(pBlock->memory, isForced);
        if (pBlock->secondMemory.pPool != nullptr) pTexture->secondMemory = pBlock->secondMemory;
    }
    pTexture->state = static_cast<u8>(isTransient ? (pTexture->state & ~DynamicTexture::StateFlags_All) | DynamicTexture::StateFlag_Transient
                                                  : pTexture->state | DynamicTexture::StateFlags_All);
    if (isRegisteredOnReuse && !isForced) {
        const f32 clearColor[4] = {};
        ClearTextureAtUse(GetRenderManager(), *pHolder, *pTexture, clearColor);
    }
    return pTexture;
}

void DynamicTextureAllocator::Free(DynamicTexture& texture) {
    const Lock memoryLock(memoryMutex);
    GetRecord(texture.recordIndex)->GetArena(texture.pLane->arenaIndex).Free(*texture.pBlock);
    texture.pBlock = nullptr;
    texture.state &= static_cast<u8>(~DynamicTexture::StateFlags_All);

    const Lock textureLock(textureMutex);
    if ((flags & Flag_KeepFreed) != 0) {
        sead::OffsetList<DynamicTexture>& bucket = GetBucket(texture.key.hash);
        // The bucket is sorted by hash, equal ones in the order they came
        DynamicTexture* pPrevious = GetLast(bucket);
        while (pPrevious != nullptr && static_cast<s32>(pPrevious->key.hash - texture.key.hash) > 0) pPrevious = GetPrev(bucket, *pPrevious);
        if (pPrevious != nullptr) {
            InsertAfter(bucket, texture, *pPrevious);
        } else {
            bucket.pushFront(&texture);
        }
    }
    freeTextures.pushBack(&texture);
}

}  // namespace agl
