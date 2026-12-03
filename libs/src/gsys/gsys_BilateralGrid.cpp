#include <algorithm>

#include "agl/agl_DrawRecord.h"
#include "agl/agl_RecordSampler.h"
#include "agl/agl_RecordTexture.h"
#include "agl/agl_UniformRing.h"
#include "engine/engine_Calls.h"
#include "gsys/gsys_ColorCopy.h"
#include "gsys/gsys_ScenePhaseParts.h"
#include "nvn/nvn_Procs.h"

// The bilateral grid: the picture in a small 3D texture (pass_bilateral_grid and pass_bilateral_grid_compute)

namespace gsys {

using namespace scene;

namespace {

using MiddleTexturePart = ColorCopyPass::MiddleTexturePart;

constexpr u32 kType_3d = 2;
constexpr u32 kTextureOption = 2;   // (DynamicTextureDesc::unk30, meaning unknown)
constexpr u32 kGroupSize = 8;
constexpr u32 kProgram_Make = 254;
constexpr u32 kProgram_Blur = 255;

struct Programs {
    struct Entry {
        u8 reserved00[8] = {};
        const agl::ShaderProgramVariations* pVariations = nullptr;   // +0x08
    };
    u8 reserved00[0x10] = {};
    const Entry* const* ppEntries = nullptr;   // +0x10
};
static_assert(NN_OFFSETOF(Programs, ppEntries) == 0x10);

const agl::ShaderProgramVariations& GetPrograms(u32 index) {
    return *GetObject<Programs>(engine::GetAddresses().pAglPrograms).ppEntries[index]->pVariations;
}

u32 GetDepth(const agl::RegisteredTextureData& texture) {
    constexpr u32 kTypesWithLayers = 0x350;   // (a bit for each texture type)
    constexpr u16 kTypes = 10;
    const u16 type = texture.shape.type;
    const bool hasLayers = type < kTypes && (1u << type & kTypesWithLayers) != 0;
    return hasLayers ? texture.shape.depth : std::max<u32>(texture.shape.depth, 1);
}

/// The size in cells: of the picture's size made larger to whole groups of cells
u32 GetCells(u32 size, u32 cellSize) {
    const u32 group = cellSize * kGroupSize;
    return cellSize == 0 ? 0 : ((size + group - 1) & (0u - group)) / cellSize;
}

struct GridValues {
    f32 gridTexel[3] = {};
    f32 unused = 0.0f;   // (the game does not write it)
    f32 pictureTexel[2] = {};
    u32 cellSamples = 0;
    u32 depth = 0;
};
static_assert(sizeof(GridValues) == 0x20);

void BindBlock(agl::DrawHolder& holder, const agl::ShaderProgram& program, const agl::UniformBlock& block, u32 slot) {
    agl::record::ResolveProgram(program.state.lock, program);
    agl::record::BindBlock(holder, block, program.GetUniformBlockLocation(slot), 0);
}

void WaitForWrite(agl::DrawHolder& holder, const agl::RegisteredTextureData& texture) {
    if (texture.memory.pPool != nullptr) Barrier(holder, kShaderBarrier);
}

/// A step from one 3D texture to the other
void Step(agl::DrawHolder& holder, const agl::ShaderProgram& program, const agl::UniformBlock& values, agl::DynamicTexture& from,
          agl::DynamicTexture& to, const agl::RegisteredTextureData& size) {
    agl::record::BindProgram(holder, program);
    BindBlock(holder, program, values, 0);
    {
        agl::record::Sampler sampler(true);
        sampler.Set(&from);
        sampler.Bind(holder, program, 0);
    }
    {
        agl::record::Image image(to);
        agl::record::BindImage(holder, program, image.Get());
    }
    nvn::GetProcs().CommandBufferDispatchCompute(holder.pCommands, size.shape.width / kGroupSize, size.shape.height / kGroupSize,
                                                 static_cast<s32>(GetDepth(size)));
}

}  // namespace

void MiddleTexturePart::MakeTexture(agl::DrawHolder& holder, const agl::RegisteredTextureData& picture, u32 viewSlot) {
    constexpr u32 kFormat = 0x19;
    if (isOn != 1) return;
    View& view = GetView(viewSlot);
    agl::DynamicTextureDesc desc;
    desc.pName = "BilateralGrid";
    desc.format = kFormat;
    desc.type = kType_3d;
    desc.width = GetCells(picture.GetWidth(), cellSize);
    desc.height = GetCells(picture.GetHeight(), cellSize);
    desc.depth = gridDepth;
    desc.unk30 = kTextureOption;
    agl::record::FreeTexture(view.pTexture);
    view.pTexture = &agl::record::AllocateTexture(holder, desc, engine::TexturePlace::BilateralGrid);
    agl::record::SetSamplerTexture(view.sampler, agl::record::GetShown(view.pTexture));
}

void MiddleTexturePart::Dispatch(agl::DrawHolder& holder, agl::RegisteredTextureData& picture, agl::TextureSampler* pPost,
                                 const agl::TextureSamplerData* pMask, u32 viewSlot) {
    if (isOn != 1) return;
    View& view = GetView(viewSlot);
    auto& grid = *static_cast<agl::DynamicTexture*>(view.pTexture);
    const agl::RegisteredTextureData& gridData = grid;
    agl::DynamicTextureDesc desc;
    desc.pName = "bilateral_grid_tmp";
    desc.format = gridData.format;
    desc.type = kType_3d;
    desc.width = gridData.GetWidth();
    desc.height = gridData.GetHeight();
    desc.depth = GetDepth(gridData);
    desc.unk30 = kTextureOption;
    agl::DynamicTexture& temporary = agl::record::AllocateTexture(holder, desc, engine::TexturePlace::BilateralGridTemporary);
    const agl::RegisteredTextureData& size = temporary;

    GridValues values;
    values.gridTexel[0] = 1.0f / static_cast<f32>(size.GetWidth());
    values.gridTexel[1] = 1.0f / static_cast<f32>(size.GetHeight());
    values.gridTexel[2] = 1.0f / static_cast<f32>(GetDepth(size));
    values.pictureTexel[0] = 1.0f / static_cast<f32>(picture.GetWidth() >> pictureShift);
    values.pictureTexel[1] = 1.0f / static_cast<f32>(picture.GetHeight() >> pictureShift);
    values.cellSamples = std::max<u32>(cellSize / kGroupSize >> pictureShift, 1);
    values.depth = GetDepth(size);
    const agl::UniformBlock& block = agl::GetUniformRing().Allocate(&values, sizeof values);

    const agl::ShaderProgramVariations& makers = GetPrograms(kProgram_Make);
    const agl::ShaderProgram& maker = *makers.GetVariation(pPost != nullptr ? makers.GetOptionStride(0) : 0);
    agl::record::BindProgram(holder, maker);
    BindBlock(holder, maker, view.blockA, 0);
    BindBlock(holder, maker, view.blockB, 1);
    BindBlock(holder, maker, block, 2);
    {
        agl::record::Sampler sampler(true);
        sampler.Set(&picture);
        sampler.Bind(holder, maker, 0);
    }
    if (pPost != nullptr) agl::record::BindTexture(holder, maker, 1, *pPost);
    {
        agl::record::Sampler sampler(pMask != nullptr ? *pMask : *static_cast<const agl::TextureSamplerData*>(GetSystemTextures().pLight));
        sampler.Bind(holder, maker, 2);
    }
    {
        agl::record::Image image(temporary);
        agl::record::BindImage(holder, maker, image.Get());
    }
    nvn::GetProcs().CommandBufferDispatchCompute(holder.pCommands, static_cast<s32>(size.GetWidth()), static_cast<s32>(size.GetHeight()), 1);
    WaitForWrite(holder, temporary);

    const agl::ShaderProgramVariations& blurs = GetPrograms(kProgram_Blur);
    if (isBlurred == 0) {
        Step(holder, *blurs.pDefault, block, temporary, grid, size);
        WaitForWrite(holder, grid);
    } else {
        Step(holder, *blurs.GetVariation(1), block, temporary, grid, size);
        WaitForWrite(holder, grid);
        Step(holder, *blurs.GetVariation(2), block, grid, temporary, size);
        WaitForWrite(holder, temporary);
        Step(holder, *blurs.GetVariation(3), block, temporary, grid, size);
    }
    void* pTemporary = &temporary;
    agl::record::FreeTexture(pTemporary);
}

}  // namespace gsys
