// A texture file through the engine's resource system (texres_load_file, the cast to the binary file resource class,
// nn::gfx::ResTextureFile::ResCast, texres_handle_release at the manager's two loads: texres_register_file's and
// texres_init's)
#include "agl/agl_TextureFile.h"

#include "nn/gfx/gfx_ResTextureFile.h"

namespace agl {

namespace {

constexpr u64 ResourceFileDataOffset = 0x08;   // a binary file resource's file data

}  // namespace

const TexFileData* TextureFile::Load(const sead::SafeString& path, s32& error) {
    void* pResource = LoadResource(m_Handle, path, m_Arg, error);
    if (pResource == nullptr) return nullptr;
    auto* pBinary = static_cast<u8*>(CastBinaryFileResource(pResource));
    if (pBinary == nullptr) return nullptr;
    void* pFileData = *reinterpret_cast<void* const*>(pBinary + ResourceFileDataOffset);
    const nn::gfx::ResTextureFile* pFile = nn::gfx::ResTextureFile::ResCast(pFileData);
    return static_cast<const TexFileData*>(pFile->GetTextureInfo(0));
}

}  // namespace agl
