#include <cstring>

#include "agl/agl_DrawContext.h"
#include "nn/util/util_Hash.h"

namespace agl {

const char* UnifyTexTable::Find(const char* pName) const {
    const u32 hash = nn::util::CalculateMurmur3Hash32(pName, 0);
    const u32 mask = hashCount - 1;
    const u32 bucket = hash & mask;
    const Node* pNode = ppBuckets[bucket < bucketCount ? bucket : 0];
    if (pNode == nullptr) return nullptr;
    for (pNode = pNode->pNext; pNode && (pNode->hash & mask) == bucket; pNode = pNode->pNext) {
        if (pNode->hash == hash && std::strcmp(pNode->pName, pName) == 0) return pNode->pTarget;
    }
    return nullptr;
}

namespace {

TexNameKey MakeNameKey(const char* pName) {
    TexNameKey key;
    key.hash = CalcTextureNameHash(pName);
    key.pName = pName;
    return key;
}

bool IsSame(const TexNameKey& a, const TexNameKey& b) {
    return a.hash == b.hash && (a.pName == b.pName || std::strcmp(a.pName, b.pName) == 0);
}

bool IsListed(const BindTexturesArg& arg, const ResMaterialAnim& anim, s32 index) {
    return std::strcmp(anim.pName->text, arg.ppAnimNames[index]) == 0;
}

}  // namespace

void TexResMgr::ReleaseNamedTexture(const BindTexturesArg& arg, const ResString& textureName, const nn::gfx::TextureView* pView) {
    sead::FixedSafeString<0x7e> name;
    const char* pFileName = arg.pFile->pName->text;
    const char* pTextureName = textureName.text;
    if (IsNameResolverEnabled()) {
        ResolveName(name, &pFileName, &pTextureName, arg.pFile);
    } else {
        name.copy(pTextureName);
    }
    name.getBuffer()[name.getBufferSize() - 1] = '\0';
    TexHandle handle;
    FindHandle(handle, MakeNameKey(name.cstr()));

    const auto* pBound = static_cast<const BoundTextureView*>(static_cast<const void*>(pView));
    const BoundTexture* pTexture = pBound ? pBound->pTexture : nullptr;
    if (pTexture) {
        const char* pUnified = useUnifyTable == 1 && pUnifyTable ? pUnifyTable->Find(name.cstr()) : nullptr;
        sead::FixedSafeString<0x7e> boundName;
        boundName.copy(pTexture->pName->text);
        const TexNameKey bound = MakeNameKey(boundName.cstr());
        ReleaseTexture(bound, arg.arg28);
        // the texture it stood for, unless that was the one
        if (pUnified && pUnified[0] != '\0') {
            const TexNameKey unified = MakeNameKey(pUnified);
            if (!IsSame(unified, bound) && !IsSame(bound, defaultTexture)) ReleaseTexture(unified, 0);
        }
    }
    ReleaseHandle(handle);
}

void TexResMgr::ReleaseMaterialTextures(const BindTexturesArg& arg, s32& released, s32 bound) {
    for (u32 m = 0; m < arg.pFile->modelCount && released <= bound; ++m) {
        const ResModelTex& model = arg.pFile->pModels[m];
        for (u32 i = 0; i < model.materialCount && released <= bound; ++i) {
            const ResMaterialTex& material = model.pMaterials[i];
            for (u32 t = 0; t < material.textureCount && released <= bound; ++t) {
                ReleaseNamedTexture(arg, *material.ppTextureNames[t], material.ppViews[t]);
                ++released;
            }
        }
    }
}

void TexResMgr::ReleaseAnimTexture(const BindTexturesArg& arg, const ResMaterialAnim& anim, s32 texture) {
    ReleaseNamedTexture(arg, *anim.ppTextureNames[texture], anim.ppViews[texture]);
}

void TexResMgr::ReleaseAnimTextures(const BindTexturesArg& arg, s32& released, s32 bound) {
    for (u32 i = 0; i < arg.pFile->materialAnimCount; ++i) {
        const ResMaterialAnim& anim = arg.pFile->pMaterialAnims[i];
        bool listed = false;
        for (s32 n = 0; n < arg.animCount; ++n) {
            if (!IsListed(arg, anim, n)) continue;
            listed = true;
            if (!arg.listedOnly) break;
            s32 textures[ResMaterialAnim::kMaxUnique];
            const s32 count = anim.CollectTextures(textures, arg.pAnimFrames[n]);
            for (s32 t = 0; t < count && released <= bound; ++t, ++released) ReleaseAnimTexture(arg, anim, textures[t]);
        }
        if (listed || arg.listedOnly) continue;
        for (u32 t = 0; t < anim.textureCount && released <= bound; ++t, ++released) ReleaseAnimTexture(arg, anim, static_cast<s32>(t));
    }
}

void TexResMgr::Rollback(const BindTexturesArg& arg, s32 bound) {
    s32 released = 0;
    if (arg.bindMaterials == 1) ReleaseMaterialTextures(arg, released, bound);
    if (arg.bindAnims == 1) ReleaseAnimTextures(arg, released, bound);
}

}  // namespace agl
