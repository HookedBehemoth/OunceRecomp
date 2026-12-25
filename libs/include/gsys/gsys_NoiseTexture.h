#pragma once

#include "agl/agl_Draw.h"
#include "agl/agl_DrawHolder.h"
#include "agl/agl_GPUMemBlock.h"
#include "agl/agl_ParameterIO.h"
#include "gsys/gsys_SunShadow.h"
#include "nn/util/util_MathTypes.h"
#include "sead/sead_Buffer.h"

namespace sead {
class Heap;
}

// The volume noise textures the environment effects sample: each is drawn slice by slice into a texture of its own,
// and the cellular and gradient noise are then kept compressed (BC4).

namespace gsys {

/// The texture formats the noise uses (the engine's texture format numbers)
namespace NoiseTextureFormat {
constexpr s32 Noise = 1;
constexpr s32 Compressed = 0x36;   // BC4
}  // namespace NoiseTextureFormat

/// A volume's size
struct NoiseTextureSize {
    s32 width = 0;
    s32 height = 0;
    s32 depth = 0;
};

/// Fills in a texture's info for a size (the engine's gfx_texture_info_init, not ported). The last three words have no
/// known meaning: 0, 0, 1 here.
void InitTextureInfo(ShadowViewSource& texture, u32 dimension, s32 format, u16 width, u16 height, u16 depth, u32 mipCount,
                     u8 unk7, u8 unk8, u8 unk9);
/// Makes the texture in the memory (the engine's, not ported).
void CreateTexture(ShadowViewSource& texture, const agl::GPUMemAddress& memory, u32 flags);

/// A noise texture: its parameters are parameters of an agl parameter object
class NoiseTexture : public agl::utl::IParameterObj {
public:
    NoiseTexture();

    /// Makes the texture (in the engine's table after the drawing's slots).
    virtual void Create(s32 width, s32 height, s32 depth, sead::Heap* pHeap, bool mips) = 0;

    void SetCoordScale(const nn::util::Float3& scale) {
        coordScale.setValue(scale);
        dirty |= Dirty_Parameter;
    }

    static constexpr u32 Dirty_Parameter = 1u << 0;

    /// Draws the texture with the bound program, a draw for each of its layers: a volume's slices (constant z their middle),
    /// a cube's faces (the face), a 2D texture's one; then its levels from the first
    GUEST_REPLACE(noise_render_common) void DrawSlices(agl::DrawHolder& holder, const agl::ShaderProgram& program) const;

    ShadowViewSource texture;                             // +0x038
    ShadowTextureSampler sampler;                         // +0x0f8
    s32 swizzle = 0;                                      // +0x1f0: the channel the sampler reads (SetSwizzle)
    agl::GPUMemAddress memory;                            // +0x1f8
    u32 dirty = 0;                                        // +0x218: Dirty_*: the noise is drawn again
    agl::utl::Parameter<nn::util::Float3> coordScale;     // +0x220
    agl::utl::Parameter<nn::util::Float3> coordOffset;    // +0x248

protected:
    /// Makes the volume texture, its memory and its sampler.
    void CreateVolume(s32 format, const NoiseTextureSize& size, bool mips, sead::Heap* pHeap);
};
static_assert(sizeof(NoiseTexture) == 0x270);

/// Caustics
class CausticsNoiseTexture : public NoiseTexture {
public:
    CausticsNoiseTexture();
    /// (The engine's, not ported.)
    void Create(s32 width, s32 height, s32 depth, sead::Heap* pHeap, bool mips) override;
    /// Draws the noise.
    void Draw(agl::DrawHolder& holder) const;

    void SetValueScale(f32 scale) {
        valueScale.setValue(scale);
        dirty |= Dirty_Parameter;
    }
    void SetFeatureIntensity(f32 intensity) {
        featureIntensity.setValue(intensity);
        dirty |= Dirty_Parameter;
    }
    void SetPower(f32 value) {
        power.setValue(value);
        dirty |= Dirty_Parameter;
    }
    void SetColorShift(f32 shift) {
        colorShift.setValue(shift);
        dirty |= Dirty_Parameter;
    }

    agl::utl::Parameter<s32> noiseType;                   // +0x270
    agl::utl::Parameter<f32> valueScale;                  // +0x290
    agl::utl::Parameter<f32> featureIntensity;            // +0x2b0
    agl::utl::Parameter<f32> power;                       // +0x2d0
    agl::utl::Parameter<f32> colorShift;                  // +0x2f0
    agl::utl::Parameter<f32> smoothness;                  // +0x310
};
static_assert(sizeof(CausticsNoiseTexture) == 0x330);

/// Cellular noise
class CellularNoiseTexture : public NoiseTexture {
public:
    CellularNoiseTexture();
    void Create(s32 width, s32 height, s32 depth, sead::Heap* pHeap, bool mips) override;
    /// Draws the noise.
    void Draw(agl::DrawHolder& holder) const;

    agl::utl::Parameter<f32> randomScale;                 // +0x270
};
static_assert(sizeof(CellularNoiseTexture) == 0x290);

/// Gradient noise
class GradientNoiseTexture : public NoiseTexture {
public:
    GradientNoiseTexture();
    /// (The engine's, not ported.)
    void Create(s32 width, s32 height, s32 depth, sead::Heap* pHeap, bool mips) override;
    /// Draws the noise.
    void Draw(agl::DrawHolder& holder) const;

    void SetValueScale(f32 scale) {
        valueScale.setValue(scale);
        dirty |= Dirty_Parameter;
    }
    void SetFeatureIntensity(f32 intensity) {
        featureIntensity.setValue(intensity);
        dirty |= Dirty_Parameter;
    }

    agl::utl::Parameter<s32> noiseType;                   // +0x270
    agl::utl::Parameter<f32> valueScale;                  // +0x290
    agl::utl::Parameter<f32> featureIntensity;            // +0x2b0
};
static_assert(sizeof(GradientNoiseTexture) == 0x2d0);

/// A noise and its compressed volume
struct NoiseTextureEntry {
    NoiseTextureEntry();

    /// Makes the compressed volume, as large as the noise (without its content).
    void CreateCompressed(sead::Heap* pHeap);

    NoiseTexture* pNoise = nullptr;                       // +0x000
    ShadowViewSource compressed;                          // +0x008
    ShadowTextureSampler sampler;                         // +0x0c8
    agl::GPUMemAddress memory;                            // +0x1c0
};
static_assert(sizeof(NoiseTextureEntry) == 0x1e0);
static_assert(NN_OFFSETOF(NoiseTextureEntry, compressed) == 0x08);
static_assert(NN_OFFSETOF(NoiseTextureEntry, sampler) == 0xc8);
static_assert(NN_OFFSETOF(NoiseTextureEntry, memory) == 0x1c0);

/// The three noise textures
struct NoiseTextureSet {
    static constexpr s32 Caustics = 0;
    static constexpr s32 Cellular = 1;
    static constexpr s32 Gradient = 2;

    /// Makes the textures.
    void Create(sead::Heap* pHeap);
    /// Draws the noises that changed, and compresses those that are kept compressed (noise_gen_holder_render)
    void Draw(agl::DrawHolder& holder);

    u8 reserved00[8] = {};
    sead::Buffer<NoiseTextureEntry> entries{};            // +0x08
};
static_assert(sizeof(NoiseTextureSet) == 0x18);

}  // namespace gsys
