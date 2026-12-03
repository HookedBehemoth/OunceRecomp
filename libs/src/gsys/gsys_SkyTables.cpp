#include "gsys/gsys_SkyTables.h"

#include <algorithm>

#include "agl/agl_LocalTargets.h"
#include "agl/agl_TextureDraw.h"
#include "engine/engine_Calls.h"
#include "nvn/nvn_Procs.h"

namespace gsys {

namespace {

constexpr u32 kTexture_Transmittance = 4;
constexpr u32 kTexture_Unk428 = 5;
constexpr u32 kTexture_Unk238 = 6;
constexpr u32 kColorMaskAll = 0xf;
constexpr u32 kColorMaskRgb = 7;

void DrawScreenQuad(agl::DrawHolder& holder) {
    const agl::VertexArray& quad = agl::record::GetShapeVertexArrays().screenQuad;
    agl::record::BindVertexStates(holder, quad);
    agl::record::BindVertexBuffers(holder, quad);
    const auto& mesh = reinterpret_cast<const agl::IndexStream&>(agl::record::GetShapeMeshes().screenQuad);
    agl::record::DrawIndices(holder, mesh, mesh.primitive, 1);
}

/// Draws into one of the view's textures (f_802a41f0 and what follows it)
class TableTarget {
public:
    TableTarget(agl::DrawHolder& holder, EnvSkyFogSettings& view, const agl::RegisteredTextureData& texture)
        : m_Holder(holder), m_View(view) {
        constexpr u32 kAllTargets = 0xff;
        agl::RenderBuffer& buffer = view.GetBuffer();
        for (s32 i = 0; i < agl::RenderBuffer::ColorTargetCount; ++i) buffer.SetRenderTargetColor(i, nullptr);
        buffer.SetRenderTargetDepth(nullptr);
        constexpr u16 k2dArray = 3;
        const u32 least = texture.shape.type == k2dArray ? texture.shape.height : 1u;
        const auto width = static_cast<f32>(std::max<u32>(texture.shape.width, 1));
        const auto height = static_cast<f32>(std::max<u32>(texture.shape.height, least));
        buffer.SetVirtualSize(width, height);
        buffer.SetPhysicalArea(0.0f, 0.0f, width, height);
        agl::Viewport viewport;
        viewport.vtable = reinterpret_cast<u64>(engine::GetAddresses().pViewportVtable) + agl::kVirtualTableHeader;
        viewport.bounds = agl::CalcViewportBounds(width, height, *static_cast<const s32*>(engine::GetAddresses().pViewportMode));
        agl::record::SetViewport(holder, viewport, buffer);
        agl::TargetData& target = view.GetTarget();
        target.Show(texture, 0, 0);
        buffer.SetRenderTargetColor(0, &reinterpret_cast<agl::RenderTargetColor&>(target));
        view.usedTargets |= 1;
        agl::record::BeginTargets(holder, buffer, kAllTargets);
    }
    ~TableTarget() {
        constexpr u32 kTargetsThenTextures = nvn::BarrierBits_OrderFragments | nvn::BarrierBits_InvalidateTexture;
        agl::record::PopTarget(m_Holder);
        const bool takesL2 = (agl::GetRenderManager().barrierFlags & agl::RenderManager::BarrierFlag_L2Cache) != 0;
        nvn::GetProcs().CommandBufferBarrier(m_Holder.pCommands, takesL2 ? kTargetsThenTextures | nvn::BarrierBits_InvalidateL2Cache
                                                                         : kTargetsThenTextures);
        m_View.usedTargets = 0;
    }
    TableTarget(const TableTarget&) = delete;
    TableTarget& operator=(const TableTarget&) = delete;

private:
    agl::DrawHolder& m_Holder;
    EnvSkyFogSettings& m_View;
};

void ApplyState(agl::DrawHolder& holder, u32 colorMask) {
    agl::DrawState state;
    agl::record::Initialize(state);
    state.depthTest = 0;
    state.depthWrite = 0;
    state.flags &= ~1u;
    if (colorMask != kColorMaskAll) state.colorMask = (state.colorMask & ~kColorMaskAll) | colorMask;
    agl::record::Apply(holder, state);
}

void BindBlocks(agl::DrawHolder& holder, const agl::ShaderProgram& program, RmSkyGround& sky, EnvSkyFogSettings& view) {
    agl::record::ResolveProgram(program.state.lock, program);
    agl::record::BindBlock(holder, sky.GetDimsBlock(), program.GetUniformBlockLocation(0), 0);
    agl::record::ResolveProgram(program.state.lock, program);
    agl::record::BindBlock(holder, view.GetAtmosphereBlock(), program.GetUniformBlockLocation(1), 0);
}

agl::TextureSampler& AsSampler(agl::TextureSamplerData& sampler) { return reinterpret_cast<agl::TextureSampler&>(sampler); }

const agl::ShaderProgram& GetSkyProgram(const RmSkyGround& sky) {
    constexpr u32 kOption_Stars = 2;   // (both names are guesses)
    constexpr u32 kOption_Second = 1;
    const agl::ShaderProgramVariations& variations = *sky.GetProgram(RmSkyGround::Program_Table).pVariations;
    u32 index = 0;
    if ((sky.flags & RmSkyGround::Flag_TableOption1) != 0) index += variations.GetOptionStride(kOption_Second);
    if ((sky.flags & RmSkyGround::Flag_TableOption2) != 0) index += variations.GetOptionStride(kOption_Stars);
    return *variations.GetVariation(index);
}

/// The same colour on the texture's whole area (f_83559ab0)
void FillTable(agl::DrawHolder& holder, EnvSkyFogSettings& view, agl::TextureSamplerData& table) {
    constexpr s32 kProgram_Fill = 42;
    constexpr u32 kConstant_Size = 1;
    constexpr u32 kConstant_Color = 9;
    const TableTarget target(holder, view, table);
    const agl::ShaderProgram& program = agl::record::GetSystemProgram(kProgram_Fill).pVariations->pPrograms[0];
    agl::record::BindProgram(holder, program);
    const auto* pColor = static_cast<const f32*>(engine::GetAddresses().pSkyTableFill);
    const f32 color[4] = {pColor[0], pColor[1], pColor[2], 1.0f};
    agl::record::SetConstant(holder, program, kConstant_Color, color, sizeof color);
    constexpr u16 k2dArray = 3;
    const u32 least = table.shape.type == k2dArray ? table.shape.height : 1u;
    const auto width = static_cast<f32>(std::max<u32>(table.shape.width, 1));
    const auto height = static_cast<f32>(std::max<u32>(table.shape.height, least));
    const f32 size[4] = {width, height, 1.0f / width, 1.0f / height};
    agl::record::SetConstant(holder, program, kConstant_Size, size, sizeof size);
    DrawScreenQuad(holder);
}

}  // namespace

void DrawSkyTables(RmSkyGround& sky, agl::DrawHolder& holder, u32 viewSlot) {
    constexpr u32 kOn = 7;
    constexpr u32 kAnyUse = RmSkyGround::Flag_Unk5 | RmSkyGround::Flag_Fog;
    if ((sky.flags & kOn) != kOn) return;
    EnvSkyFogSettings& view = sky.pFogSettings[viewSlot < sky.viewCount ? viewSlot : 0];
    if (view.enabledA != 1 || (sky.flags & RmSkyGround::Flag_TablesKept) != 0 || (sky.flags & kAnyUse) == 0) return;

    ApplyState(holder, kColorMaskAll);
    {
        const TableTarget target(holder, view, view.table);
        const agl::ShaderProgram& program = GetSkyProgram(sky);
        agl::record::BindProgram(holder, program);
        BindBlocks(holder, program, sky, view);
        agl::record::BindTexture(holder, program, kTexture_Transmittance, AsSampler(sky.GetTexture330()));
        DrawScreenQuad(holder);
    }
    if ((sky.flags & RmSkyGround::Flag_MoreTables) != 0) {
        {
            const TableTarget target(holder, view, view.GetTableB());
            const agl::ShaderProgram& program = *sky.GetProgram(RmSkyGround::Program_TableB).pVariations->pDefault;
            agl::record::BindProgram(holder, program);
            BindBlocks(holder, program, sky, view);
            agl::record::BindTexture(holder, program, kTexture_Unk428, AsSampler(sky.GetTexture428()));
            agl::record::BindTexture(holder, program, kTexture_Unk238, AsSampler(sky.GetTexture238()));
            DrawScreenQuad(holder);
        }
        const TableTarget target(holder, view, view.GetTableC());
        const agl::ShaderProgram& program = *sky.GetProgram(RmSkyGround::Program_TableC).pVariations->pDefault;
        agl::record::BindProgram(holder, program);
        BindBlocks(holder, program, sky, view);
        agl::record::BindTexture(holder, program, kTexture_Unk238, AsSampler(sky.GetTexture238()));
        DrawScreenQuad(holder);
    }
    if ((sky.flags & RmSkyGround::Flag_FillTables) == 0) return;
    ApplyState(holder, kColorMaskRgb);
    FillTable(holder, view, view.table);
    if ((sky.flags & RmSkyGround::Flag_MoreTables) == 0) return;
    FillTable(holder, view, view.GetTableB());
    FillTable(holder, view, view.GetTableC());
}

}  // namespace gsys
