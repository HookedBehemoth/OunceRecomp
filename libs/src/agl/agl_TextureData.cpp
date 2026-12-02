#include "agl/agl_TextureData.h"

#include "nn/os/os_Tick.h"

namespace agl {

namespace {

class ScopedLock {
public:
    explicit ScopedLock(nn::os::MutexType& mutex) : m_Mutex(mutex) { nn::os::LockMutex(&m_Mutex); }
    ~ScopedLock() { nn::os::UnlockMutex(&m_Mutex); }
    ScopedLock(const ScopedLock&) = delete;
    ScopedLock& operator=(const ScopedLock&) = delete;

private:
    nn::os::MutexType& m_Mutex;
};

constexpr s64 WaitsPerSecond = 10000;

void WaitUntilReady(const TextureData& data) {
    while ((data.flags & TextureData::Flag_Ready) == 0) {
        static const s64 s_TickFrequency = nn::os::GetSystemTickFrequency();
        nn::os::SleepThread(nn::os::ConvertToTimeSpan(s_TickFrequency / WaitsPerSecond));
    }
}

}  // namespace

s32 TextureHeap::CountFreeBlocks() {
    const bool needsLock = !nn::os::IsWriteLockHeldByCurrentThread(&lock);
    if (needsLock) nn::os::AcquireReadLock(&lock);
    s32 count = 0;
    const TextureHeapBlock* pBlock = pFirst;
    do {
        if (pBlock->state == TextureHeapBlock::Free) ++count;
        pBlock = pBlock->size != 0 ? pBlock + pBlock->size : nullptr;
    } while (pBlock != pEnd);
    if (needsLock) nn::os::ReleaseReadLock(&lock);
    return count;
}

void TextureMemory::Share(const TextureMemory& other) {
    pAddress = other.pAddress;
    size = other.size;
    heapAndFlags = (other.heapAndFlags & ~OwnFlags) | (heapAndFlags & OwnFlags);
}

void TextureData::ShareMemory(TextureData& other) {
    sead::ListNode* pLast = &other.shareLink;
    while (pLast->next) pLast = pLast->next;
    shareLink.insertAfter(*pLast);
    memory.Share(other.memory);
    unk04.exchange(0);
}

TextureData* TextureDataMgr::FindData(const TexNameKey& key) const {
    const auto* pNode = textures.Find(key);
    return pNode ? pNode->value : nullptr;
}

TexData* TextureDataMgr::Find(const char* pName) {
    const ScopedLock scopedLock(mutex);
    TextureData* pData = FindData(TexNameKey::Make(pName));
    return pData ? &pData->texture : nullptr;
}

void TextureDataMgr::AddReference(TextureData& data, TextureListener* pListener) {
    if (data.references++ == 0 && data.cacheLink.isLinked()) {
        if (data.shareLink.prev == nullptr) MarkTextureMemoryEvictable(data.memory, false);
        cache.erase(&data);
    }
    if (pListener) data.listeners.pushBack(pListener);
}

TextureData* TextureDataMgr::Take(const TexNameKey& key, TextureListener* pListener) {
    const bool held = nn::os::IsMutexLockedByCurrentThread(&mutex);
    TextureData* pData;
    {
        const ScopedLock scopedLock(mutex);
        pData = FindData(key);
        if (pData == nullptr) return nullptr;
        AddReference(*pData, pListener);
    }
    if (!held) WaitUntilReady(*pData);
    return pData;
}

TexData* TextureDataMgr::MakeAlias(const TexNameKey& alias, const TexNameKey& target, TextureListener* pListener, s32* pResult) {
    const ScopedLock scopedLock(mutex);
    s32 result = Result_NotFound;
    if (pResult == nullptr) pResult = &result;
    TextureData* pTarget = FindData(target);
    if (pTarget == nullptr) {
        *pResult = Result_NotFound;
        return nullptr;
    }
    TextureData* pData = FindData(alias);
    const bool known = pData != nullptr;
    if (known) {
        DropTextureReplace(*this, *pData);
        if (pData->memory.pAddress && !pData->SharesMemory() && pData->references != 0) FreeTextureMemoryLater(*this, *pData);
        DestroyTexture(*pData, false);
    } else {
        constexpr u64 AliasResourceSize = 0x1d0;
        pData = AllocateTextureData(*this, AliasResourceSize);
        if (pData == nullptr) {
            *pResult = Result_NoUnit;
            return nullptr;
        }
    }
    pData->ShareMemory(*pTarget);
    *pResult = CreateTexture(*this, pData, pTarget->texture, nullptr, alias, pListener);
    if (known) {
        for (TextureListener* pItem : pData->listeners) pItem->pUser->OnTextureChanged(pData->texture, pItem->pArg);
    }
    return *pResult > 0 ? &pData->texture : nullptr;
}

}  // namespace agl
