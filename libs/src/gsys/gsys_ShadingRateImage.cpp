#include "gsys/gsys_ShadingRateImage.h"
#include "nn/util/util_MinMax.h"

#include "agl/agl_DepthBufferDraw.h"
#include "agl/agl_LocalTargets.h"
#include "agl/agl_RecordTexture.h"
#include "agl/agl_UniformRing.h"
#include "gsys/gsys_PostStage.h"
#include "engine/engine_Calls.h"
#include "nn/gfx/gfx_CommandBuffer.h"
#include "nn/gfx/gfx_Texture.h"
#include "nn/util/util_Math.h"
#include "nn/util/util_BitUtil.h"

namespace gsys {

namespace {

using Part = ColorCopyPass::OptionalPart;

constexpr s32 kBlockMember_Count = 0;
constexpr s32 kBlockMember_Rectangles = 1;

/// A rectangle as the program reads it: widened to whole tiles
struct BlockRectangle {
    f32 min[2] = {};        // in -1..1
    f32 max[2] = {};        // +0x08
    f32 minInside[2] = {};  // +0x10: where they are in the rectangle that was asked for
    f32 maxInside[2] = {};  // +0x18
    u32 unk20 = 0;
    u32 unk24 = 0;
    f32 invTiles[2] = {};   // +0x28: 1 over its size in tiles
};
static_assert(sizeof(BlockRectangle) == 0x30);

struct TileGrid {
    static constexpr f32 TileSize = 16.0f;

    explicit TileGrid(u32 size) {
        constexpr u32 kTileShift = 4;
        tiles = static_cast<f32>((size + (1u << kTileShift) - 1u) >> kTileShift);
        scale = static_cast<f32>(size) / TileSize / tiles;
        offset = scale + -1.0f;
        invTiles = 1.0f / tiles;
    }
    f32 ToTile(f32 value) const { return nn::util::math::fma(nn::util::math::fma(value, scale, offset), 0.5f, 0.5f); }
    f32 FromTile(f32 tile) const { return nn::util::math::fma(tile + tile, invTiles, -1.0f); }
    f32 WidenMin(f32 value) const { return FromTile(nn::util::math::floor(nn::util::math::fma(ToTile(value), tiles, 1.0f))); }
    f32 WidenMax(f32 value) const { return FromTile(nn::util::math::floor(ToTile(value) * tiles)); }

    f32 tiles = 0.0f;
    f32 scale = 0.0f;       // of the picture to the tiles' whole area
    f32 offset = 0.0f;
    f32 invTiles = 0.0f;
};

BlockRectangle MakeBlockRectangle(const Part::Rectangle& rectangle, const TileGrid (&grids)[2]) {
    constexpr u8 kMove_Both = 1;
    BlockRectangle out;
    for (s32 i = 0; i < 2; ++i) {
        const TileGrid& grid = grids[i];
        const f32 min = rectangle.move == kMove_Both ? rectangle.movedMin[i] : rectangle.min[i];
        const f32 max = rectangle.move != 0 ? rectangle.movedMax[i] : rectangle.max[i];
        const f32 scaledMin = rectangle.min[i] * grid.scale;
        const f32 start = scaledMin + grid.offset;
        const f32 size = nn::util::math::fma(rectangle.max[i], grid.scale, -scaledMin);
        out.min[i] = grid.WidenMin(min);
        out.max[i] = grid.WidenMax(max);
        out.minInside[i] = (out.min[i] - start) / size;
        out.maxInside[i] = (out.max[i] - start) / size;
        out.invTiles[i] = 1.0f / (size * grid.tiles);
    }
    out.unk20 = rectangle.unk20;
    out.unk24 = rectangle.unk24;
    return out;
}

/// The rectangles since the last draw, into the block's other copy
void WriteRectangles(Part::View& view, const agl::record::ShownTexture& depth) {
    constexpr u16 k2dArray = 3;
    const u32 height = depth.shape.type == k2dArray ? depth.shape.height : nn::util::Max<u32>(depth.shape.height, 1);
    const TileGrid grids[2] = {TileGrid(nn::util::Max<u32>(depth.shape.width, 1)), TileGrid(height)};
    agl::UniformBlock& block = view.block;
    block.SetCurrentCopy((1u - block.GetCurrentCopy()) & 0xf);
    const u32 count = nn::util::Min(view.rectangleCount, Part::View::MaxRectangles);
    nn::util::CopyMemory(block.GetMemberData(kBlockMember_Count), &view.rectangleCount, sizeof(view.rectangleCount));
    u8* pRectangles = block.GetMemberData(kBlockMember_Rectangles);
    for (u32 i = 0; i < count; ++i) {
        const BlockRectangle rectangle = MakeBlockRectangle(view.rectangles[i], grids);
        nn::util::CopyMemory(pRectangles + i * sizeof(rectangle), &rectangle, sizeof(rectangle));
    }
    view.drawnCount = view.rectangleCount;
    view.rectangleCount = 0;
    block.FlushCurrentCopy();
}

void ApplyState(agl::DrawHolder& holder) {
    constexpr u32 kBlendTarget0 = 1u << 0;
    agl::DrawState state;
    agl::record::Initialize(state);
    state.depthTest = 0;
    state.depthWrite = 0;
    state.flags &= ~kBlendTarget0;
    agl::record::Apply(state, holder);
}

void BindUniforms(agl::DrawHolder& holder, const agl::ShaderProgram& program, const agl::UniformBlock& block, u32 slot) {
    agl::record::ResolveProgram(program.state.lock, program);
    agl::record::BindBlock(block, holder, program.GetUniformBlockLocation(slot), 0);
}

void DrawPicture(Part& part, agl::DrawHolder& holder, RmViewRecord& view, const void* pTextureB, const void* pTextureD, bool hasSurface) {
    constexpr s32 kTexture_A = 9;
    constexpr s32 kTexture_B = 21;
    constexpr u32 kBlock_View = 1;
    constexpr u32 kBlock_Values = 3;
    const agl::ShaderProgramVariations& variations = *part.pProgram->pVariations;
    u32 variation = hasSurface ? variations.GetOptionStride(0) : 0u;
    for (u32 i = 0; i < 3; ++i) variation += variations.GetOptionStride(i + 1) * part.programOptions[i];
    const agl::ShaderProgram& program = *variations.GetVariation(variation);
    agl::record::BindProgram(program, holder);
    view.pCameras->flags46a |= RenderViewCamera::Flag46a_Started;
    BindUniforms(holder, program, view.pCameras->viewBlock, kBlock_View);
    BindUniforms(holder, program, agl::GetUniformRing().Allocate(part.values, sizeof(part.values)), kBlock_Values);

    const auto bindTexture = [&](u32 slot, const void* pSampler) {
        agl::record::BindTexture(program, holder, slot, *static_cast<agl::TextureSampler*>(const_cast<void*>(pSampler)));
    };
    bindTexture(1, view.pTextures[kTexture_B]);
    bindTexture(0, view.pTextures[kTexture_A]);
    bindTexture(2, pTextureB);
    bindTexture(3, pTextureD);
    const auto& quadArrays = static_cast<agl::PrimitiveShapeVertexArrays*>(hr_pPrimitiveVertexArrays)->screenQuad;
    agl::record::BindVertexStates(quadArrays, holder);
    agl::record::BindVertexBuffers(quadArrays, holder);
    const auto& meshes = *static_cast<agl::PrimitiveShapeMeshes*>(hr_pPrimitiveMeshes);
    const auto& quad = meshes.screenQuad;
    agl::record::DrawIndices(quad, holder, quad.primitive, 1);
}

/// The sampler's settings with the part's own texture
void BindRectangleTexture(Part& part, agl::DrawHolder& holder, const agl::ShaderProgram& program) {
    agl::record::ResolveProgram(program.state.lock, program);
    const u32 location = static_cast<u32>(program.GetTextureLocation(0));
    part.sampler.Refresh();
    const u64 handle = nn::gfx::GetTextureHandle(agl::GetGraphicsDevice().pGfxDevice, static_cast<s32>(*part.pTextureId), part.sampler.samplerId);
    s32 slot = -1;
    if (static_cast<agl::LocationMode>(location >> agl::LocationWord::kModeShift) == agl::LocationMode::kAllStages) {
        slot = static_cast<s8>(location);
    } else if (location >> agl::LocationWord::kModeShift >= static_cast<u32>(agl::LocationMode::kMesh)) {
        slot = static_cast<s8>(location >> agl::LocationWord::kSlot2Shift);
    }
    nn::gfx::CommandBuffer(holder.pCommands).BindTexture(static_cast<u32>(agl::ShaderStage::Fragment), slot, handle);
    part.bindsTexture = 0;
}

void DrawRectangles(Part& part, agl::DrawHolder& holder, const Part::View& view) {
    constexpr u32 kMode_Mesh = 2;
    constexpr u32 kMode_Usual = 0;
    constexpr u32 kRectanglesPerTask = 32;
    ApplyState(holder);
    const agl::ShaderProgram& program = *part.pRectangleProgram;
    agl::record::BindProgram(program, holder);
    BindUniforms(holder, program, view.block, 0);
    if (part.bindsTexture == 1) BindRectangleTexture(part, holder, program);
    nn::gfx::CommandBuffer cmd(holder.pCommands);
    cmd.SetGeometryMode(kMode_Mesh);
    cmd.DrawMeshTasks(0, nn::util::AlignUp(view.drawnCount, kRectanglesPerTask));
    cmd.SetGeometryMode(kMode_Usual);
}

}  // namespace

void AllocateShadingRateImage(Part& part, agl::DrawHolder& holder, u32 width, u32 height, u32 viewSlot) {
    constexpr u32 kTileShift = 4;
    constexpr u32 kTile = 1u << kTileShift;
    if (part.hasShadingRates != 1) return;
    Part::View& view = part.pViews[viewSlot < part.viewCount ? viewSlot : 0];
    agl::DynamicTextureDesc desc;
    desc.pName = "shading_rate_image";
    desc.format = agl::TextureFormat::R8_Uint;
    desc.width = (width + kTile - 1) >> kTileShift;
    desc.height = (height + kTile - 1) >> kTileShift;
    agl::DynamicTexture& texture = agl::record::AllocateTexture(holder, desc, engine::TexturePlace::ShadingRateImage);
    view.pTexture = &texture;
    const auto tilesX = static_cast<f32>(desc.width);
    const auto tilesY = static_cast<f32>(desc.height);
    view.buffer.SetVirtualSize(tilesX, tilesY);
    view.buffer.SetPhysicalArea(0.0f, 0.0f, tilesX, tilesY);
    view.target.Show(texture, view.target.level, view.target.layer);
    view.sampler.Show(texture);
}

void DrawShadingRateImage(Part& part, agl::DrawHolder& holder, RmViewRecord& view, const RenderPassConfig& config, const void* pTextureB,
                          const void* pTextureD, bool hasSurface) {
    if (part.hasShadingRates != 1) return;
    Part::View& image = part.pViews[view.viewSlot < part.viewCount ? view.viewSlot : 0];
    if (image.pTexture == nullptr) return;
    ApplyState(holder);
    const agl::Viewport viewport = agl::record::MakeViewport(image.buffer);
    agl::record::SetViewport(viewport, holder, image.buffer);
    agl::record::BeginTargets(image.buffer, holder, 0);
    DrawPicture(part, holder, view, pTextureB, pTextureD, hasSurface);

    auto& depth = agl::DepthBufferDraw::Get(config.GetEntry(view.viewSlot).depthBuffer);
    WriteRectangles(image, depth.levels[0].kinds[agl::DepthLevel::Raw].samplers[agl::DepthLevel::Sampler_A]);
    if (image.drawnCount != 0) DrawRectangles(part, holder, image);
    agl::record::PopTarget(holder);
}

void DrawShadingRateOverlay(Part& part, agl::DrawHolder& holder, u32 viewSlot, RmViewRecord& view) {
    constexpr u32 kOption_Overlay = 4;
    constexpr u32 kBlock_View = 1;
    constexpr u32 kBlock_Part = 2;
    constexpr s32 kTexture_Image = 4;
    if (part.isOn != 1) return;
    Part::View& partView = part.pViews[viewSlot < part.viewCount ? viewSlot : 0];
    if (partView.pTexture == nullptr) return;
    agl::DrawState state;
    agl::record::Initialize(state);
    state.depthTest = 0;
    state.depthWrite = 0;
    state.flags |= agl::DrawState::Flag_BlendTarget0;
    agl::record::Apply(state, holder);
    const agl::ShaderProgramVariations& variations = *part.pProgram->pVariations;
    const agl::ShaderProgram& program = *variations.GetVariation(variations.GetOptionStride(kOption_Overlay));
    agl::record::BindProgram(program, holder);
    view.pCameras->flags46a |= RenderViewCamera::Flag46a_Started;
    BindUniforms(holder, program, view.pCameras->viewBlock, kBlock_View);
    BindUniforms(holder, program, part.block58, kBlock_Part);
    agl::record::BindTexture(program, holder, kTexture_Image, partView.sampler);
    DrawScreenQuad(holder);
    agl::record::FreeTexture(part.pViews[viewSlot < part.viewCount ? viewSlot : 0].pTexture);
}

void FinishShadingRateImage(const Part& part, agl::DrawHolder& holder, u32 viewSlot) {
    if (part.hasShadingRates != 1) return;
    const agl::record::BarrierStages all = {agl::record::BarrierStages::OrderMask | agl::record::BarrierStages::ZCull};
    agl::record::Barrier(part.GetView(viewSlot).buffer, holder, all);
}

void BindShadingRates(const Part& part, agl::DrawHolder& holder, u32 viewSlot, bool usesImage) {
    if (part.hasShadingRates != 1) return;
    nn::gfx::CommandBuffer cmd(holder.pCommands);
    const auto* pImage = static_cast<const agl::DynamicTexture*>(part.GetView(viewSlot).pTexture);
    if (usesImage && pImage != nullptr && (part.bindsImage & 1) != 0) {
        constexpr u32 kLevel = 0;
        cmd.BindShadingRateImage(agl::GetRenderManager().GetTexture(pImage->textureId).pNvnTexture, kLevel);
    }
    for (s32 i = 0; i < part.rateCount; ++i) {
        cmd.ShadingRateImagePalette(static_cast<u32>(i), sizeof(Part::Rates), &part.pRates[i]);
    }
}

}  // namespace gsys
