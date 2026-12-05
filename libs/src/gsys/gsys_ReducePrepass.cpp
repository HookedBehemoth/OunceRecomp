#include "agl/agl_DrawRecord.h"
#include "agl/agl_LocalTargets.h"
#include "agl/agl_RecordTexture.h"
#include "agl/agl_TextureSampling.h"
#include "engine/engine_Calls.h"
#include "gsys/gsys_SceneDispatch.h"
#include "gsys/gsys_ScenePhaseParts.h"
#include "gsys/gsys_VfxDraw.h"
#include "nn/gfx/gfx_CommandBuffer.h"

namespace gsys {

namespace {

bool HasFogEmitters(const VfxManager& manager) {
    constexpr u32 kMask = 1u << VfxDrawMethod_FogPrePass;
    if ((manager.methodEnable & kMask) == 0) return false;
    const nn::vfx::System& system = *manager.pSystem;
    return system.HasGroupEmitters(0, kMask) || system.HasGroupEmitters(system.GetLastGroup(), kMask);
}

}  // namespace

void SceneDispatchSource::DrawReducePrepass(agl::DrawHolder& holder, u32 viewSlot, RmViewRecord& view, RenderPassConfig& config) {
    constexpr u32 kFormat = 0x2c;
    constexpr u32 kTextureOption = 4;   // (DynamicTextureDesc::unk30, meaning unknown)
    constexpr u32 kTargetColor0 = 1u << 0;
    if (!IsOn()) return;
    VfxManager& manager = *static_cast<VfxManager*>(scene::GetVfxManager());
    if (!HasFogEmitters(manager)) return;

    const auto& reduced = reinterpret_cast<const agl::RenderBuffer&>(config.GetEntry(viewSlot).reducedBuffer);
    const f32* pArea = reduced.GetPhysicalArea();
    agl::DynamicTextureDesc desc;
    desc.pName = "ReducePrePass";
    desc.format = kFormat;
    desc.width = static_cast<u32>(pArea[2] - pArea[0]);
    desc.height = static_cast<u32>(pArea[3] - pArea[1]);
    desc.unk30 = kTextureOption;
    agl::DynamicTexture& texture = agl::record::AllocateTexture(holder, desc, engine::TexturePlace::ReducePrepass);

    View& fogView = GetView(viewSlot);
    fogView.pTextureC = &texture;
    auto& target = reinterpret_cast<agl::RenderTargetColor&>(fogView.target);
    agl::record::SetTargetTexture(target, agl::record::GetShown(texture));
    reinterpret_cast<agl::TextureSamplerData&>(fogView.samplerD).Show(texture);
    auto& buffer = reinterpret_cast<agl::RenderBuffer&>(fogView.buffer);
    buffer.SetRenderTargetColor(0, &target);

    agl::record::LocalBuffer local;   // (its viewport alone)
    local.SetSize({buffer.GetVirtualWidth(), buffer.GetVirtualHeight()});
    agl::record::SetViewport(holder, local.viewport, buffer);
    agl::RenderBufferClearValues values;
    for (auto& color : values.colors) {
        for (s32 i = 0; i < 4; i++) color[i] = clearColor[i];
    }
    values.depth = 1.0f;
    agl::record::SetUpTargets(holder, buffer, local.viewport, kTargetColor0, kTargetColor0, values);
    manager.DrawByMethod(reinterpret_cast<const VfxFogSet&>(*this), reinterpret_cast<VfxGfxContext*>(&holder), viewSlot,
                         VfxDrawMethod_FogPrePass, reinterpret_cast<const VfxDrawView&>(view),
                         reinterpret_cast<const VfxViewSet&>(config), desc.width, desc.height);
    agl::record::PopTarget(holder);

    if (texture.memory.pPool == nullptr) return;
    constexpr u32 kTargetBarrier = 0x12;
    constexpr u32 kL2Cache = 0x100;
    const bool takesL2 = (agl::GetRenderManager().barrierFlags & agl::RenderManager::BarrierFlag_L2Cache) != 0;
    nn::gfx::CommandBuffer(holder.pCommands).Barrier(takesL2 ? kTargetBarrier | kL2Cache : kTargetBarrier);
}

}  // namespace gsys
