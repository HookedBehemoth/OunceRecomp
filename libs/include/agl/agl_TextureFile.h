#pragma once

#include "agl/agl_TexResMgr.h"

namespace agl {

/// A texture file (a BNTX) held open through the engine's resource system: all the texture manager asks of asset
/// loading. Its engine calls (LoadResource, CastTextureFileResource, ReleaseTextureFile: the resource system's handle,
/// generic to every resource type) are the boundary a later port of asset loading replaces.
class TextureFile {
public:
    explicit TextureFile(u8 secondRequest) : m_Arg(secondRequest) {}
    ~TextureFile() { ReleaseTextureFile(m_Handle); }
    TextureFile(const TextureFile&) = delete;
    TextureFile& operator=(const TextureFile&) = delete;

    /// The file at the path loaded: its first texture's description, or null when the resource system has no texture
    /// file there (error: its result)
    const TexFileData* Load(const sead::SafeString& path, s32& error);

private:
    TextureFileHandle m_Handle;
    const TextureFileLoadArg m_Arg;
};

}  // namespace agl
