#include "gsys/gsys_BakeRecords.h"

#include "agl/agl_TexResMgr.h"
#include "agl/agl_TextureData.h"
#include "agl/agl_TextureSampling.h"
#include "nn/gfx/gfx_Texture.h"
#include "nn/gfx/gfx_Device.h"
#include "nn/util/util_Memory.h"

namespace gsys {

namespace {

constexpr s32 kHeapAlignment = 8;
constexpr u32 kMemoryAlignment = 0x40;
constexpr u8 kBlockCopies = 1;
constexpr u32 kElementCountMax = 2;
constexpr u64 kCacheLineMask = 0x3f;

}  // namespace

void* BakeRecordBuffer::GetRecords() const {
    const agl::detail::MemoryPool* pPool = memory.GetMemoryPool();
    const u64 address = memory.GetMemoryPoolOffset() + reinterpret_cast<u64>(pPool->GetCpuAddress());
    return reinterpret_cast<void*>(address);
}

void BakeRecordBuffer::Allocate(sead::Heap* pHeap, s32 recordCount) {
    agl::GPUMemBlockDesc desc;
    desc.size = static_cast<u32>(recordCount);
    desc.pHeap = pHeap;
    desc.alignment = kMemoryAlignment;
    desc.pName = "Unknown";
    memory.Allocate(desc, RecordSize);
    memory.SetKind(static_cast<u16>(desc.kind));

    agl::GPUMemAddress address;
    address.pBlock = &memory;
    address.pPool = memory.GetMemoryPool();
    if (address.pPool != nullptr) address.poolSerial = address.pPool->GetSerial();
    address.offset = memory.GetMemoryPoolOffset();
    block.SetStorage(address, static_cast<u32>(memory.GetSize()));
}

void BakeRecordBuffer::Flush(u64 size) const {
    auto* pPool = const_cast<agl::detail::MemoryPool*>(block.GetMemoryPool());
    if (pPool == nullptr || (pPool->GetNvnFlags() & nn::gfx::MemoryPoolProperty_CpuCached) == 0) return;
    const u64 offset = block.GetMemoryPoolOffset();
    const u64 first = offset & ~kCacheLineMask;
    const u64 end = (offset + size + kCacheLineMask) & ~kCacheLineMask;
    agl::detail::FlushMappedRange(pPool, static_cast<s64>(first), static_cast<s64>(end - first));
}

bool BakeRecordRange::WriteRecords(const BakeRecordSource& source) const {
    if (isPlaced != 1 || (hasHandles & 1) == 0 || pElement == nullptr) return false;
    const BakeRecordBuffer* pRecordBuffer = source.GetBuffer();
    if (pRecordBuffer == nullptr || pRecordBuffer->memory.GetSize() < BakeRecordBuffer::RecordSize) return false;
    auto* pRecords = static_cast<u8*>(pRecordBuffer->GetRecords());
    if (pRecords == nullptr) return false;
    u8* const pFirst = pRecords + static_cast<s64>(firstRecord) * BakeRecordBuffer::RecordSize;
    u8* pCursor = pFirst;
    if (!pElement->FillRecords(&pCursor, handles, HandleCount)) return false;
    const s32 count = pElement->GetRecordCount();
    const bool isFilled = pFirst == pCursor - static_cast<s64>(count) * BakeRecordBuffer::RecordSize;
    if (count < 1 || !isFilled) return isFilled;
    const agl::ShaderStorageBlock& block = pRecordBuffer->block;
    agl::detail::FlushCpuCache(block.GetMemoryPool(),
                               block.GetMemoryPoolOffset() + static_cast<u64>(static_cast<s64>(firstRecord)) * BakeRecordBuffer::RecordSize,
                               static_cast<u64>(static_cast<s64>(count)) * BakeRecordBuffer::RecordSize);
    return true;
}

bool BakeRecordRange::RequestTextures(const BakeRecordSource& source) {
    if (isPlaced != 1 || (hasHandles & 1) != 0 || pElement == nullptr) return false;
    const u32 count = static_cast<u32>(pElement->GetTextureCount());
    if (count > HandleCount) return false;
    if (count != 0) {
        agl::TextureSamplerData& sampler = *source.GetSampler();
        for (u32 i = 0; i < count; ++i) {
            agl::TexNameKey key;
            key.pName = pElement->GetTextureName(static_cast<s32>(i));
            key.hash = agl::CalcTextureNameHash(key.pName);
            agl::GetTextureDataMgr().FindReferences(key);
            const agl::TexResMgrHolder& holder = *agl::s_pTexResMgrHolder;
            bool isRequested = false;
            if (holder.pMgr != nullptr) {
                agl::TexRequest request;
                request.pPrefix = "";
                request.pName = key.pName;
                const agl::TextureRequestResult result = holder.pMgr->Request(request, agl::TexResMgr::RequestFlag_Retry);
                const s32 status = static_cast<s32>(result.status);
                if (status < 1) {
                    if (result.pTexture != nullptr && result.status == agl::TextureRequestResult::Status_Default) {
                        agl::ReleaseTextureByName(holder.pMgr, key.pName, nullptr);
                    }
                } else if (result.pTexture != nullptr) {
                    agl::TexNameKey textureKey;
                    textureKey.pName = reinterpret_cast<const char*>(result.pTexture->pName + 2);
                    textureKey.hash = agl::CalcTextureNameHash(textureKey.pName);
                    const char* pHolderName = pBakeTextureHolderName;
                    agl::GetTextureDataMgr().AddHolderName(textureKey, &pHolderName);
                    const s32 textureId = static_cast<s32>(result.pTexture->slot.GetIndex());
                    sampler.Refresh();
                    const u64 handle = nn::gfx::GetTextureHandle(nn::gfx::AsDevice(&agl::GetGraphicsDevice().pNvnDevice), textureId, sampler.samplerId);
                    if (handle == 0) {
                        ReleaseTextures(i + 1);
                        return false;
                    }
                    handles[i] = handle;
                    isRequested = true;
                }
            }
            if (!isRequested) {
                agl::GetTextureDataMgr().FindReferences(key);
                if (i != 0) ReleaseTextures(i);
                return false;
            }
        }
    }
    hasHandles = 1;
    return true;
}

bool BakeRecordManager::Initialize(const BakeRecordConfig& config) {
    if (config.elementCount > kElementCountMax || config.slotCount <= 0 || config.recordsPerSlot <= 0) return false;
    slotCount = config.slotCount;
    elementCount = static_cast<s32>(config.elementCount);
    recordsPerSlot = config.recordsPerSlot;
    recordsPerElement = config.recordsPerSlot * config.slotCount;

    pBuffer = new (config.pHeap, kHeapAlignment) BakeRecordBuffer;
    pBuffer->block.SetElementCount(1);
    pBuffer->block.SetCopies(kBlockCopies);
    pBuffer->block.SetLayoutFlags(agl::UniformBlock::LayoutFlag_Std430);
    pBuffer->block.SetAlignment(kMemoryAlignment);
    const s32 recordCount = recordsPerElement * elementCount + 1;
    pBuffer->Allocate(config.pHeap, recordCount);

    void* pRecords = pBuffer->memory.GetSize() >= BakeRecordBuffer::RecordSize ? pBuffer->GetRecords() : nullptr;
    if (pRecords != nullptr) {
        const u64 size = static_cast<u64>(recordCount) * BakeRecordBuffer::RecordSize;
        nn::util::FillMemory(pRecords, 0, size);
        pBuffer->Flush(size);
        if (auto** ppSlots = new (config.pHeap, kHeapAlignment, std::nothrow) BakeRecordSlot*[config.slotCount]) {
            slots.setBuffer(config.slotCount, ppSlots);
            for (s32 i = 0; i < slots.size(); ++i) slots[i] = new (config.pHeap, kHeapAlignment) BakeRecordSlot;
            for (s32 i = 0; i < config.slotCount; ++i) {
                BakeRecordSlot& slot = *slots[i];
                slot.index = i;
                for (s32 element = 0; element < BakeRecordSlot::ElementCount; ++element) {
                    slot.ranges[element].pBuffer = pBuffer;
                    slot.ranges[element].firstRecord = GetFirstRecord(i, element);
                    slot.ranges[element].isPlaced = 1;
                }
            }
            return true;
        }
    }
    Finalize();
    return false;
}

void BakeRecordManager::Finalize() {
    for (s32 i = 0; i < slots.size(); ++i) {
        delete slots[i];
        slots[i] = nullptr;
    }
    if (slots.data() != nullptr) {
        delete[] slots.data();
        slots.setBuffer(0, nullptr);
    }
    delete pBuffer;
    pBuffer = nullptr;
    recordsPerSlot = recordsPerElement = 0;
    slotCount = elementCount = 0;
}

}  // namespace gsys
