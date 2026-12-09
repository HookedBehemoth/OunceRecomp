// A texture file through the engine's resource system (texres_load_file, the texture file resource's class check,
// gfx_res_texture_file, texres_handle_release at the manager's two loads: texres_register_file's and texres_init's)
#include "agl/agl_TextureFile.h"

namespace agl {

namespace {

constexpr u64 ResourceFileDataOffset = 0x08;   // the texture file resource's file data
constexpr u64 TextureTableOffset = 0x28;       // nn::gfx::ResTextureFile's table of the textures' descriptions

}  // namespace

const TexFileData* TextureFile::Load(const sead::SafeString& path, s32& error) {
    void* pResource = LoadResource(m_Handle, path, m_Arg, error);
    if (pResource == nullptr) return nullptr;
    const auto* pFile = static_cast<const u8*>(CastTextureFileResource(pResource));
    if (pFile == nullptr) return nullptr;
    const void* pFileData = *reinterpret_cast<const void* const*>(pFile + ResourceFileDataOffset);
    const auto* pTextures = static_cast<const u8*>(GetResTextureFile(pFileData));
    return **reinterpret_cast<const TexFileData* const* const*>(pTextures + TextureTableOffset);
}

}  // namespace agl
