#include "gsys/gsys_FluidFog.h"

#include "agl/agl_DrawRecord.h"
#include "agl/agl_LocalTargets.h"
#include "agl/agl_RecordTexture.h"
#include "agl/agl_TextureSampling.h"
#include "engine/engine_Calls.h"
#include "gsys/gsys_BakeStream.h"
#include "gsys/gsys_ColorCopy.h"
#include "gsys/gsys_Fluid.h"
#include "gsys/gsys_JobRecord.h"
#include "gsys/gsys_SceneDispatch.h"
#include "gsys/gsys_SceneShadingAnalyzer.h"
#include "gsys/gsys_ScenePhaseParts.h"
#include "nn/gfx/gfx_CommandBuffer.h"

namespace gsys {

namespace {

// The program's slots, and the view's textures it reads
constexpr u32 kSlot_Density = 1;
constexpr u32 kSlot_DepthZ = 5;
constexpr s32 kTexture_DepthZ = 26;

enum ProgramType : u32 {
    ProgramType_Fog = 0,
    ProgramType_FogHighQuality = 1,
    ProgramType_Depth = 2,
    ProgramType_FogThin = 4,
    ProgramType_FogInnerRoom = 5,
};

FluidView& GetView(const EnvFluid& fluid, u32 viewSlot) { return fluid.pViews[viewSlot < fluid.viewCount ? viewSlot : 0u]; }

bool IsDrawn(const EnvFluid& fluid) {
    constexpr EnvFluidFlag kNeeded = EnvFluidFlag::HasHeightMap | EnvFluidFlag::FogEnabled | EnvFluidFlag::DrawsVolume;
    return NN_UTIL_HAS_ALL(fluid.flags, kNeeded) && fluid.registeredAreaCount != 0;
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
    agl::record::BindBlock(block, holder, program.GetUniformBlockLocation(slot), 0);
}

void BindStorage(agl::DrawHolder& holder, const agl::ShaderProgram& program, const agl::UniformBlock& block, u32 slot) {
    agl::record::ResolveProgram(program.state.lock, program);
    agl::record::BindBlock(block, holder, program.GetStorageBlockLocation(slot), 0);
}

void BindTexture(agl::DrawHolder& holder, const agl::ShaderProgram& program, u32 slot, const void* pTexture) {
    agl::record::BindTexture(program, holder, slot, *static_cast<agl::TextureSampler*>(const_cast<void*>(pTexture)));
}

void SetMeshMode(agl::DrawHolder& holder, bool isMesh) {
    constexpr u32 kMode_Vertices = 0;
    constexpr u32 kMode_Mesh = 1;
    nn::gfx::CommandBuffer(holder.pCommands).SetGeometryMode(isMesh ? kMode_Mesh : kMode_Vertices);
}

void DrawVolume(agl::DrawHolder& holder, const EnvFluid& fluid) {
    constexpr u32 kTaskCount = 0x10;
    constexpr u32 kTaskCountLarge = 0x40;
    const bool isLarge = NN_UTIL_HAS_ANY(fluid.flags, EnvFluidFlag::LargeGrid);
    nn::gfx::CommandBuffer(holder.pCommands).DrawMeshTasks(0, isLarge ? kTaskCountLarge : kTaskCount);
}

}  // namespace

void DrawFluidDepth(EnvFluid& fluid, agl::DrawHolder& holder, const RmViewRecord& view, u32 width, u32 height) {
    constexpr u32 kTextureOption = 4;   // (DynamicTextureDesc::unk30, meaning unknown)
    constexpr u32 kTarget_Depth = 1u << 8;
    const FluidArea& area = fluid.GetActiveArea();
    if (!NN_UTIL_HAS_ANY(fluid.flags, EnvFluidFlag::DrawsDepth) || !IsDrawn(fluid) ||
        (area.enableVolumeRender & 1) == 0) return;

    FluidView& fluidView = GetView(fluid, view.viewSlot);
    agl::DynamicTextureDesc desc;
    desc.pName = "Fluid 2dVolume New Depth";
    desc.format = agl::TextureFormat::D32_Float;
    desc.width = width;
    desc.height = height;
    desc.unk30 = kTextureOption;
    agl::DynamicTexture& texture = agl::record::AllocateTexture(holder, desc, engine::TexturePlace::FluidDepth);
    fluidView.pDepthTexture = &texture;
    fluidView.depthSampler.Show(texture);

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
    agl::record::Apply(state, holder);
    SetMeshMode(holder, true);
    const agl::ShaderProgram& program = GetProgram(fluid, area, ProgramType_Depth);
    agl::record::BindProgram(program, holder);
    BindUniforms(holder, program, fluidView.block, 0);
    BindTexture(holder, program, kSlot_Density, &fluidView.drawDensitySampler);
    BindTexture(holder, program, kSlot_DepthZ, reinterpret_cast<const JobPass&>(view).pTextures[kTexture_DepthZ]);
    DrawVolume(holder, fluid);
    SetMeshMode(holder, false);
    agl::record::PopTarget(holder);
    if (texture.memory.pPool != nullptr) scene::Barrier(holder, scene::kShaderBarrier);
}

void DrawFluidFog(EnvFluid& fluid, agl::DrawHolder& holder, RmViewRecord& view) {
    constexpr u8 kBlend_Zero = 1;
    constexpr u32 kCamera = 1;
    constexpr u32 kBlock_Fluid = 0;
    constexpr u32 kBlock_Camera = 8;
    constexpr u32 kBlock_Environment = 9;
    constexpr u32 kStorage_540 = 1;
    constexpr u32 kStorage_538 = 2;
    constexpr u32 kStorage_Shading = 3;
    constexpr u32 kStorage_Scene = 4;
    constexpr u32 kSlot_FogD = 6;
    constexpr u32 kSlot_FogC = 7;
    constexpr u32 kSlot_FluidDepth = 8;
    constexpr u32 kSlot_HalfDepth = 9;
    constexpr u32 kSlot_LightDirection = 10;
    constexpr u32 kSlot_FogA = 11;
    constexpr u32 kSlot_FogB = 12;
    constexpr u32 kSlot_Part = 16;
    if (!IsDrawn(fluid)) return;
    // (the world's scene is the pass that calls this)
    const RmScene* pScene = s_pEnvPlayer->pScene;
    if (pScene == nullptr || pScene->pShadingAnalyzer == nullptr) return;
    const auto& pass = reinterpret_cast<const ColorCopyPass&>(*pScene);
    if (pass.pTexturePart == nullptr) return;
    const FluidArea& area = fluid.GetActiveArea();
    if (!NN_UTIL_HAS_ANY(fluid.flags, EnvFluidFlag::DrawsFog) || area.enableVolumeRender != 1) return;
    const u32 viewSlot = view.viewSlot;
    const agl::UniformBlock* pSceneStorage = &s_pProbeManager->block;

    agl::DrawState state;
    agl::record::Initialize(state);
    state.depthTest = 1;
    state.depthWrite = 0;
    state.flags |= 1u;
    state.blend[0].srcAlpha = kBlend_Zero;
    state.blend[1].srcAlpha = kBlend_Zero;
    agl::record::Apply(state, holder);
    SetMeshMode(holder, true);
    const bool isThin = (area.drawModeThin & 1) != 0 || NN_UTIL_HAS_ANY(fluid.flags, EnvFluidFlag::LargeGrid);
    const u32 type = area.innerRoomFix != 0  ? ProgramType_FogInnerRoom
                     : area.highQuality != 0 ? ProgramType_FogHighQuality
                     : isThin                ? ProgramType_FogThin
                                             : ProgramType_Fog;
    const agl::ShaderProgram& program = GetProgram(fluid, area, type);
    agl::record::BindProgram(program, holder);
    FluidView& fluidView = GetView(fluid, viewSlot);
    BindUniforms(holder, program, fluidView.block, kBlock_Fluid);
    agl::ViewCamera& camera = view.pCameras[view.cameraCount > kCamera ? kCamera : 0u];
    camera.flags = camera.flags | agl::ViewCameraFlag::Used;
    BindUniforms(holder, program, camera.viewBlock, kBlock_Camera);
    EnvUniformBlock& env = view.envBlocks[0];
    if (__atomic_fetch_or(&env.writeClaimed, 1u, __ATOMIC_ACQ_REL) == 0) view.WriteEnvBlock(0);
    BindUniforms(holder, program, env.block, kBlock_Environment);

    const agl::PrimitiveTextures& system = *agl::s_pPrimitiveTextures;
    BindTexture(holder, program, kSlot_Density, &fluidView.drawDensitySampler);
    const EnvVolumeFog& volumeFog = *pass.pVolumeFog;
    BindTexture(holder, program, kSlot_FogD, volumeFog.enabled == 1 ? &volumeFog.textureD : static_cast<const void*>(system.Get(agl::PrimitiveTexture::Black3D)));
    BindTexture(holder, program, kSlot_FogC, volumeFog.enabled == 1 ? &volumeFog.textureC : static_cast<const void*>(system.Get(agl::PrimitiveTexture::Black3D)));
    BindTexture(holder, program, kSlot_DepthZ, view.pTextures[kTexture_DepthZ]);
    const auto& parts = *pass.pTexturePart;
    BindTexture(holder, program, kSlot_Part, &parts.pViews[viewSlot < parts.viewCount ? viewSlot : 0u].inputB);
    const bool hasDepth = NN_UTIL_HAS_ANY(fluid.flags, EnvFluidFlag::DrawsDepth);
    BindTexture(holder, program, kSlot_FluidDepth, hasDepth ? static_cast<const void*>(&fluidView.depthSampler) : system.Get(agl::PrimitiveTexture::White2D));
    BindTexture(holder, program, kSlot_LightDirection, view.pTextures[scene::kTexture_LightDirection]);
    BindTexture(holder, program, kSlot_FogA, view.pTextures[scene::kTexture_FogA]);
    BindTexture(holder, program, kSlot_FogB, view.pTextures[scene::kTexture_FogB]);
    const void* pHalfDepth = system.Get(agl::PrimitiveTexture::White2D);
    if (pass.pDispatchSource != nullptr && pass.pDispatchSource->IsOn()) {
        const SceneDispatchSource::View& fogView = pass.pDispatchSource->GetView(viewSlot);
        if (fogView.pTextureE != nullptr) pHalfDepth = &fogView.samplerE;
    }
    BindTexture(holder, program, kSlot_HalfDepth, pHalfDepth);
    BindStorage(holder, program, *view.pBlocks538[1], kStorage_540);
    BindStorage(holder, program, *view.pBlocks538[0], kStorage_538);
    BindStorage(holder, program, pScene->pShadingAnalyzer->tint, kStorage_Shading);
    BindStorage(holder, program, *pSceneStorage, kStorage_Scene);
    DrawVolume(holder, fluid);
    SetMeshMode(holder, false);
}

void FreeFluidDepth(EnvFluid& fluid, u32 viewSlot) { agl::record::FreeTexture(GetView(fluid, viewSlot).pDepthTexture); }

}  // namespace gsys
