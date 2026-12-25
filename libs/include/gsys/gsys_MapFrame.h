#pragma once

#include "agl/agl_Draw.h"
#include "agl/agl_DrawHolder.h"
#include "agl/agl_GPUMemBlock.h"
#include "agl/agl_TextureSampling.h"

namespace game::banc {
struct GameBancParam;
}  // namespace game::banc
namespace game::gfx {
struct HeightMapParam;
}  // namespace game::gfx

namespace gsys {

using game::banc::GameBancParam;
using game::gfx::HeightMapParam;

/// The scene's height map, changed where the game's state asks for it: a compute shader writes into a copy, which the
/// scene then samples
struct MapFrame {
    /// What the shader reads
    struct Values {
        /// A layer's words, as CalcHeightMapWords makes them
        struct Layer {
            nn::util::Float4 param0{};
            nn::util::Float4 param1{};
        };
        Layer layers[4];
        f32 direction = 0.0f;   // +0x80: 1 or -1
        u32 pad84[3] = {};
    };
    struct Programs {
        u8 reserved00[8] = {};
        const agl::ShaderProgramVariations* pVariations = nullptr;
    };

    /// Once a frame (map_frame_hook)
    void Update(agl::DrawHolder& holder);

    u8 reserved00[8] = {};
    const Programs* pPrograms = nullptr;   // +0x08
    agl::TextureData texture;    // +0x10: the copy
    agl::GPUMemBlockBase memory;           // +0xd0: the copy's
    agl::UniformBlock block;               // +0x110: the game's block of the values, not used here
    u8 isNew = 0;                          // +0x198: the scene has a new height map
    u8 isAdultFieldChanged = 0;            // +0x199: the game's flags when the map was last written
    u8 isVillageChanged = 0;               // +0x19a

private:
    void UpdateAdultField(agl::DrawHolder& holder, const GameBancParam& stage, bool isFresh);
    void UpdateVillage(agl::DrawHolder& holder, const GameBancParam& stage, bool isFresh);
    /// A copy of the scene's height map, shown in the scene (f_809edd90)
    void CopyFromScene(agl::DrawHolder& holder);
    /// Writes the layers into the copy; false: the stage has fewer
    bool FillLayers(agl::DrawHolder& holder, const HeightMapParam& param, s32 layerCount, u32 variation);
    /// (f_809eb8b0)
    void Fill(agl::DrawHolder& holder, u32 variation, const Values& values);
};
static_assert(sizeof(MapFrame::Values) == 0x90);
static_assert(NN_OFFSETOF(MapFrame::Values, direction) == 0x80);
static_assert(NN_OFFSETOF(MapFrame, texture) == 0x10);
static_assert(NN_OFFSETOF(MapFrame, memory) == 0xd0);
static_assert(NN_OFFSETOF(MapFrame, block) == 0x110);
static_assert(NN_OFFSETOF(MapFrame, isNew) == 0x198);

}  // namespace gsys
