#include "agl/agl_TextureRetry.h"

#include <algorithm>
#include <cstring>

#include "nn/os/os_Tick.h"
#include "nn/util/util_Hash.h"

namespace agl {

namespace {

/// The textures a material draws itself
bool IsRuntimeTexture(const char* pName) {
    return std::strcmp(pName, "MaterialAlb") == 0 || std::strcmp(pName, "MaterialCmb") == 0;
}

}  // namespace

void ThreadRequestLog::AddPath(u64 hash) {
    if (pathCount == PathCapacity) return;
    u64* const pEnd = pathHashes + pathCount;
    u64* const pPlace = std::lower_bound(pathHashes, pEnd, hash);
    if (pPlace != pEnd && *pPlace == hash) return;
    std::copy_backward(pPlace, pEnd, pEnd + 1);
    *pPlace = hash;
    ++pathCount;
}

// texres_note_requested_path
void NoteRequestedPath(const sead::SafeString& path) {
    if (path.cstr()[0] == '\0') return;
    auto* const pLog = reinterpret_cast<ThreadRequestLog*>(nn::os::GetTlsValue(s_RequestLogSlot));
    if (pLog == nullptr) return;
    pLog->AddPath(nn::util::CalculateMurmurHash64A(path.cstr(), static_cast<usize>(path.calcLength()), 0));
}

TextureRequestResult TextureRetry::RequestAgain(const TexRequest& req) {
    sead::FixedSafeString<0x100> path;
    path.format("Tex/%s.bntx", req.pName);
    NoteRequestedPath(path);

    TexRequest again = req;
    again.pPrefix = "Tex";
    again.dummyOwner = 0;
    // (half a second apart, while the heap has free blocks its compaction can join into room for the texture)
    TextureRequestResult result;
    for (s32 i = 0; i < MaxTries; ++i) {
        result = pTexResMgr->Request(again, 0);
        if (result.pTexture || result.status == 0) return result;
        if (GetTextureDataMgr().pHeap->CountFreeBlocks() < MinFreeBlocks) break;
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
        result.pTexture = GetTextureDataMgr().MakeAlias(TexNameKey::Make(req.pName), TexNameKey::Make("DummyTextureForEvent"), nullptr, nullptr);
        result.status = TextureRequestResult::Status_Ready;
    }
    return result;
}

void TexResMgr::OnRetryMessage(sead::Thread* /*pThread*/, s64 message) {
    constexpr s64 Message_Missing = 0x65;
    if (message != Message_Missing) return;
    static const s64 s_TickFrequency = nn::os::GetSystemTickFrequency();
    // (while the Replaces it started are over the limit, and one runs)
    if ((retryNoWait & 1) == 0) {
        do {
            if (replacedBytes.load() < retryByteLimit || retryBusy.load() == 0) break;
            nn::os::SleepThread(nn::os::ConvertToTimeSpan(nn::os::Tick{s_TickFrequency / 10000}));
        } while (retryNoWait != 1);
    }
    sead::FixedSafeString<0x100> name;
    nn::os::LockMutex(&missingNamesMutex);
    if (missingNamesCount == 0) {
        nn::os::UnlockMutex(&missingNamesMutex);
        return;
    }
    name.copy(pMissingNames[missingNamesStart].cstr());
    if (++missingNamesStart >= missingNamesCap) missingNamesStart = 0;
    --missingNamesCount;
    nn::os::UnlockMutex(&missingNamesMutex);

    retryBusy.store(1);
    pPath[pathCap - 1] = '\0';
    TexRequest req;
    req.pPrefix = pPath;
    req.pName = name.cstr();
    req.second = 1;
    req.arg40 = reinterpret_cast<u64>(&selfOwner);
    const TextureRequestResult result = Request(req, RequestFlag_Retry);
    if (result.pTexture == nullptr) {
        retryBusy.store(0);
        if (result.status != 0) nn::os::SleepThread(nn::os::ConvertToTimeSpan(nn::os::Tick{s_TickFrequency / 1000}));
    }
    if (missingNamesCount != 0) pRetryThread->SendMessage(Message_Missing, sead::MessageQueue::BlockType::NoBlock);
}

}  // namespace agl
