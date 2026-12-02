#include "agl/agl_TexResMgr.h"

namespace agl {

const char* TexResMgr::FindUnifiedName(const char* pName) const {
    const char* pUnified = useUnifyTable == 1 && pUnifyTable ? pUnifyTable->Find(pName) : nullptr;
    return pUnified ? pUnified : pName;
}

TextureRequestResult TexResMgr::Request(const TexRequest& req, u32 flags) {
    if ((flags & RequestFlag_Retry) && GetRetryCall().IsSet()) return GetRetryCall().Request(req);

    const TexNameKey nameKey = TexNameKey::Make(req.pName);
    const TexNameKey fileKey = TexNameKey::Make(FindUnifiedName(req.pName));
    if ((req.second & 1) == 0) {
        if (TextureData* pData = GetTextureDataMgr().Take(nameKey, req.pListener)) {
            // the texture it stands for is in use as well
            if (!(fileKey == nameKey)) GetTextureDataMgr().Take(fileKey, nullptr);
            const u8* pDefaultTexels = pDefaultTexture ? pDefaultTexture->ppMips[0] : nullptr;
            TextureRequestResult result;
            result.pTexture = &pData->texture;
            result.status = pData->texture.ppMips[0] == pDefaultTexels ? TextureRequestResult::Status_Default : TextureRequestResult::Status_Ready;
            return result;
        }
    }

    const char* pFolder = req.pPrefix;
    if (pFolder[0] == '\0') {
        pPath[pathCap - 1] = '\0';
        pFolder = pPath;
    }
    sead::FixedSafeString<0x100> path;
    path.format("%s/%s.bntx", pFolder, fileKey.pName);
    path.terminate();

    TextureFileHandle handle;
    s32 error = -1;
    const TexData* pDescription = LoadTextureFile(handle, path, req.second, error);
    const TextureFileRequest fileRequest{this, &fileKey, &nameKey, &req};
    const TextureRequestResult result = RegisterTextureFile(fileRequest, pDescription, error);
    ReleaseTextureFile(handle);
    return result;
}

}  // namespace agl
