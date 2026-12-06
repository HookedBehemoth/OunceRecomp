#pragma once

#include "agl/agl_DrawRecord.h"
#include "agl/agl_TextureSampling.h"
#include "gsys/gsys_SunShadow.h"

namespace agl::record {

/// A texture sampler on the stack. It is registered with the game's render manager, and given back at its end
class Sampler {
public:
    /// (showsDefault: it shows the system's default texture until it is set)
    explicit Sampler(bool showsDefault);
    /// The same texture and settings as another
    explicit Sampler(const TextureSamplerData& other);
    ~Sampler();
    Sampler(const Sampler&) = delete;
    Sampler& operator=(const Sampler&) = delete;

    /// Shows the texture a texture data (or a target, from its view on) describes
    void Set(const void* pSource);
    void SetNearest();
    void SetNearestAll();   // between the levels too
    void SetNearestMin();   // only where the texture is made smaller
    bool Bind(DrawHolder& holder, const ShaderProgram& program, u32 slot);
    TextureSampler& Get() { return reinterpret_cast<TextureSampler&>(m_Sampler); }

private:
    gsys::ShadowTextureSampler m_Sampler;
};

/// An image a shader writes, on the stack. Its reference is given back at its end
class Image {
public:
    explicit Image(const RegisteredTextureData& texture, u32 level = 0, u32 layer = 0);
    ~Image();
    Image(const Image&) = delete;
    Image& operator=(const Image&) = delete;

    TextureImage& Get() { return m_Image; }

private:
    TextureImage m_Image;
};

/// Binds an image at the program's first image slot
void BindImage(DrawHolder& holder, const ShaderProgram& program, TextureImage& image);

/// The sampler, which holds one already, becomes as the other
void CopySampler(TextureSamplerData& sampler, const TextureSamplerData& other);

}  // namespace agl::record
