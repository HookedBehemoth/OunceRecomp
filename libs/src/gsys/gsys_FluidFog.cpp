#include "gsys/gsys_FluidFog.h"

#include "agl/agl_DrawRecord.h"
#include "agl/agl_LocalTargets.h"
#include "agl/agl_RecordTexture.h"
#include "agl/agl_TextureSampling.h"
#include "engine/engine_Calls.h"
#include "gsys/gsys_Fluid.h"
#include "gsys/gsys_JobRecord.h"
#include "gsys/gsys_ScenePhaseParts.h"
#include "nvn/nvn_Procs.h"

namespace gsys {

namespace {

// The program's slots, and the view's textures it reads
constexpr u32 kSlot_Density = 1;
constexpr u32 kSlot_DepthZ = 5;
constexpr s32 kTexture_DepthZ = 26;

enum ProgramType : u32 {
    ProgramType_Depth = 2,
};

FluidView& GetView(const EnvFluid& fluid, u32 viewSlot) { return fluid.pViews[viewSlot < fluid.viewCount ? viewSlot : 0u]; }

bool IsDrawn(const EnvFluid& fluid) {
    constexpr u32 kNeeded = EnvFluid::Flag_HasHeightMap | EnvFluid::Flag_FogEnabled | EnvFluid::Flag_DrawsVolume;
    return (fluid.flags & kNeeded) == kNeeded && fluid.registeredAreaCount != 0;
}

const agl::ShaderProgram& GetProgram(const EnvFluid& fluid, const FluidArea& area, u32 type) {
    constexpr u32 kOption_ForceY = 1;
    const agl::ShaderProgramVariations& variations = *fluid.pVolumeProgram->pVariations;
    u32 index = type * variations.pOptions[0].stride;
    if (area.enableForceY == 1) index += variations.GetOptionStride(kOption_ForceY);
    return *variations.GetVariation(index);
}

void BindUniforms(agl::DrawHolder& holder, const agl::ShaderProgram& program, const agl::UniformBlock& block, u32 slot) {
    agl::record::ResolveProgram(program.state.lock, program);
    agl::record::BindBlock(holder, block, program.GetUniformBlockLocation(slot), 0);
}

void BindTexture(agl::DrawHolder& holder, const agl::ShaderProgram& program, u32 slot, const void* pTexture) {
    agl::record::BindTexture(holder, program, slot, *static_cast<agl::TextureSampler*>(const_cast<void*>(pTexture)));
}

void SetMeshMode(agl::DrawHolder& holder, bool isMesh) {
    constexpr u32 kMode_Vertices = 0;
    constexpr u32 kMode_Mesh = 1;
    nvn::GetProcs().CommandBufferSetGeometryProcessingMode(holder.pCommands, isMesh ? kMode_Mesh : kMode_Vertices);
}

void DrawVolume(agl::DrawHolder& holder, const EnvFluid& fluid) {
    constexpr u32 kTaskCount = 0x10;
    constexpr u32 kTaskCountLarge = 0x40;
    const bool isLarge = (fluid.flags & EnvFluid::Flag_LargeGrid) != 0;
    nvn::GetProcs().CommandBufferDrawMeshTasks(holder.pCommands, 0, isLarge ? kTaskCountLarge : kTaskCount);
}

}  // namespace

void DrawFluidDepth(EnvFluid& fluid, agl::DrawHolder& holder, const RmViewRecord& view, u32 width, u32 height) {
    constexpr u32 kFormat_Depth = 0x5c;
    constexpr u32 kTextureOption = 4;   // (DynamicTextureDesc::unk30, meaning unknown)
    constexpr u32 kTarget_Depth = 1u << 8;
    const FluidArea& area = fluid.GetActiveArea();
    if ((fluid.flags & EnvFluid::Flag_DrawsDepth) == 0 || !IsDrawn(fluid) || (area.enableVolumeRender & 1) == 0) return;

    FluidView& fluidView = GetView(fluid, view.viewSlot);
    agl::DynamicTextureDesc desc;
    desc.pName = "Fluid 2dVolume New Depth";
    desc.format = kFormat_Depth;
    desc.width = width;
    desc.height = height;
    desc.unk30 = kTextureOption;
    agl::DynamicTexture& texture = agl::record::AllocateTexture(holder, desc, engine::TexturePlace::FluidDepth);
    fluidView.pDepthTexture = &texture;
    reinterpret_cast<agl::TextureSamplerData&>(fluidView.depthSampler).Show(texture);

    agl::record::LocalDepthTarget target;
    target.SetTexture(&texture);
    agl::record::LocalBuffer local;
    local.SetSize(agl::record::GetSize(target.Get()));
    local.buffer.SetRenderTargetDepth(&target.Get());
    agl::RenderBufferClearValues values;
    for (auto& color : values.colors) color[3] = 1.0f;
    values.depth = 1.0f;
    local.Begin(holder, kTarget_Depth, kTarget_Depth, values);

    agl::DrawState state;
    agl::record::Initialize(state);
    state.depthTest = 1;
    state.depthWrite = 1;
    state.flags &= ~1u;
    state.colorMask = 0;
    agl::record::Apply(holder, state);
    SetMeshMode(holder, true);
    const agl::ShaderProgram& program = GetProgram(fluid, area, ProgramType_Depth);
    agl::record::BindProgram(holder, program);
    BindUniforms(holder, program, fluidView.block, 0);
    BindTexture(holder, program, kSlot_Density, &fluidView.drawDensitySampler);
    BindTexture(holder, program, kSlot_DepthZ, reinterpret_cast<const JobPass&>(view).pTextures[kTexture_DepthZ]);
    DrawVolume(holder, fluid);
    SetMeshMode(holder, false);
    agl::record::PopTarget(holder);
    if (texture.memory.pPool != nullptr) scene::Barrier(holder, scene::kShaderBarrier);
}

void FreeFluidDepth(EnvFluid& fluid, u32 viewSlot) { agl::record::FreeTexture(GetView(fluid, viewSlot).pDepthTexture); }

}  // namespace gsys
