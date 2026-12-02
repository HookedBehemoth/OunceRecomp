#include "agl/agl_TextureRetry.h"

#include <cstring>

#include "nn/os/os_Tick.h"

namespace agl {

namespace {

/// The textures a material draws itself
bool IsRuntimeTexture(const char* pName) {
    return std::strcmp(pName, "MaterialAlb") == 0 || std::strcmp(pName, "MaterialCmb") == 0;
}

}  // namespace

TextureRequestResult TextureRetryCall::Request(const TexRequest& req) {
    return pOwner->Request(req);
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

}  // namespace agl
