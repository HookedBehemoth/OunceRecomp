// agl::TextureDataMgr's Replace: a texture's content replaced by a newly loaded file's, in three steps a few frames
// apart (texdata_replace_start, texdata_replace_request, texdata_replace_copy, texdata_replace_retire), and the memory
// freed some frames later (texdata_slot_delayed_free_run)
#include <climits>
#include <cstring>
#include <new>

#include "agl/agl_TexResMgr.h"
#include "agl/agl_TextureData.h"
#include "engine/engine_System.h"
#include "nn/gfx/gfx_ResourceBackend.h"
#include "nn/util/util_BitUtil.h"

namespace agl {

using detail::ScopedLock;

namespace {

/// The bytes after a request's header: its resource's, then its storage's alignment slack
constexpr u64 RequestPadding = 0x10;

/// texdata_replace_request_pool: a request with a pool of its own for the texels
ReplaceRequest* AllocateRequest(sead::Heap* pHeap, u64 resourceSize, u64 imageSize, u64 alignment) {
    const u64 storageSize = nn::util::AlignUpToMultiple<u64>(imageSize, alignment);
    const u64 size = resourceSize + alignment + storageSize + sizeof(ReplaceRequest) + RequestPadding;
    void* pMemory = pHeap->TryAlloc(size, 8);
    if (pMemory == nullptr) return nullptr;
    std::memset(pMemory, 0, size);
    auto* pRequest = new (pMemory) ReplaceRequest;
    ConstructPoolContext(pRequest->pool);
    pRequest->link = {};
    pRequest->pHeap = pHeap;
    pRequest->resourceSize = resourceSize;
    pRequest->storageSize = storageSize;
    pRequest->pDescription = &pRequest->description;
    pRequest->pContainer = reinterpret_cast<TexContainer*>(pRequest->GetResource());
    const u64 resourceEnd = reinterpret_cast<u64>(pRequest->GetResource()) + resourceSize + alignment + 0xf;
    const u64 base = alignment == 0 ? 0 : resourceEnd / alignment * alignment;
    pRequest->pool.base = base;
    pRequest->pTexels = base - TextureMemory::HeaderSize;
    pRequest->pool.end = base + storageSize;
    engine::BeginPoolRole(engine::PoolRole::Images, "agl::TextureDataMgr's replace request");
    InitializePoolContext(pRequest->pool, storageSize, reinterpret_cast<void*>(base));
    engine::EndPoolRole();
    return pRequest;
}

/// f_83537920: the request's description over its resource, its texels in its pool
void FillRequest(ReplaceRequest& request, const TexFileData& description) {
    const u32 size = description.imageSize;
    const nn::gfx::DescriptorSlot slot = request.description.slot;
    detail::CopyDescription(request.description, description, request.GetResource());
    if (description.info.mipCount != 0) detail::PlaceMips(request.description, description.ppMips, description.info.mipCount, request.pTexels);
    request.description.pContainer->pTextureData = reinterpret_cast<nn::util::BinaryBlockHeader*>(request.pTexels);
    void* pTo = reinterpret_cast<void*>(request.pTexels + TextureMemory::HeaderSize);
    std::memcpy(pTo, description.ppMips[0], size);
    if (NvnMemoryPoolObject* pNvnPool = request.pool.GetNvnPool()) {
        nn::gfx::ResourceBackend& backend = nn::gfx::GetResourceBackend();
        if (NN_UTIL_HAS_ANY(backend.MemoryPoolGetFlags(pNvnPool), nn::gfx::NvnMemoryPoolFlags::CpuCached)) backend.MemoryPoolFlushMappedRange(pNvnPool, 0, nn::util::AlignUpToMultiple<u64>(size, 0x40));
    }
    request.description.slot = slot;
}

/// texdata_replace_brti_copy: the texture's description replaced by the request's
void TakeDescription(TextureDataUnit& data, const TexFileData& description) {
    TexFileData copy;
    detail::CopyDescription(copy, description, data.pResource);
    detail::SetDescription(data, copy);
    data.texture.imageSize = description.imageSize;
    data.texture.alignment = description.alignment;
}

/// The request of a texture in a list
ReplaceRequest* FindRequest(sead::OffsetList<ReplaceRequest>& list, const TextureDataUnit& data) {
    for (ReplaceRequest* pRequest : list) {
        if (pRequest->pData == &data) return pRequest;
    }
    return nullptr;
}

}  // namespace

void TextureDataMgr::FinalizeRequest(ReplaceRequest& request, bool finished) {
    if (request.pOwner != nullptr) {
        const u32 hash = detail::HashOf(*request.pData);
        request.pOwner->OnReplaceDone(hash, request.pData->texture, finished);
    }
    sead::Heap* pRequestHeap = request.pHeap;
    FinalizePoolContext(request.pool);
    DestroyPoolContext(request.pool);
    request.~ReplaceRequest();
    pRequestHeap->Free(&request);
}

bool TextureDataMgr::DropReplaceIn(sead::OffsetList<ReplaceRequest>& list, TextureDataUnit& data) {
    ReplaceRequest* pRequest = FindRequest(list, data);
    if (pRequest == nullptr) return false;
    list.erase(pRequest);
    FinalizeRequest(*pRequest, false);
    if (data.pReplace == pRequest) data.pReplace = nullptr;
    return true;
}

void TextureDataMgr::DropReplace(TextureDataUnit& data) {
    DropReplaceIn(replaceRequests, data);
    if (data.pReplace == nullptr) return;
    if (!DropReplaceIn(replacing, data)) DropReplaceIn(replaceRetired, data);
}

ReplaceRequest* TextureDataMgr::MakeRequest(sead::Heap* pRequestHeap, const TexFileData& description, TextureDataUnit& data, ReplaceOwner* pOwner) {
    u64 resourceSize = TextureDataUnit::ResourceSize;
    if (description.pUserDataDic != nullptr && description.pUserDataDic->count != 0) {
        resourceSize += CalcUserDataSize(description.pUserData, description.pUserDataDic->count);
    }
    if (data.resourceSize < resourceSize) return nullptr;
    const u64 page = GetPoolPageSize();
    const u64 alignment = description.alignment > page ? description.alignment : page;
    ReplaceRequest* pRequest = AllocateRequest(pRequestHeap, resourceSize, description.imageSize, alignment);
    if (pRequest == nullptr) return nullptr;
    pRequest->pData = &data;
    pRequest->pOwner = pOwner;
    pRequest->frames = 0;
    FillRequest(*pRequest, description);
    return pRequest;
}

bool TextureDataMgr::StartReplace(sead::Heap* pRequestHeap, const TexNameKey& key, const TexFileData& description, ReplaceOwner* pOwner) {
    const ScopedLock scopedLock(mutex);
    TextureDataUnit* pData = FindData(key);
    if (pData == nullptr) return false;
    DropReplaceIn(replaceRequests, *pData);
    ReplaceRequest* pRequest = MakeRequest(pRequestHeap, description, *pData, pOwner);
    if (pRequest == nullptr) return false;
    replaceRequests.pushBack(pRequest);
    replacePending.store(1);
    return true;
}

bool TextureDataMgr::PutRequestsInPlace() {
    if (replaceRequests.size() == 0) return false;
    const ScopedLock scopedLock(mutex);
    for (auto it = replaceRequests.begin(); it != replaceRequests.end();) {
        ReplaceRequest& request = **it;
        ++it;
        TextureDataUnit& data = *request.pData;
        if (data.pReplace == nullptr) {
            data.pReplace = &request;
        } else if (data.pReplace != &request) {
            continue;
        }
        if (request.frames >= 1) {
            --request.frames;
            continue;
        }
        if (detail::IsLocked(data.memory)) continue;
        // (the host's: the new content, before the texture's objects end and are made again over it) DEVIATION(texture-host-events)
        OnTextureRebind(data, *request.pDescription);
        detail::Unregister(data.texture, false);
        data.Clear(TextureDataUnit::Flag::Registered);
        TakeDescription(data, *request.pDescription);
        detail::Rebind(data, request.pTexels, *request.pDescription, request.pool);
        replaceRequests.erase(&request);
        replacing.pushBack(&request);
        request.frames = ReplaceFrames;
    }
    return true;
}

bool TextureDataMgr::CopyReplaced() {
    if (replacing.size() == 0) return false;
    const ScopedLock scopedLock(mutex);
    if (static_cast<s32>(replacing.size()) <= copiesDone) copiesDone = 0;
    s32 budget = copiesPerFrame > 0 ? copiesPerFrame : INT_MAX;
    s32 index = 0;
    for (auto it = replacing.begin(); it != replacing.end(); ++index) {
        ReplaceRequest& request = **it;
        ++it;
        if (request.frames >= 1) {
            --request.frames;
            continue;
        }
        if (index < copiesDone) continue;
        if (budget-- <= 0) continue;
        TextureDataUnit& data = *request.pData;
        if (detail::IsLocked(data.memory)) continue;
        ++copiesDone;
        const TexFileData& description = *request.pDescription;
        // texdata_replace: a block of the heap, the texels copied into it
        if (!AllocateMemory(data, description.imageSize, description.alignment)) continue;
        std::memcpy(static_cast<u8*>(data.memory.pAddress) + TextureMemory::HeaderSize,
                    reinterpret_cast<const void*>(request.pTexels + TextureMemory::HeaderSize), data.memory.size - TextureMemory::HeaderSize);
        data.Unpin();
        // texdata_rebind_copy: the texture over its block (its image the same: no new content for the host)
        detail::RebindMoved(data, pool);
        replacing.erase(&request);
        replaceRetired.pushBack(&request);
        request.frames = ReplaceFrames;
    }
    return true;
}

bool TextureDataMgr::RetireRequests() {
    if (replaceRetired.size() == 0) return false;
    const ScopedLock scopedLock(mutex);
    for (auto it = replaceRetired.begin(); it != replaceRetired.end();) {
        ReplaceRequest& request = **it;
        ++it;
        if (request.frames >= 1) {
            --request.frames;
            continue;
        }
        TextureDataUnit& data = *request.pData;
        replaceRetired.erase(&request);
        FinalizeRequest(request, true);
        data.pReplace = nullptr;
    }
    return true;
}

bool TextureDataMgr::RunDelayedFrees() {
    if (delayedFrees.size() == 0) return false;
    const ScopedLock scopedLock(delayedFreeMutex);
    for (auto it = delayedFrees.begin(); it != delayedFrees.end();) {
        DelayedFree& record = **it;
        ++it;
        if (record.frames >= 1) {
            --record.frames;
            continue;
        }
        record.memory.Free();
        delayedFrees.erase(&record);
        pUnitHeap->Free(&record);
    }
    return true;
}

bool TextureDataMgr::RunReplaceSteps() {
    const bool retired = RetireRequests();
    const bool copied = CopyReplaced();
    const bool placed = PutRequestsInPlace();
    const bool freed = RunDelayedFrees();
    return !(retired || copied || placed || freed);
}

void TextureDataMgr::OnReplaceMessage(sead::Thread* /*pThread*/, s64 message) {
    if (message == nn::util::ToUnderlying(ThreadMessage::Replace) && replacePending.load() != 0 && RunReplaceSteps()) replacePending.store(0);
}

}  // namespace agl
