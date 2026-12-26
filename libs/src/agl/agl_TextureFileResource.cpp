// The engine's resource of a texture file with one texture (agl::TextureFileResource::Create,
// agl::TextureFileResource::Destroy)
#include "agl/agl_TextureFileResource.h"

#include "agl/agl_DynamicTextureAllocator.h"
#include "agl/agl_TextureData.h"

namespace agl {

bool TextureFileResource::Create(void* pData) {
    pFile = nn::gfx::ResTextureFile::ResCast(pData);
    pFile->Initialize(static_cast<const nn::gfx::Device*>(GetRenderManager().pDevice));
    pTexture = pFile->GetResTexture(0);
    if (pTexture->GetView().GetUserPtr() == nullptr) InitializeFileTexture(*pTexture);

    TextureData texture;
    texture.Show(*pTexture);
    width = static_cast<u16>(texture.shape.GetShownWidth());
    height = static_cast<u16>(texture.shape.GetShownHeight());
    slot = nn::gfx::DescriptorSlot{static_cast<u64>(static_cast<s64>(texture.textureId))};
    if (texture.textureId != TextureData::NoTexture) texture.Unregister();
    return true;
}

void TextureFileResource::Destroy() {
    if (pTexture->GetView().GetUserPtr() != nullptr) detail::Unregister(*pTexture, true);
    pFile->Finalize();
}

}  // namespace agl
