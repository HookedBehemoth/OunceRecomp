#include "agl/agl_TexResMgr.h"

#include <new>

#include "agl/agl_TextureRetry.h"
#include "engine/engine_Calls.h"

namespace agl {

namespace {

TexData* TakeTexture(const TexNameKey& key, TextureListener* pListener) {
    TextureData* pData = GetTextureDataMgr().Take(key, pListener);
    return pData ? &pData->texture : nullptr;
}

/// The thread message of a name that took the fallback texture
constexpr s32 Message_Missing = 0x65;
constexpr s32 Block_Blocking = 1;

/// The resource system's results of a load: a file (1 to 4), none to alias (7, 0xc), nothing at all (0xf)
bool IsLoaded(s32 error) {
    return error >= 1 && error <= 4;
}
bool IsMissing(s32 error) {
    return error == 7 || error == 0xc;
}
constexpr s32 Error_Nothing = 0xf;

/// The default texture in place of one that could not be had
TextureRequestResult TakeDefault(const TexResMgr& mgr, TextureListener* pListener) {
    if (!mgr.defaultTexture.HasName()) return {nullptr, TextureRequestResult::Status_Failed};
    return {TakeTexture(mgr.defaultTexture.key, pListener), TextureRequestResult::Status_Failed};
}

/// A missing file: the fallback texture's alias, else the default texture
TextureRequestResult RegisterMissing(TexResMgr& mgr, const TextureFileRequest& request) {
    if (!mgr.fallbackTexture.HasName()) return {};
    if (TexData* pAlias = mgr.FindFallbackAlias(*request.pNameKey)) return {pAlias, TextureRequestResult::Status_Default};
    return TakeDefault(mgr, request.pRequest->pListener);
}

/// A texture that could not be made of its file: one in memory after all, the fallback's alias or the default
TexData* FindInstead(TexResMgr& mgr, const TexNameKey& key, TextureListener* pListener, u32& status) {
    TextureDataMgr& textures = GetTextureDataMgr();
    nn::os::LockMutex(&textures.mutex);
    TexData* pTexture = TakeTexture(key, pListener);
    if (pTexture) {
        status = TextureDataMgr::Result_Found;
    } else if ((pTexture = mgr.FindFallbackAlias(key)) == nullptr) {
        if (mgr.defaultTexture.HasName()) {
            pTexture = TakeTexture(mgr.defaultTexture.key, pListener);
        } else {
            status = TextureRequestResult::Status_Failed;
        }
    }
    nn::os::UnlockMutex(&textures.mutex);
    return pTexture;
}

/// A Replace of the texture in memory with the file's content
TexData* StartReplace(TexResMgr& mgr, const TexNameKey& key, const TexRequest& req, const TexFileData& description) {
    TextureDataMgr& textures = GetTextureDataMgr();
    // (held through the Replace's start; the find takes the lock again)
    nn::os::LockMutex(&textures.mutex);
    TexData* pTexture = textures.Find(key);
    if (pTexture == nullptr) {
        nn::os::UnlockMutex(&textures.mutex);
        return nullptr;
    }
    if (textures.StartReplace(static_cast<sead::Heap*>(mgr.pDevice), key, description, reinterpret_cast<void*>(req.arg40)) &&
        req.arg40 == reinterpret_cast<u64>(&mgr.selfOwner)) {
        mgr.replacedBytes.fetch_add(description.imageSize);
    }
    nn::os::UnlockMutex(&textures.mutex);
    return pTexture;
}

}  // namespace

TextureRequestResult TextureRetryCall::Invoke(const TexRequest& req) const {
    return static_cast<TextureRetry*>(pOwner)->Request(req);
}

TextureFileLoadArg::TextureFileLoadArg(u8 secondRequest)
    : pVirtuals(s_TextureLoadArgVirtuals), pOwnerName("shaftTextureResourceMgr"), second(secondRequest),
      pTarget(s_TextureLoadTarget), pEmptyName(engine::pEmptyString) {}

TexData* TexResMgr::FindFallbackAlias(const TexNameKey& key) {
    s32 result = TextureDataMgr::Result_NotFound;
    TexData* pAlias = GetTextureDataMgr().MakeAlias(key, fallbackTexture.key, nullptr, &result);
    if (result == TextureDataMgr::Result_NoUnit) return nullptr;
    if (missingNamesCap == 0) return pAlias;

    nn::os::LockMutex(&missingNamesMutex);
    if (missingNamesCount < missingNamesCap) {
        s32 index = missingNamesStart + missingNamesCount++;
        if (index >= missingNamesCap) index -= missingNamesCap;
        auto* pName = new (&pMissingNames[index]) sead::FixedSafeString<0x100>();
        pName->copy(key.pName);
    }
    nn::os::UnlockMutex(&missingNamesMutex);
    SendThreadMessage(pRetryThread, Message_Missing, Block_Blocking);
    return pAlias;
}

TextureRequestResult RegisterTextureFile(const TextureFileRequest& request, const TexFileData* pDescription, s32 error) {
    TexResMgr& mgr = *request.pMgr;
    const TexRequest& req = *request.pRequest;
    TextureDataMgr& textures = GetTextureDataMgr();
    if (!IsLoaded(error)) {
        if (IsMissing(error)) return RegisterMissing(mgr, request);
        if (error == Error_Nothing || !mgr.errorTexture.HasName()) return {};
        return {TakeTexture(mgr.errorTexture.key, req.pListener), 0};
    }

    // (the file of an alias is registered for no one: the alias gets the listener)
    const bool isOwnFile = *request.pFileKey == *request.pNameKey;
    TextureListener* pListener = isOwnFile ? req.pListener : nullptr;
    TexData* pTexture;
    u32 status;
    if (pDescription == nullptr) {
        if (!mgr.errorTexture.HasName()) return {};
        pTexture = TakeTexture(mgr.errorTexture.key, pListener);
        if (pTexture == nullptr) return {};
        status = 0;
    } else if (req.second == 1) {
        pTexture = StartReplace(mgr, *request.pFileKey, req, *pDescription);
        if (pTexture == nullptr) return {};
        status = TextureRequestResult::Status_Registered;
    } else {
        s32 result = TextureRequestResult::Status_Registered;
        pTexture = textures.Acquire(*pDescription, *request.pFileKey, pListener, &result);
        status = static_cast<u32>(result);
        if (pTexture == nullptr) {
            if (result == TextureDataMgr::Result_NoUnit) {
                if (!mgr.defaultTexture.HasName()) return {nullptr, TextureRequestResult::Status_Failed};
                pTexture = TakeTexture(mgr.defaultTexture.key, pListener);
            } else if (mgr.fallbackTexture.HasName()) {
                pTexture = FindInstead(mgr, *request.pFileKey, pListener, status);
            }
            if (pTexture == nullptr) return {nullptr, status};
        }
    }
    if (isOwnFile) return {pTexture, status};

    // the request's name: an alias of the file's texture
    if (req.second == 1) {
        if (TexData* pAlias = textures.Find(*request.pNameKey)) return {pAlias, status};
        if (!mgr.defaultTexture.HasName()) return {nullptr, TextureRequestResult::Status_Failed};
        return {textures.Find(mgr.defaultTexture.key), TextureRequestResult::Status_Failed};
    }
    s32 aliasResult = TextureDataMgr::Result_NotFound;
    TexData* pAlias = textures.MakeAlias(*request.pNameKey, *request.pFileKey, req.pListener, &aliasResult);
    if (aliasResult != TextureDataMgr::Result_NoUnit) return {pAlias, status};
    textures.Release(*request.pFileKey, nullptr);
    return TakeDefault(mgr, req.pListener);
}

const char* TexResMgr::FindUnifiedName(const char* pName) const {
    const char* pUnified = useUnifyTable == 1 && pUnifyTable ? pUnifyTable->Find(pName) : nullptr;
    return pUnified ? pUnified : pName;
}

TextureRequestResult TexResMgr::Request(const TexRequest& req, u32 flags) {
    if ((flags & RequestFlag_Retry) && IsMemberCallSet(retryCall)) return retryCall.Invoke(req);

    const TexNameKey nameKey = TexNameKey::Make(req.pName);
    const TexNameKey fileKey = TexNameKey::Make(FindUnifiedName(req.pName));
    if ((req.second & 1) == 0) {
        if (TextureData* pData = GetTextureDataMgr().Take(nameKey, req.pListener)) {
            // the texture it stands for is in use as well
            if (!(fileKey == nameKey)) GetTextureDataMgr().Take(fileKey, nullptr);
            const TexData* pFallback = fallbackTexture.pTexture;
            const u8* pFallbackTexels = pFallback ? pFallback->ppMips[0] : nullptr;
            TextureRequestResult result;
            result.pTexture = &pData->texture;
            result.status = pData->texture.ppMips[0] == pFallbackTexels ? TextureRequestResult::Status_Default : TextureRequestResult::Status_Ready;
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
    const TextureFileLoadArg arg(req.second);
    s32 error = -1;
    const TexFileData* pDescription = nullptr;
    if (void* pResource = LoadResource(handle, path, arg, error)) {
        if (const auto* pFile = static_cast<const u8*>(CastTextureFileResource(pResource))) {
            // (the resource's file data, +0x08; the texture file's textures, +0x28)
            const void* pFileData = *reinterpret_cast<const void* const*>(pFile + 8);
            const auto* pTextures = static_cast<const u8*>(GetResTextureFile(pFileData));
            pDescription = **reinterpret_cast<const TexFileData* const* const*>(pTextures + 0x28);
        }
    }
    const TextureFileRequest fileRequest{this, &fileKey, &nameKey, &req};
    const TextureRequestResult result = RegisterTextureFile(fileRequest, pDescription, error);
    ReleaseTextureFile(handle);
    return result;
}

}  // namespace agl
