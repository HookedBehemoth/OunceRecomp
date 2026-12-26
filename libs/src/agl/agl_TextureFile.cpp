// A texture file through the engine's resource system (engine::res::Handle::Load, the cast to the binary file resource
// class, nn::gfx::ResTextureFile::ResCast, engine::res::Handle::Finalize at the manager's two loads:
// texres_register_file's and agl::TexResMgr::Initialize's)
#include "agl/agl_TextureFile.h"

#include "nn/gfx/gfx_ResTextureFile.h"

namespace agl {

const TexFileData* TextureFile::Load(const sead::SafeString& path, engine::res::HandleStatus& status) {
    void* pResource = m_Handle.Load(path, &m_Arg, &status);
    if (pResource == nullptr) return nullptr;
    const engine::res::BinaryResource* pBinary = engine::res::CastBinaryResource(static_cast<engine::res::Resource*>(pResource));
    if (pBinary == nullptr) return nullptr;
    const nn::gfx::ResTextureFile* pFile = nn::gfx::ResTextureFile::ResCast(pBinary->pData);
    return pFile->GetResTexture(0);
}

}  // namespace agl
