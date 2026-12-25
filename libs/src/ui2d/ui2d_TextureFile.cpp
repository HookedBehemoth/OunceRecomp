// The 2D library's texture files (texdata_load_in_place_a)
#include "ui2d/ui2d_TextureFile.h"

#include "agl/agl_TextureRegistry.h"

namespace ui2d {

nn::gfx::ResTextureFile* LoadTextureFile(void* pData) {
    nn::gfx::ResTextureFile* pFile = nn::gfx::ResTextureFile::ResCast(pData);
    const nn::gfx::Device* pDevice = agl::GetGraphicsDevice().pGfxDevice;
    pFile->Initialize(pDevice);
    for (s32 i = 0; i < pFile->GetTextureCount(); ++i) pFile->InitializeTexture(i, pDevice);
    for (s32 i = 0; i < pFile->GetTextureCount(); ++i) {
        nn::gfx::ResTexture& texture = *pFile->GetResTexture(i);
        const s32 id = agl::RegisterTexture(agl::GetRenderManager(), texture.pView->GetNvnTexture(), texture.pView->GetNvnTextureView(), "ui2d");
        texture.slot = nn::gfx::DescriptorSlot{static_cast<u64>(static_cast<s64>(id))};
    }
    return pFile;
}

}  // namespace ui2d
