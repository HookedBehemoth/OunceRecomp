// A texture file through the engine's resource system (texres_load_file, the cast to the binary file resource class,
// nn::gfx::ResTextureFile::ResCast, texres_handle_release at the manager's two loads: texres_register_file's and
// texres_init's)
#include "agl/agl_TextureFile.h"

#include "nn/gfx/gfx_ResTextureFile.h"

namespace agl {

const TexFileData* TextureFile::Load(const sead::SafeString& path, engine::res::HandleStatus& status) {
    void* pResource = m_Handle.Load(path, &m_Arg, &status);
    if (pResource == nullptr) return nullptr;
    const engine::res::BinaryResource* pBinary = engine::res::CastBinaryResource(static_cast<engine::res::Resource*>(pResource));
    if (pBinary == nullptr) return nullptr;
    const nn::gfx::ResTextureFile* pFile = nn::gfx::ResTextureFile::ResCast(pBinary->pData);
    return static_cast<const TexFileData*>(pFile->GetTextureInfo(0));
}

}  // namespace agl
