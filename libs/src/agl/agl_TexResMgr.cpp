#include "agl/agl_TexResMgr.h"
#include "engine/engine_Deviation.h"

#include <algorithm>

namespace agl {

namespace {

constexpr char kEmptyString[] = "";

bool NamesEqual(const char* a, const char* b) {
    if (a == b) return true;
    u64 left = 0x400001;
    for (;;) {
        const u8 ca = static_cast<u8>(*a++);
        const u8 cb = static_cast<u8>(*b++);
        if (ca != cb) return false;
        if (ca == 0) return true;
        if (--left == 0) return false;
    }
}

}  // namespace

// The game asks the resolver object at +0x1b8 (its slots +0x08, then +0x00: g3d_res_unbind_textures)
bool TexResMgr::IsNameResolverEnabled() const {
    return nameResolver.IsSet();
}

void TexResMgr::ResolveName(sead::BufferedSafeString& name, const char** ppFileName, const char** ppTextureName,
                            const ResFileTex* pFile) {
    nameResolver.Resolve(name, ppFileName, ppTextureName, pFile);
}

void TexResMgr::ReleaseTexture(const TexNameKey& key, TextureListener* pListener) {
    GetTextureDataMgr().Release(key, pListener);
}

// texres_release_with_unified
bool TexResMgr::ReleaseWithUnified(const TexNameKey& key, TextureListener* pListener) {
    const char* const pUnified = useUnifyTable == 1 && pUnifyTable != nullptr ? pUnifyTable->Find(key.pName) : nullptr;
    const s32 left = GetTextureDataMgr().Release(key, pListener);
    if (pUnified == nullptr || pUnified[0] == '\0') return left >= 0;
    const TexNameKey unified = TexNameKey::Make(pUnified);
    if (unified == key) return left >= 0;
    const s32 unifiedLeft = GetTextureDataMgr().Release(unified, nullptr);
    return left >= 0 && unifiedLeft >= 0;
}

// texres_release_by_name
bool ReleaseTextureByName(TexResMgr* pMgr, const char* const& pName, TextureListener* pListener) {
    return pMgr->ReleaseWithUnified(TexNameKey::Make(pName), pListener);
}

u32 TexResMgr::BindMaterialAnimTexture(const ResMaterialAnim* pAnim, s32 index, const ResFileTex* pFile, TextureListener* pListener,
                                       u8 secondRequest, u64 arg40, u64 dummyOwner) {
    BindTexturesArg arg;
    arg.pFile = const_cast<ResFileTex*>(pFile);
    arg.pListener = pListener;
    arg.secondRequest = secondRequest & 1u;
    arg.arg40 = arg40;
    arg.dummyOwner = dummyOwner;
    return BindNamedTexture(arg, *pAnim->ppTextureNames[index], &pAnim->ppViews[index], &pAnim->pSlots[index]);
}

bool TexResMgr::BindNamedTexture(const BindTexturesArg& arg, const ResString& textureName, const nn::gfx::TextureView** ppView,
                                 nn::gfx::DescriptorSlot* pSlot) {
    sead::FixedSafeString<0x7e> name;
    const char* pFileName = arg.pFile->pName->text;
    const char* pTextureName = textureName.text;
    if (IsNameResolverEnabled()) {
        ResolveName(name, &pFileName, &pTextureName, arg.pFile);
    } else {
        name.copy(pTextureName);
    }
    name.getBuffer()[name.getBufferSize() - 1] = '\0';
    pPath[pathCap - 1] = '\0';

    TexRequest request;
    request.pPrefix = pPath;
    request.pName = name.cstr();
    request.pListener = arg.pListener;
    request.dummyOwner = arg.dummyOwner;
    const TexData* pTexture = RequestTexture(request, 1);
    if (pTexture == nullptr) return false;

    const TexNameLockGuard guard(*this, TexNameKey::Make(name.cstr()));
    if (arg.secondRequest) {
        request.pPrefix = kEmptyString;
        request.second = 1;
        request.arg40 = arg.arg40;
        RequestTexture(request, 1);
    }
    *ppView = pTexture->pView;
    *pSlot = pTexture->slot;
    return true;
}

bool TexResMgr::BindMaterialTexture(const BindTexturesArg& arg, ResMaterialTex& material, u32 index) {
    return BindNamedTexture(arg, *material.ppTextureNames[index], &material.ppViews[index], &material.pSlots[index]);
}

bool TexResMgr::BindMaterialTextures(const BindTexturesArg& arg, s32& bound) {
    for (u32 m = 0; m < arg.pFile->modelCount; ++m) {
        ResModelTex& model = arg.pFile->pModels[m];
        for (u32 i = 0; i < model.materialCount; ++i) {
            ResMaterialTex& material = model.pMaterials[i];
            for (u32 t = 0; t < material.textureCount; ++t) {
                if (!BindMaterialTexture(arg, material, t)) return false;
                ++bound;
            }
        }
    }
    return true;
}

bool TexResMgr::BindAnimTexture(const BindTexturesArg& arg, const ResMaterialAnim& anim, s32 texture, s32& bound) {
    const u32 result = BindMaterialAnimTexture(&anim, texture, arg.pFile, arg.pListener, arg.secondRequest, arg.arg40,
                                               arg.dummyOwner);
    if (!(result & 1u)) return false;
    ++bound;
    return true;
}

/// The textures an animation shows at a frame, each once
s32 ResMaterialAnim::CollectTextures(s32 (&textures)[ResMaterialAnim::kMaxUnique], f32 frame) const {
    s32 count = 0;
    for (u32 m = 0; m < perMaterialCount; ++m) {
        const ResPerMaterialAnim& material = pPerMaterial[m];
        for (u32 p = 0; p < material.patternCount; ++p) {
            const ResPatternInfo& info = material.pPatternInfos[p];
            s32 texture;
            if (info.curveIndex == ResPatternInfo::kConstant) {
                texture = material.pConstants[info.constantIndex].value;
            } else {
                CurveCache cache{};
                cache.start = CurveCache::NoFrame;
                texture = material.pCurves[info.curveIndex].EvalInt(cache, frame);
            }
            if (texture == -1 || count == ResMaterialAnim::kMaxUnique) continue;
            if (std::find(textures, textures + count, texture) == textures + count) textures[count++] = texture;
        }
    }
    return count;
}

bool TexResMgr::BindListedAnimTextures(const BindTexturesArg& arg, const ResMaterialAnim& anim, s32& bound) {
    bool ok = true;
    for (s32 i = 0; i < arg.animCount; ++i) {
        if (!NamesEqual(anim.pName->text, arg.ppAnimNames[i])) continue;
        s32 textures[ResMaterialAnim::kMaxUnique];
        const s32 count = anim.CollectTextures(textures, arg.pAnimFrames[i]);
        for (s32 t = 0; t < count && ok; ++t) ok = BindAnimTexture(arg, anim, textures[t], bound);
    }
    return ok;
}

bool TexResMgr::BindAnimTextures(const BindTexturesArg& arg, s32& bound) {
    for (u32 i = 0; i < arg.pFile->materialAnimCount; ++i) {
        const ResMaterialAnim& anim = arg.pFile->pMaterialAnims[i];
        bool listed = false;
        for (s32 n = 0; n < arg.animCount && !listed; ++n) listed = NamesEqual(anim.pName->text, arg.ppAnimNames[n]);
        if (arg.listedOnly) {
            if (listed && !BindListedAnimTextures(arg, anim, bound)) return false;
        } else if (!listed) {
            for (u32 t = 0; t < anim.textureCount; ++t) {
                if (!BindAnimTexture(arg, anim, static_cast<s32>(t), bound)) return false;
            }
        }
    }
    return true;
}

u32 TexResMgr::BindResTextures(const BindTexturesArg& arg) {
    s32 bound = 0;
    const bool ok = (arg.bindMaterials != 1 || BindMaterialTextures(arg, bound)) &&
                    (arg.bindAnims != 1 || BindAnimTextures(arg, bound));
    if (!ok) Rollback(arg, static_cast<u32>(bound));
    return ok;
}

u32 BindResTextures(TexResMgr& mgr, const BindTexturesArg& arg) {
    return mgr.BindResTextures(arg);
}

}  // namespace agl
