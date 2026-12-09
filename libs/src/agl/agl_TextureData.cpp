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

u64 CalcUserDataSize(const void* pUserData, s32 count) {
    // An entry: its name (a ResString), its values (+0x08), their count (+0x10) and their type (+0x14): 0 integers,
    // 1 floats, 2 strings, 3 bytes. Each name and string a copy, 8-byte aligned, of its length, its text and an end.
    struct Entry {
        const u8* pName;
        const void* pValues;
        s32 count;
        u8 type;
        u8 unk15[0x2b];
    };
    static_assert(sizeof(Entry) == 0x40);
    constexpr u64 MaxLength = 0x400000;
    const auto stringSize = [](const u8* pString) -> u64 {
        const char* pText = reinterpret_cast<const char*>(pString + 2);
        if (pText[0] == '\0') return 8;
        u64 length = 0;
        while (length != MaxLength && pText[1 + length] != '\0') ++length;
        length = length == MaxLength ? 0 : length + 1;
        return (length + 0xa) & 0x7ffffff8;
    };
    if (count == 0) return 0;
    const auto* pEntries = static_cast<const Entry*>(pUserData);
    const u64 entries = static_cast<u32>(count);
    u64 size = ((static_cast<u64>((static_cast<u32>(count) << 4) + 0x1c) + 7) & 0x1fffffff0ull) + (entries << 6);
    for (u64 i = 0; i < entries; ++i) {
        const Entry& entry = pEntries[i];
        size = (size + stringSize(entry.pName) + 7) & ~u64{7};
        const s64 values = entry.count;
        switch (entry.type) {
        case 0:
        case 1:
            size += static_cast<u64>(values) << 2;
            break;
        case 2:
            size += static_cast<u64>(values) << 3;
            for (s64 v = 0; v < values; ++v) size += stringSize(static_cast<const u8* const*>(entry.pValues)[v]);
            break;
        case 3:
            size += static_cast<u32>(values);
            break;
        default:
            break;
        }
    }
    return size;
}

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

TexData* TextureDataMgr::Find(const TexNameKey& key) {
    const ScopedLock scopedLock(mutex);
    TextureData* pData = FindData(key);
    return pData ? &pData->texture : nullptr;
}

}  // namespace agl
extern "C" void (*g_texdiag)(const char*);
void (*g_texdiag)(const char*) = nullptr;
#include <cstdio>
namespace agl {
static void TexDiag(const char* what, const TextureData* pData, const TextureListener* pListener, const char* pKeyName) {
    if (g_texdiag == nullptr || pListener == nullptr) return;
    char line[320];
    std::snprintf(line, sizeof line, "TEXDIAG %s td %p '%s' L %p (prev %p next %p user %p [%llx] arg %p) refs %u listeners %u", what, (const void*)pData,
                  pKeyName ? pKeyName : "?", (const void*)pListener, (void*)pListener->link.prev, (void*)pListener->link.next,
                  (void*)pListener->pUser, pListener->pUser ? (unsigned long long)*reinterpret_cast<const u64*>(pListener->pUser) : 0ull, pListener->pArg, pData ? pData->references : 0u, pData ? pData->listeners.size() : 0u);
    g_texdiag(line);
}
void TextureDataMgr::AddReference(TextureData& data, TextureListener* pListener) {
    static bool once = false;
    if (!once && g_texdiag && pListener) { once = true; char l[128]; std::snprintf(l, sizeof l, "TEXDIAG tdm %p", (void*)this); g_texdiag(l); }
    TexDiag(pListener && (pListener->link.prev || pListener->link.next) ? "add ALREADY-LINKED" : "add", &data, pListener,
            data.texture.pName ? reinterpret_cast<const char*>(data.texture.pName) + 2 : nullptr);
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

TexData* TextureDataMgr::Acquire(const TexFileData& description, const TexNameKey& key, TextureListener* pListener, s32* pResult) {
    const bool held = nn::os::IsMutexLockedByCurrentThread(&mutex);
    nn::os::LockMutex(&mutex);
    if (TextureData* pFound = FindData(key)) {
        AddReference(*pFound, pListener);
        nn::os::UnlockMutex(&mutex);
        if (!held) WaitUntilReady(*pFound);
        if (pResult) *pResult = Result_Found;
        return &pFound->texture;
    }
    nn::os::UnlockMutex(&mutex);

    constexpr u64 ResourceSize = 0x1d0;
    u64 size = ResourceSize;
    if (description.pUserDataDic && description.pUserDataDic->count != 0) {
        size = CalcUserDataSize(description.pUserData, description.pUserDataDic->count) + ResourceSize;
    }
    TextureData* pData = AllocateTextureData(*this, size);
    if (pData == nullptr) {
        if (pResult) *pResult = Result_NoUnit;
        return nullptr;
    }
    const s32 result = CreateTexture(*this, pData, description, description.ppMips[0], key, pListener);
    if (pResult) *pResult = result;
    return result >= 1 ? &pData->texture : nullptr;
}

TexData* TextureDataMgr::AcquireFromInfo(const TextureInfoArg& info, const TexNameKey& key, TextureListener* pListener, s32* pResult) {
    if (TextureData* pFound = Take(key, pListener)) {
        if (pResult) *pResult = Result_Found;
        return &pFound->texture;
    }
    constexpr u64 ResourceSize = 0x1d0;
    u64 size = ResourceSize;
    if (info.pUserData) size = CalcUserDataSize(info.pUserData, info.userDataCount) + ResourceSize;
    TextureData* pData = AllocateTextureData(*this, size);
    if (pData == nullptr) {
        if (pResult) *pResult = Result_NoUnit;
        return nullptr;
    }
    const s32 result = CreateTextureFromInfo(*this, pData, info, info.pTexels, key, pListener);
    if (pResult) *pResult = result;
    return result >= 1 ? &pData->texture : nullptr;
}

s32 TextureDataMgr::Release(const TexNameKey& key, TextureListener* pListener) {
    const ScopedLock scopedLock(mutex);
    TextureData* pData = FindData(key);
    TexDiag(pData == nullptr ? "rel MISSING" : pData->cacheLink.isLinked() ? "rel CACHED" : "rel", pData, pListener, key.pName);
    if (pData == nullptr || pData->cacheLink.isLinked()) return -1;
    if (pListener) pData->listeners.erase(pListener);
    if (--pData->references != 0) return pData->references;
    // the listeners left keep their references
    if (pData->listeners.size() != 0) {
        pData->references = static_cast<u16>(pData->listeners.size());
        return pData->references;
    }
    if (!pData->shareLink.isLinked()) MarkTextureMemoryEvictable(pData->memory, true);
    if (pData->shareLink.prev != nullptr) {
        // (an alias: its memory is its target's)
        EvictTexture(*this, *pData);
        return 0;
    }
    cache.pushBack(pData);
    return pData->references;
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
