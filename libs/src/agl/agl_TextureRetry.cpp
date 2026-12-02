#include "agl/agl_TextureRetry.h"

#include <cstring>

#include "nn/os/os_Tick.h"

namespace agl {

namespace {

TexNameKey MakeNameKey(const char* pName) {
    TexNameKey key;
    key.hash = CalcTextureNameHash(pName);
    key.pName = pName;
    return key;
}

/// The textures a material draws itself
bool IsRuntimeTexture(const char* pName) {
    return std::strcmp(pName, "MaterialAlb") == 0 || std::strcmp(pName, "MaterialCmb") == 0;
}

}  // namespace

s32 LoadQueue::CountWaiting() {
    const bool needsLock = !nn::os::IsWriteLockHeldByCurrentThread(&lock);
    if (needsLock) nn::os::AcquireReadLock(&lock);
    s32 count = 0;
    const LoadQueueBlock* pBlock = pFirst;
    do {
        if (pBlock->state == LoadQueueBlock::Waiting) ++count;
        pBlock = pBlock->size != 0 ? pBlock + pBlock->size : nullptr;
    } while (pBlock != pEnd);
    if (needsLock) nn::os::ReleaseReadLock(&lock);
    return count;
}

TexData* TextureDataMgr::Find(const char* pName) {
    const u32 hash = CalcTextureNameHash(pName);
    TexData* pFound = nullptr;
    nn::os::LockMutex(&mutex);
    const TextureNameNode* pNode = pRoot;
    while (pNode) {
        const s32 order = hash != pNode->key.hash ? (hash < pNode->key.hash ? -1 : 1) : std::strcmp(pName, pNode->key.pName);
        if (order == 0) {
            if (pNode->pTexture) pFound = &pNode->pTexture->texture;
            break;
        }
        pNode = order < 0 ? pNode->pLess : pNode->pGreater;
    }
    nn::os::UnlockMutex(&mutex);
    return pFound;
}

TextureRequestResult TextureRetry::RequestAgain(const TexRequest& req) {
    sead::FixedSafeString<0x100> path;
    path.format("Tex/%s.bntx", req.pName);
    NoteRequestedPath(path);

    TexRequest again = req;
    again.pPrefix = "Tex";
    again.dummyOwner = 0;
    TextureRequestResult result;
    for (s32 i = 0; i < MaxTries; ++i) {
        result = RequestTextureResource(*pTexResMgr, again, 0);
        if (result.pTexture || result.status == 0) return result;
        if (GetTextureDataMgr().pLoadQueue->CountWaiting() < MinWaiting) break;
        static const s64 s_TickFrequency = nn::os::GetSystemTickFrequency();
        nn::os::SleepThread(nn::os::ConvertToTimeSpan(nn::os::Tick{s_TickFrequency / 2}));
    }
    flags.fetch_or(Flag_LoadFailed);
    return result;
}

TextureRequestResult TextureRetry::Request(const TexRequest& req) {
    if (req.second == 1 && IsRuntimeTexture(req.pName)) {
        TextureRequestResult result;
        result.pTexture = GetTextureDataMgr().Find(req.pName);
        result.status = result.pTexture ? TextureRequestResult::Status_Ready : 0;
        return result;
    }
    TextureRequestResult result = RequestAgain(req);
    if (result.pTexture == nullptr && req.dummyOwner != 0) {
        result.pTexture = MakeTextureAlias(GetTextureDataMgr(), MakeNameKey(req.pName), MakeNameKey("DummyTextureForEvent"));
        result.status = TextureRequestResult::Status_Ready;
    }
    return result;
}

}  // namespace agl
