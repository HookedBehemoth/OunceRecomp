#include "gsys/gsys_SurfaceVfx.h"

#include "agl/agl_DirtyWord.h"
#include "gsys/gsys_NoiseTexture.h"

#include <algorithm>
#include <cmath>
#include <cstring>

#include "agl/agl_LocalTargets.h"
#include "engine/engine_Calls.h"
#include "gsys/gsys_ScenePhaseParts.h"
#include "gsys/gsys_VfxDraw.h"
#include "nn/vfx/vfx_Renderer.h"
#include "nvn/nvn_Procs.h"
#include "sead/sead_Camera.h"
#include "sead/sead_Projection.h"

namespace gsys {

namespace {

/// Where the effects are drawn, seen from above
struct Area {
    s32 x = 0;   // its center
    s32 z = 0;
    f32 halfSize = 0.0f;
    f32 pixels = 0.0f;
    u32 method = 0;
};

/// What the effects' callbacks read of the pass
struct VfxPass {
    u64 unk00 = 0;
    const RmViewRecord* pView = nullptr;   // +0x08
    u8 unk10[0x68] = {};
    u8 unset[0x80];                        // +0x78
    u32 unkf8 = 0;
    u32 unkfc = 0;
    const void* pUnk100 = nullptr;
};
static_assert(NN_OFFSETOF(VfxPass, unset) == 0x78);
static_assert(NN_OFFSETOF(VfxPass, pUnk100) == 0x100);

VfxManager& GetManager() { return *static_cast<VfxManager*>(scene::GetVfxManager()); }

bool HasEmitters(u32 method) {
    const engine::Calls& calls = engine::GetCalls();
    const VfxManager& manager = GetManager();
    const u32 mask = 1u << method;
    if ((manager.methodEnable & mask) == 0) return false;
    if (manager.pSystem->HasGroupEmitters(0, mask)) return true;
    const s32 lastGroup = manager.pSystem->GetLastGroup();
    return manager.pSystem->HasGroupEmitters(lastGroup, mask);
}

void DrawEmitters(agl::DrawHolder& holder, u32 viewSlot, const RmViewRecord& view, const Area& area) {
    constexpr f32 kEyeHeight = 2100.0f;
    constexpr f32 kTargetHeight = 2000.0f;
    constexpr f32 kFar = 4000.0f;
    const engine::Addresses& addresses = engine::GetAddresses();
    const auto word = [](const void* pAddress) { return *static_cast<const f32*>(pAddress); };

    sead::OrthoProjection projection(0.0f, kFar, area.halfSize, -area.halfSize, -area.halfSize, area.halfSize);
    projection.SetDeviceRotation(*static_cast<const s32*>(addresses.pViewportMode));
    projection.SetDeviceDepthScaleOffset(word(addresses.pDeviceDepthScale), word(addresses.pDeviceDepthOffset));
    const f32 x = static_cast<f32>(area.x);
    const f32 z = static_cast<f32>(area.z);
    sead::LookAtCamera camera({x, kEyeHeight, z}, {x, kTargetHeight, z}, {-0.0f, -0.0f, -1.0f});
    camera.updateViewMatrix();

    VfxPass pass;
    std::memset(pass.unset, 0xff, sizeof pass.unset);
    pass.pView = &view;

    nn::vfx::CameraBlock block{};
    std::memcpy(block.view, &camera.getViewMatrix(), sizeof block.view);
    const auto& device = projection.GetDeviceProjectionMatrix(*static_cast<const s32*>(addresses.pGraphicsDepthMode));
    std::memcpy(block.projection, &device, sizeof block.projection);
    const auto& m = block.view;
    for (s32 i = 0; i < 3; i++) block.eye[i] = std::fma(-m[2][i], m[2][3], -std::fma(m[1][3], m[1][i], m[0][i] * m[0][3]));   // (a zero's sign is the game's)
    block.width = area.pixels;
    block.height = area.pixels;
    block.nearPlane = projection.GetNear();
    block.farPlane = projection.GetFar();
    block.value8c = projection.GetAspect();
    block.value94 = 1.0f;
    block.pGfxContext = &holder;
    block.viewIndex = viewSlot;
    block.method = area.method;
    block.texture = nn::gfx::DescriptorSlot(u64{0});
    block.targetD0 = -1;
    block.targetD4 = -1;
    block.pGroups = &pass;
    const s32 group = 0;
    GetManager().DrawMethodDispatch(reinterpret_cast<VfxGfxContext*>(&holder), &group, 1, 1u << area.method, block, true);
}

/// The target and the viewport over all of it; what is drawn there has to be done before it is read
template <typename Draw>
void DrawInto(agl::DrawHolder& holder, const ShadowViewSource& texture, f32 pixels, const ShadowViewSource& current, const Draw& draw) {
    {
        agl::record::LocalColorTarget color;
        color.SetTexture(&texture);
        agl::record::LocalBuffer buffer;
        buffer.buffer.SetRenderTargetColor(0, &color.Get());
        buffer.SetSize({pixels, pixels});
        agl::record::SetViewport(holder, buffer.viewport, buffer.buffer);
        agl::record::SetUpTargets(holder, buffer.buffer, buffer.viewport, 0, 0, agl::RenderBufferClearValues{});
        draw();
        agl::record::PopTarget(holder);
    }
    if (reinterpret_cast<const agl::RegisteredTextureData&>(current).memory.pPool == nullptr) return;
    constexpr u32 kTargetBarrier = 0x11;
    constexpr u32 kL2Cache = 0x100;
    const bool takesL2 = (agl::GetRenderManager().barrierFlags & agl::RenderManager::BarrierFlag_L2Cache) != 0;
    nvn::GetProcs().CommandBufferBarrier(holder.pCommands, takesL2 ? kTargetBarrier | kL2Cache : kTargetBarrier);
}

void DrawFluidEffects(EnvFluid& fluid, agl::DrawHolder& holder, u32 viewSlot, const RmViewRecord& view,
                      FluidTexturePair<0x80> FluidView::*pPair, u32 method) {
    const FluidView& fluidView = fluid.pViews[viewSlot < fluid.viewCount ? viewSlot : 0u];
    const FluidTexturePair<0x80>& pair = fluidView.*pPair;
    const bool isResting = (fluid.flags & EnvFluid::Flag_Resting) != 0;
    const f32 pixels = static_cast<f32>(static_cast<s32>(fluid.resolution));
    DrawInto(holder, isResting ? pair.GetCurrent() : pair.GetOther(), pixels, pair.GetCurrent(), [&] {
        if (!HasEmitters(method)) return;
        constexpr f32 kHalfSize = 16.0f;
        constexpr f32 kLargeHalfSize = 32.0f;
        const bool isLarge = (fluid.flags & EnvFluid::Flag_LargeGrid) != 0;
        DrawEmitters(holder, viewSlot, view,
                     {fluidView.previousCell.x, fluidView.previousCell.z, isLarge ? kLargeHalfSize : kHalfSize, pixels, method});
    });
}

}  // namespace

void WaterSim::DrawEffects(agl::DrawHolder& holder, u32 viewSlot, const RmViewRecord& view) {
    constexpr u32 kMethod = 0x10;
    constexpr f32 kPixels = 256.0f;
    constexpr f32 kHalfSize = 8.0f;
    if ((flags & Flag_SkipEffects) != 0) {
        flags &= ~Flag_SkipEffects;
        return;
    }
    if (!HasEmitters(kMethod)) {
        flags &= ~Flag_HasEffects;
        return;
    }
    flags |= Flag_HasEffects;
    const View& simView = GetView(viewSlot);
    const ShadowViewSource& target = simView.height.GetCurrent();
    DrawInto(holder, target, kPixels, target,
             [&] { DrawEmitters(holder, viewSlot, view, {simView.centerX, simView.centerZ, kHalfSize, kPixels, kMethod}); });
}

void DrawFluidFogEffects(EnvFluid& fluid, agl::DrawHolder& holder, u32 viewSlot, const RmViewRecord& view) {
    constexpr u32 kMethod = 0x19;
    DrawFluidEffects(fluid, holder, viewSlot, view, &FluidView::fogState, kMethod);
}

void DrawFluidVelocityEffects(EnvFluid& fluid, agl::DrawHolder& holder, u32 viewSlot, const RmViewRecord& view) {
    constexpr u32 kMethod = 4;
    DrawFluidEffects(fluid, holder, viewSlot, view, &FluidView::velocity, kMethod);
}

void DrawFluidEffects(EnvFluid& fluid, agl::DrawHolder& holder, const RmViewRecord& view) {
    if (fluid.enabled != 1) return;
    if ((fluid.flags & EnvFluid::Flag_NoStep) != 0) {
        fluid.flags &= ~EnvFluid::Flag_NoStep;
        return;
    }
    auto* pNoise = reinterpret_cast<NoiseTexture*>(const_cast<u8*>(fluid.pNoise));
    agl::UpdateDirty(pNoise->dirty, [&](u32) { engine::GetCalls().noise_gradient_render(pNoise, &holder); });
    DrawFluidFogEffects(fluid, holder, view.viewSlot, view);
    DrawFluidVelocityEffects(fluid, holder, view.viewSlot, view);
}

}  // namespace gsys
