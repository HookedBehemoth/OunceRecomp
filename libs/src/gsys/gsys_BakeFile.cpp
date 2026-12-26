// A bake file's textures (gsys::BakeFile::TakeTextures, gsys::BakeFileElement::TakeTextures)
#include "gsys/gsys_BakeFile.h"

#include <cstring>

#include "agl/agl_DrawHolder.h"
#include "agl/agl_TextureData.h"

namespace gsys {

bool BakeFileElement::TakeTextures(const nn::gfx::ResTextureFile* pFile) {
    if (pFile == nullptr) return false;
    if (textureNameCount <= 0) return true;
    if (!textures.empty()) return false;
    for (s32 i = 0; i < textureNameCount; ++i) {
        const char* const pName = ppTextureNames[i];
        const u32 length = pName != nullptr ? static_cast<u32>(std::strlen(pName)) : 0;
        const s32 index = pFile->container.pTextureDic->FindIndex(pName, length);
        if (index == nn::util::ResDic::Npos) continue;
        nn::gfx::ResTexture& texture = *pFile->GetResTexture(index);
        agl::InitializeFileTexture(texture);
        textures.pushBack(&texture);
    }
    return true;
}

bool BakeFile::TakeTextures(engine::res::PackResource& pack) {
    s32 nameCount = 0;
    for (s32 i = 0; i < elementCount; ++i) nameCount += pElements[i].textureNameCount;
    if (nameCount <= 0) return true;

    void* const pData = pack.FindFile(sead::SafeString("textures.bntx"), nullptr);
    if (pData == nullptr) return false;
    pTextureFile = nn::gfx::ResTextureFile::ResCast(pData);
    if (pTextureFile == nullptr) return false;
    if (!pTextureFile->container.pTextureMemoryPool->IsInitialized()) {
        pTextureFile->Initialize(static_cast<const nn::gfx::Device*>(agl::GetRenderManager().pDevice));
    }
    for (s32 i = 0; i < elementCount; ++i) {
        if (!pElements[i].TakeTextures(pTextureFile)) return false;
    }
    return true;
}

}  // namespace gsys
