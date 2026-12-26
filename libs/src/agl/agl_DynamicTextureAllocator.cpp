#include "agl/agl_DynamicTextureAllocator.h"
#include "nn/util/util_MinMax.h"

#include "agl/agl_GameLayer.h"
#include <cstring>

#include "agl/agl_DrawHolder.h"
#include "agl/agl_DynamicTexturePlaces.h"
#include "agl/agl_TextureRegistry.h"
#include "engine/engine_Calls.h"
#include "engine/engine_Deviation.h"
#include "engine/engine_System.h"
#include "host/host_Log.h"
#include "host/host_Memory.h"
#include "nn/os/os_Mutex.h"
#include "sead/sead_Heap.h"
#include "nn/util/util_Hash.h"
#include "nn/gfx/gfx_Enum.h"
#include "nn/gfx/gfx_CommandBuffer.h"
#include "nn/util/util_BitUtil.h"
#include "vk/vk_Device.h"

namespace agl {

namespace {

constexpr u64 kLargePage = 0x10000;
constexpr s16 kNoClass = -1;
constexpr s32 kBarrierOnReuse = nn::gfx::BarrierBit_OrderPrimitives | nn::gfx::BarrierBit_InvalidateL2Cache;
constexpr u32 kRecordFlags = 4;
constexpr u32 kRecordFlag_VirtualPools = 1u << 8;

/// Objects of that number on the heap, as they are made; null for none or a full heap
template <typename T>
T* AllocateArray(u32 count, sead::Heap* pHeap) {
    if (static_cast<s32>(count) < 1) return nullptr;
    T* const pItems = static_cast<T*>(detail::AllocHeapMemory(pHeap, count * sizeof(T), alignof(T)));
    if (pItems == nullptr) return nullptr;
    for (u32 i = 0; i < count; ++i) new (&pItems[i]) T;
    return pItems;
}

struct Lock {
    explicit Lock(nn::os::MutexType& toLock) : mutex(toLock) { nn::os::LockMutex(&mutex); }
    ~Lock() { nn::os::UnlockMutex(&mutex); }
    Lock(const Lock&) = delete;
    nn::os::MutexType& mutex;
};

}  // namespace

DynamicTextureArena::DynamicTextureArena() : pVirtuals(engine::pTextureArenaVirtuals) {
    used.init(NN_OFFSETOF(DynamicTextureBlock, node));
    free.init(NN_OFFSETOF(DynamicTextureBlock, node));
    spare.init(NN_OFFSETOF(DynamicTextureBlock, node));
    uses.init(NN_OFFSETOF(DynamicTextureUse, node));
    spareUses.init(NN_OFFSETOF(DynamicTextureUse, node));
}

void DynamicTextureArena::Initialize(u32 newBlockCount, const GPUMemAddress& newMemory, u64 size, const ClassPools* pNewClassPools, sead::Heap* pHeap) {
    pClassPools = pNewClassPools;
    if (auto* const pNewBlocks = AllocateArray<DynamicTextureBlock>(newBlockCount, pHeap); pNewBlocks != nullptr) {
        blockCount = newBlockCount;
        pBlocks = pNewBlocks;
    }
    if (auto* const pNewUses = AllocateArray<DynamicTextureUse>(newBlockCount, pHeap); pNewUses != nullptr) {
        useCount = newBlockCount;
        pUses = pNewUses;
    }
    used.clear();
    free.clear();
    spare.clear();
    uses.clear();
    spareUses.clear();
    for (u32 i = 0; i < blockCount; ++i) {
        pBlocks[i].pName = engine::pUnusedBlockName;
        spare.pushBack(&pBlocks[i]);
        spareUses.pushBack(&pUses[i < useCount ? i : 0]);
    }

    DynamicTextureBlock& block = *spare.popBack();
    block.address = newMemory;
    block.size = size;
    free.pushBack(&block);
    memory = block.address;
    end = block.address.offset + block.size;
}

u64 DynamicTextureArena::GetLastFreeOffset() const {
    const DynamicTextureBlock* pBlock = free.back();
    return pBlock != nullptr ? pBlock->address.offset : 0;
}

u64 DynamicTextureArena::GetFirstFreeEnd() const {
    const DynamicTextureBlock* pBlock = free.first();
    return pBlock != nullptr ? pBlock->address.offset + pBlock->size : 0;
}

DynamicTextureBlock* DynamicTextureArena::Allocate(const TextureStorage& storage, const char* pName, GPUMemAddress* pExtra) {
    if (memory.pPool == nullptr) return nullptr;
    for (DynamicTextureBlock* pBlock = free.first(); pBlock != nullptr; pBlock = free.next(pBlock)) {
        if (Take(*pBlock, storage, pName, pExtra, false)) return pBlock;
    }
    return nullptr;
}

DynamicTextureBlock* DynamicTextureArena::AllocateFromEnd(const TextureStorage& storage, const char* pName, GPUMemAddress* pExtra) {
    if (memory.pPool == nullptr) return nullptr;
    for (DynamicTextureBlock* pBlock = free.back(); pBlock != nullptr; pBlock = free.prev(pBlock)) {
        if (Take(*pBlock, storage, pName, pExtra, true)) return pBlock;
    }
    return nullptr;
}

bool DynamicTextureArena::Take(DynamicTextureBlock& block, const TextureStorage& storage, const char* pName, GPUMemAddress* pExtra,
                               bool isFromEnd) {
    u64 size = storage.totalSize;
    if (NN_UTIL_HAS_ANY(flags, DynamicTextureArenaFlag::LargePages)) size = nn::util::AlignUp(size, kLargePage);
    if (size > block.size) return false;
    if (size < block.size) {
        DynamicTextureBlock* pRest = spare.popBack();
        if (pRest == nullptr) engine::Fatal("agl::DynamicTextureArena: no spare block");
        pRest->size = block.size - size;
        pRest->address = block.address;
        if (isFromEnd) {
            block.address.offset += pRest->size;
            free.insertBefore(pRest, &block);
        } else {
            pRest->address.offset += size;
            free.insertAfter(pRest, &block);
        }
    }
    block.size = size;
    block.ownMemory.offset = 0;
    block.ownMemory.pPool = nullptr;
    block.ownMemory.pBlock = nullptr;
    block.pName = pName;
    PlaceTexture(block, storage, pExtra, isFromEnd);
    block.format = storage.format;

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
            if (item.pBlock->GetSize() != 0) {
                const GPUMemAddress pool(*item.pBlock);
                place = GPUMemAddress(place.offset + pool.offset, pool.poolSerial, pool.pPool, pool.pBlock);
            }
            break;
        }
        block.kind = storage.kind;
    }
    block.memory = place;
    block.memory.offset = nn::util::AlignUp<u64>(place.offset, storage.alignment);
    u64 end = block.memory.offset + storage.size;
    block.secondMemory.offset = 0;
    block.secondMemory.pPool = nullptr;
    block.secondMemory.pBlock = nullptr;
    if (storage.secondSize != 0) {
        end = nn::util::AlignUp<u64>(end, storage.alignment);
        block.secondMemory = place;
        block.secondMemory.offset = end;
    }
    if (pExtra != nullptr && storage.extraSize != 0) {
        *pExtra = place;
        pExtra->offset = nn::util::AlignUp<u64>(end, storage.extraAlignment);   // (the second part's size is not counted, as in the game)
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
        if (pUse->storageClass != block.storageClass || pUse->format != block.format) block.isReusedOtherwise = 1;
        if (pUse->kind != block.kind) block.isReusedAsOtherKind = 1;
    }
}

void DynamicTextureArena::RemoveUse(DynamicTextureUse& use) {
    uses.erase(&use);
    spareUses.pushBack(&use);
}

void DynamicTextureArena::RecordUse(const DynamicTextureBlock& block) {
    DynamicTextureUse* pUse = spareUses.popBack();
    if (pUse == nullptr) return;
    pUse->begin = block.address.offset;
    pUse->end = block.address.offset + block.size;
    pUse->storageClass = block.storageClass;
    pUse->kind = block.kind;
    pUse->format = block.format;

    DynamicTextureUse* pNext = uses.first();
    while (pNext != nullptr && pNext->begin < pUse->begin) pNext = uses.next(pNext);
    while (pNext != nullptr && pNext->end <= pUse->end) {
        DynamicTextureUse* pAfter = uses.next(pNext);
        RemoveUse(*pNext);
        pNext = pAfter;
    }
    if (pNext != nullptr) {
        if (pNext->begin < pUse->end) pNext->begin = pUse->end;
        uses.insertBefore(pUse, pNext);
    } else {
        uses.pushBack(pUse);
    }
    DynamicTextureUse* pPrevious = uses.prev(pUse);
    if (pPrevious != nullptr && pUse->begin < pPrevious->end) pPrevious->end = pUse->begin;
}

void DynamicTextureArena::RemoveFree(DynamicTextureBlock& block) {
    free.erase(&block);
    spare.pushBack(&block);
}

void DynamicTextureArena::Free(DynamicTextureBlock& block) {
    usedSize -= block.size;
    if (block.ownMemory.pPool != nullptr) {
        ReleaseGpuMemory(&block.ownMemory);
    } else {
        RecordUse(block);
    }
    used.erase(&block);

    const u64 end = block.address.offset + block.size;
    DynamicTextureBlock* pNext = free.first();
    while (pNext != nullptr && pNext->address.offset < end) pNext = free.next(pNext);
    if (pNext != nullptr) {
        free.insertBefore(&block, pNext);
        if (pNext->address.offset == end) {
            block.size += pNext->size;
            RemoveFree(*pNext);
        }
    } else {
        free.pushBack(&block);
    }
    DynamicTextureBlock* pPrevious = free.prev(&block);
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

u32 DynamicTextureShape::GetLinearStride() const {
    constexpr u64 FormatCount = 0x5f;
    u64 index = 0;
    while (index != FormatCount && engine::pNvnFormats[index] != nvnFormat) ++index;
    if (index == FormatCount) index = 0;
    const u32 texelBytes = s_TextureFormatInfos[index].texelBytes;
    const u32 align = static_cast<u32>(vk::GetDeviceInteger(nn::gfx::DeviceInfo::LinearRenderTargetStrideAlignment));
    return nn::util::AlignUp(texelBytes * width, align);
}

bool DynamicTextureKey::IsSame(const DynamicTextureKey& other) const {
    return hash == other.hash && format == other.format && type == other.type && width == other.width && height == other.height &&
           samples == other.samples && depth == other.depth && mipLevels == other.mipLevels && flags == other.flags;
}

void TextureData::SetFormatSwizzle() {
    const auto* pSwizzles = s_FormatSwizzles;
    for (s32 i = 0; i < 4; i++) shape.swizzle[i] = static_cast<u8>(pSwizzles[static_cast<u8>(format)].components[i]);
}

void TextureData::SetUpShape(u16 type, u32 width, u32 height, u32 depth, u32 mipLevels, DynamicTextureShapeFlag shapeFlags,
                             u8 samples) {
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
    shape.nvnFormat = static_cast<u16>(engine::pNvnFormats[static_cast<u8>(format)]);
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
        const auto atLevel = [](u32 size, u32 level, u32 minimum) { return nn::util::Max(size >> level, minimum); };
        const u32 minHeight = type == Shape::Type_1dArray ? shape.height : 1u;
        const bool isDepthKept = type == Shape::Type_2dArray || type == Shape::Type_Cube || type == Shape::Type_CubeArray;
        u32 level = 1;
        while (atLevel(shape.width, level, 1) != atLevel(shape.width, level - 1, 1) ||
               atLevel(shape.height, level, minHeight) != atLevel(shape.height, level - 1, minHeight) ||
               (!isDepthKept && atLevel(shape.depth, level, 1) != atLevel(shape.depth, level - 1, 1))) {
            level++;
        }
        maxLevels = static_cast<u8>(level);
        shape.levels = static_cast<u8>(mipLevels == 0 ? 1u : nn::util::Min<u32>(mipLevels, maxLevels));
    }
    MeasureTexture(shape);
}

void DynamicTexture::SetUpStorage() {
    const RenderManager& manager = GetRenderManager();
    const auto* pSampleOffsets = engine::pSampleClassOffsets;
    constexpr u32 kFirstSamples = 2;
    constexpr u32 kSampleOffsetCount = 7;
    const u32 sampleIndex = shape.samples - kFirstSamples;
    const s32 sampleOffset = sampleIndex < kSampleOffsetCount ? pSampleOffsets[sampleIndex] : 0;
    const u32 classIndex = static_cast<u32>(static_cast<u8>(format) + sampleOffset - 1);
    const TextureStorageClasses& classes = manager.pStorageClasses[classIndex < manager.storageClassCount ? classIndex : 0u];

    storage.format = static_cast<u32>(key.format);
    storage.kind = 0;
    storage.storageClass = NN_UTIL_HAS_ANY(shape.flags, DynamicTextureShapeFlag::Compressible) ? classes.compressible
                           : NN_UTIL_HAS_ANY(shape.flags, DynamicTextureShapeFlag::Linear)     ? classes.linear
                                                                                       : classes.plain;
    storage.alignment = shape.alignment;
    storage.size = shape.size;
    storage.secondSize = shape.levels < 2 ? 0u : shape.secondSize;
    storage.extraSize = 0;
    storage.extraAlignment = 4;
    storage.totalSize = storage.size;
    if (storage.secondSize != 0) storage.totalSize = storage.secondSize + nn::util::AlignUp<u64>(storage.size, storage.alignment);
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
    const auto* pInfos = s_TextureFormatInfos;
    const bool isVirtual = NN_UTIL_HAS_ANY(key.flags, DynamicTextureKeyFlag::Virtual) && key.format != TextureFormat::Invalid &&
                           !IsCompressed(key.format) && !NN_UTIL_HAS_ANY(unk13b, DynamicTextureOption::NotCompressible);
    DynamicTextureShapeFlag shapeFlags = DynamicTextureShapeFlag::None;
    if (NN_UTIL_HAS_ANY(key.flags, DynamicTextureKeyFlag::Linear)) shapeFlags = shapeFlags | DynamicTextureShapeFlag::Linear;
    if (isVirtual || pInfos[keyFormat].isBlockCompressed == 1) shapeFlags = shapeFlags | DynamicTextureShapeFlag::Compressible;
    if (NN_UTIL_HAS_ANY(key.flags, DynamicTextureKeyFlag::MinimalLayout)) shapeFlags = shapeFlags | DynamicTextureShapeFlag::MinimalLayout;
    if (NN_UTIL_HAS_ANY(key.flags, DynamicTextureKeyFlag::Image)) shapeFlags = shapeFlags | DynamicTextureShapeFlag::Image;
    if (NN_UTIL_HAS_ANY(key.flags, DynamicTextureKeyFlag::ZcullSupportStencil)) shapeFlags = shapeFlags | DynamicTextureShapeFlag::ZcullSupportStencil;

    const auto setUp = [&](u16 type, u32 height, u32 depth, u32 mipLevels, u8 samples) {
        format = key.format;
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
    Reregister(nullptr, false);
}

void TextureData::Place(const GPUMemAddress& newMemory, u32 placeFlags) {
    if ((placeFlags & Place_NotRegistered) != 0) memory = newMemory;
    else SetMemory(newMemory, (placeFlags & Place_NotForced) == 0);
}

void TextureData::SetMemory(const GPUMemAddress& newMemory, bool isForced) {
    memory = newMemory;
    Reregister(nullptr, isForced);
}

DynamicTextureKey DynamicTextureAllocator::MakeKey(const DynamicTextureDesc& desc) const {
    DynamicTextureKey key;
    key.format = desc.format;
    key.type = desc.type;
    key.width = desc.width;
    key.height = desc.height;
    key.samples = desc.samples;
    key.depth = static_cast<u16>(desc.depth);
    key.mipLevels = static_cast<u16>(desc.mipLevels);
    if (NN_UTIL_HAS_ANY(desc.flags, DynamicTextureDescFlag::Linear) || NN_UTIL_HAS_ANY(flags, DynamicTextureAllocatorFlag::Linear)) key.flags = key.flags | DynamicTextureKeyFlag::Linear;
    if (desc.pExtra != nullptr) key.flags = key.flags | DynamicTextureKeyFlag::Extra;
    if (NN_UTIL_HAS_ANY(flags, DynamicTextureAllocatorFlag::VirtualPools) && !NN_UTIL_HAS_ANY(desc.flags, DynamicTextureDescFlag::NotVirtual)) key.flags = key.flags | DynamicTextureKeyFlag::Virtual;
    if (NN_UTIL_HAS_ANY(flags, DynamicTextureAllocatorFlag::MinimalLayout)) key.flags = key.flags | DynamicTextureKeyFlag::MinimalLayout;
    if (NN_UTIL_HAS_ANY(desc.flags, DynamicTextureDescFlag::Image)) key.flags = key.flags | DynamicTextureKeyFlag::Image;
    if (NN_UTIL_HAS_ANY(desc.flags, DynamicTextureDescFlag::ZcullSupportStencil)) key.flags = key.flags | DynamicTextureKeyFlag::ZcullSupportStencil;

    const auto hashWords = [](u32 crc, u32 low, u32 high) { return nn::util::UpdateCrc32c(crc, static_cast<u64>(high) << 32 | low); };
    u32 crc = hashWords(nn::util::Crc32InitialValue, static_cast<u32>(key.format), key.type);
    crc = hashWords(crc, key.width, key.height);
    crc = hashWords(crc, key.samples, static_cast<u32>(key.mipLevels) << 16 | key.depth);
    for (u32 shift = 0; shift < 32; shift += 8) crc = nn::util::UpdateCrc32c(crc, static_cast<u8>(nn::util::ToUnderlying(key.flags) >> shift));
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
    if (pFound == nullptr) engine::Fatal("agl::DynamicTextureAllocator: all textures are in use");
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

void DynamicTextureRecord::Create(DynamicTextureRecord* pRecord, bool isAdded, u8 index, u32 arenaCount, u32 textureCount, u64 size, u32 attributes,
                                  sead::Heap* pHeap) {
    constexpr s32 kAlignment = 8;
    constexpr u32 kPoolAttributes = 4;
    DynamicTextureRecord& record = *new (pRecord) DynamicTextureRecord;
    record.isAdded = isAdded;
    record.index = index;

    // DEVIATION(render-target-pool-memory): for the whole run, no record is ever given back
    OUNCE_DEVIATION(render-target-pool-memory);
    host::Result<host::Mapping> mapping = host::Mapping::Reserve(size, kLargePage);
    if (!mapping || mapping->Commit(0, size) != host::Error::None) host::Fatal("agl: no memory for a pool of render targets of %llu MB", static_cast<unsigned long long>(size >> 20));
    auto* const pMemory = static_cast<u8*>(mapping->Detach().pData);
    GameGPUMemBlock& block = *GameGPUMemBlock::New(pHeap);
    auto* const pPoolPlace = static_cast<u8*>(detail::AllocHeapMemory(pHeap, sizeof(detail::MemoryPool), kAlignment));
    block.CreateOwnPool(size, pMemory, pPoolPlace, attributes, {nn::gfx::PoolRole::Heap, "agl::utl::DynamicTextureAllocator"});
    block.SetKind(static_cast<u16>(attributes));
    record.memory = GPUMemAddress(block);
    record.size = size;

    if (auto* const pNewArenas = AllocateArray<DynamicTextureArena>(arenaCount, pHeap); pNewArenas != nullptr) {
        record.arenaCount = arenaCount;
        record.pArenas = pNewArenas;
    }
    for (u32 i = 0; i < record.arenaCount; ++i) record.pArenas[i].Initialize(textureCount, record.memory, record.size, &record.classPools, pHeap);
    if ((attributes & kRecordFlag_VirtualPools) == 0) return;

    const s32 classCount = s_pRenderManager->storageClassListCount;
    auto* const pPools = AllocateArray<DynamicTextureArena::ClassPool>(static_cast<u32>(classCount), pHeap);
    if (pPools == nullptr) return;
    record.classPools = {classCount, pPools};
    for (s32 i = 0; i < classCount; ++i) {
        const u32 entry = static_cast<u32>(i) < s_pRenderManager->storageClassListCapacity ? static_cast<u32>(i) : 0;
        GameGPUMemBlock& classBlock = *GameGPUMemBlock::New(pHeap);
        pPools[i] = {&classBlock, s_pRenderManager->pStorageClassList[entry]};
        classBlock.CreateVirtualPool(size, pHeap, kPoolAttributes, record.memory, static_cast<u16>(pPools[i].storageClass));
    }
}

DynamicTextureRecord* DynamicTextureAllocator::AddRecord(u32 index, u64 size) {
    constexpr u64 kMaxSize = ~(kLargePage - 1);
    u64 recordSize = size > growSize ? size : growSize;
    recordSize = nn::util::AlignUpSaturated(recordSize, kLargePage);
    u32 recordFlags = kRecordFlags;
    if (NN_UTIL_HAS_ANY(flags, DynamicTextureAllocatorFlag::VirtualPools)) recordFlags |= kRecordFlag_VirtualPools;
    auto* pRecord = static_cast<DynamicTextureRecord*>(static_cast<sead::Heap*>(pGrowHeap)->TryAlloc(sizeof(DynamicTextureRecord), alignof(DynamicTextureRecord)));
    DynamicTextureRecord::Create(pRecord, true, static_cast<u8>(index), LaneCount, textureCount, recordSize, recordFlags, static_cast<sead::Heap*>(pGrowHeap));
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
    DynamicTexture* pTexture = bucket.nodeOf(&first)->isLinked() ? &first : bucket.first();
    for (; pTexture != nullptr && pTexture->key.hash == key.hash; pTexture = bucket.next(pTexture)) {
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
        DynamicTexture* pKept = !NN_UTIL_HAS_ANY(flags, DynamicTextureAllocatorFlag::NoSearch) ? FindKeptOver(*pTexture, key, block) : nullptr;
        if (pKept != nullptr) {
            pTexture = pKept;
            freeTextures.erase(pKept);
            GetBucket(pKept->key.hash).erase(pKept);
            if (!NN_UTIL_HAS_ANY(pKept->unk13b, DynamicTextureOption::Unregister) && !NN_UTIL_HAS_ANY(flags, DynamicTextureAllocatorFlag::UnregisterOnTake)) return false;
            pKept->SetMemory({}, true);
        } else {
            pTexture = &TakeFree();
        }
    }
    pTexture->Initialize(key);
    return true;
}

DynamicTexture* DynamicTextureAllocator::Allocate(DrawHolder* pHolder, const DynamicTextureDesc& desc, u32 allocFlags, guest::ReturnAddress caller) {
    DynamicTexturePlaces& places = GetDynamicTexturePlaces();
    const DynamicTextureRequest request = {this, caller, allocFlags, desc};
    DynamicTexture* pTight = nullptr;
    DynamicTexture* pTexture = places.TakeParked(request, &pTight);
    if (pTight != nullptr) Release(*pTight);
    if (pTexture == nullptr) pTexture = AllocateNew(pHolder, request);
    places.Give(*pTexture);
    return pTexture;
}

DynamicTexture* DynamicTextureAllocator::AllocateNew(DrawHolder* pHolder, const DynamicTextureRequest& request) {
    const DynamicTextureDesc& desc = request.desc;
    const bool isTransient = (request.allocFlags & AllocFlag_Transient) != 0;
    const u32 worker = pHolder != nullptr ? pHolder->worker : engine::WorkerIndex();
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
        if (pBlock == nullptr) engine::Fatal("agl::DynamicTextureAllocator: no memory");
        GetDynamicTexturePlaces().Place(*pBlock, request, pTexture->shape);
        GetRecord(recordIndex)->lastUse = s_pFrameCounter->frame;
        if (NN_UTIL_HAS_ANY(flags, DynamicTextureAllocatorFlag::ReuseAlways)) {
            pBlock->isReusedOtherwise = 1;
        } else if (NN_UTIL_HAS_ANY(flags, DynamicTextureAllocatorFlag::ReuseNever)) {
            pBlock->isReusedOtherwise = 0;
        }
    }

    const bool isNew = isKept ? ChooseTexture(pTexture, key, *pBlock) : true;
    pTexture->pLane = &lane;
    pTexture->unk139 = 0;
    pTexture->recordIndex = static_cast<u8>(recordIndex);
    pTexture->pBlock = pBlock;

    const bool isReused = pBlock->isReusedOtherwise != 0;
    if (pHolder != nullptr && NN_UTIL_HAS_ANY(flags, DynamicTextureAllocatorFlag::BarrierOnReuse) && pBlock->isReusedAsOtherKind != 0) {
        nn::gfx::CommandBuffer(pHolder->pCommands).Barrier(kBarrierOnReuse);
    }
    const bool isRegisteredOnReuse = pHolder != nullptr && NN_UTIL_HAS_ANY(flags, DynamicTextureAllocatorFlag::RegisterOnReuse) && isReused;
    const bool isForced = isRegisteredOnReuse ? IsDepth(pTexture->format) : isReused;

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

bool DynamicTextureAllocator::IsLockedByThread() {
    return nn::os::IsMutexLockedByCurrentThread(&textureMutex) || nn::os::IsMutexLockedByCurrentThread(&memoryMutex);
}

void DynamicTextureAllocator::Free(DynamicTexture& texture) {
    DynamicTexturePlaces& places = GetDynamicTexturePlaces();
    if (!IsLockedByThread()) {
        for (const DynamicTexturePlaces::Parked& parked : places.TakeExpired()) parked.request.pAllocator->Release(*parked.pTexture);
    }
    if (!places.Park(texture)) Release(texture);
}

void DynamicTextureAllocator::Release(DynamicTexture& texture) {
    GetDynamicTexturePlaces().Leave(*texture.pBlock);
    const Lock memoryLock(memoryMutex);
    GetRecord(texture.recordIndex)->GetArena(texture.pLane->arenaIndex).Free(*texture.pBlock);
    texture.pBlock = nullptr;
    texture.state &= static_cast<u8>(~DynamicTexture::StateFlags_All);

    const Lock textureLock(textureMutex);
    if (NN_UTIL_HAS_ANY(flags, DynamicTextureAllocatorFlag::KeepFreed)) {
        sead::OffsetList<DynamicTexture>& bucket = GetBucket(texture.key.hash);
        // The bucket is sorted by hash, equal ones in the order they came
        DynamicTexture* pPrevious = bucket.back();
        while (pPrevious != nullptr && static_cast<s32>(pPrevious->key.hash - texture.key.hash) > 0) pPrevious = bucket.prev(pPrevious);
        if (pPrevious != nullptr) {
            bucket.insertAfter(&texture, pPrevious);
        } else {
            bucket.pushFront(&texture);
        }
    }
    freeTextures.pushBack(&texture);
}

}  // namespace agl