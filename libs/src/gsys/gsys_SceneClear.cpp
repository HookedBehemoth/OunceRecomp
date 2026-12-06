#include "gsys/gsys_SceneClear.h"
#include "agl/agl_OcclusionDepth.h"

#include <utility>

#include "agl/agl_DepthBufferDraw.h"
#include "agl/agl_DrawRecord.h"
#include "agl/agl_RecordSampler.h"
#include "agl/agl_RecordTexture.h"
#include "agl/agl_TextureDraw.h"
#include "engine/engine_Calls.h"
#include "gsys/gsys_Env.h"
#include "gsys/gsys_ViewCameraHolder.h"

namespace gsys {

namespace {

constexpr s32 kSlot_Color = 18;
constexpr s32 kSlot_Depth = 19;
constexpr f32 kGamma = 2.2f;

using agl::DepthBufferDraw;
using agl::DepthLevel;

struct Point {
    f32 x = 0.0f;
    f32 y = 0.0f;
};

agl::RenderBuffer& GetTargetBuffer(RenderPassConfigEntry& entry) { return reinterpret_cast<agl::RenderBuffer&>(entry.targetViewport); }

agl::TextureSamplerData& GetRawDepth(RenderPassConfigEntry& entry) {
    return DepthBufferDraw::Get(entry.depthBuffer).levels[0].kinds[DepthLevel::Raw].samplers[DepthLevel::Sampler_A];
}

bool IsTurned(const agl::ViewportBounds& bounds) {
    return bounds.mode == sead::DeviceRotation::kRot90 || bounds.mode == sead::DeviceRotation::kRot270;
}

/// The viewport's first corner in the buffer's pixels, the screen turned as its mode says (f_802712b0)
Point GetCorner(const agl::ViewportBounds& bounds, const agl::RenderBuffer& buffer) {
    const f32 width = buffer.GetVirtualWidth();
    const f32 height = buffer.GetVirtualHeight();
    Point corner{bounds.x0, bounds.y0};
    switch (bounds.mode) {
        case sead::DeviceRotation::kRot90: corner = {bounds.y0, (height - (bounds.x1 + bounds.x0)) + bounds.x0}; break;
        case sead::DeviceRotation::kRot270: corner = {(width - (bounds.y1 + bounds.y0)) + bounds.y0, bounds.x0}; break;
        case sead::DeviceRotation::kRot180: corner = {(width - (bounds.x1 + bounds.x0)) + bounds.x0, (height - (bounds.y1 + bounds.y0)) + bounds.y0}; break;
        case sead::DeviceRotation::kFlipX: corner = {(width - (bounds.x1 + bounds.x0)) + bounds.x0, bounds.y0}; break;
        case sead::DeviceRotation::kFlipY: corner = {bounds.x0, (height - (bounds.y1 + bounds.y0)) + bounds.y0}; break;
        default: break;
    }
    const f32* pArea = buffer.GetPhysicalArea();
    return {pArea[0] + (pArea[2] - pArea[0]) * (corner.x / width), pArea[1] + (pArea[3] - pArea[1]) * (corner.y / height)};
}

/// The viewport's size in the buffer's pixels
Point GetSize(const agl::ViewportBounds& bounds, const agl::RenderBuffer& buffer) {
    f32 width = bounds.x1 - bounds.x0;
    f32 height = bounds.y1 - bounds.y0;
    if (IsTurned(bounds)) std::swap(width, height);
    const f32* pArea = buffer.GetPhysicalArea();
    return {((pArea[2] - pArea[0]) * width) / buffer.GetVirtualWidth(), ((pArea[3] - pArea[1]) * height) / buffer.GetVirtualHeight()};
}

/// The same corner, counted from the buffer's bottom
Point GetBottomCorner(const agl::ViewportBounds& bounds, const agl::RenderBuffer& buffer) {
    const Point corner = GetCorner(bounds, buffer);
    const f32* pArea = buffer.GetPhysicalArea();
    return {corner.x, ((pArea[3] - pArea[1]) - GetSize(bounds, buffer).y) - corner.y};
}

/// The colour drawn before, into the scene's target
void CopyColor(agl::DrawHolder& holder, RenderPassConfigEntry& entry) {
    agl::DrawState state;
    agl::record::Initialize(state);
    state.depthTest = 0;
    state.depthWrite = 0;
    state.flags = 0;
    agl::record::Apply(holder, state);

    const agl::RenderBuffer& target = GetTargetBuffer(entry);
    const auto& source = reinterpret_cast<const agl::RenderBuffer&>(entry.preToneTarget);
    const Point corner = GetBottomCorner(entry.viewport.bounds, target);
    const Point size = GetSize(entry.viewport.bounds, target);
    const Point sourceCorner = GetBottomCorner(entry.preToneViewport.bounds, source);
    agl::record::Sampler sampler(false);
    sampler.Set(&agl::record::GetShown(reinterpret_cast<agl::RenderTarget&>(entry.preToneColorTarget)));

    const Point end{corner.x + size.x, corner.y + size.y};
    agl::Viewport viewport;
    viewport.vtable = agl::record::GetViewportVirtuals();
    viewport.bounds = {.x0 = corner.x < end.x ? corner.x : end.x,
                       .y0 = corner.y < end.y ? corner.y : end.y,
                       .x1 = corner.x < end.x ? end.x : corner.x,
                       .y1 = corner.y < end.y ? end.y : corner.y,
                       .mode = agl::s_ViewportMode,
                       .depthNear = 0.0f,
                       .depthFar = 1.0f};
    const f32 scale[2] = {1.0f / entry.preToneScale[0], 1.0f / entry.preToneScale[1]};
    const f32 position[2] = {-(scale[0] * sourceCorner.x), -(scale[1] * sourceCorner.y)};
    agl::record::TextureDraw draw;
    draw.pSampler = reinterpret_cast<agl::TextureSamplerData*>(&sampler.Get());
    draw.pViewport = &viewport;
    draw.pScale = scale;
    draw.pPosition = position;
    if ((entry.flags & RenderPassConfigEntry::Flag_GammaCopy) != 0) {
        agl::record::DrawGammaTexture(holder, draw, kGamma);
    } else {
        agl::record::DrawPlainTexture(holder, draw);
    }
}

void ClearTargets(const RenderPassConfig& config, agl::DrawHolder& holder, RenderPassConfigEntry& entry, u32 flags, bool keepsColor,
                  const f32 (&color)[4]) {
    constexpr u8 kFirstStencilFormat = 0x5d;
    constexpr u32 kStencilFormats = 2;
    constexpr u32 kColors = 0xff;
    constexpr u32 kDepth = 1u << 8;
    constexpr u32 kStencil = 1u << 9;
    constexpr u32 kSecondCleared = 1u << 2;   // (bit 2 goes with the color of target 1: so the engine has it)
    agl::RenderBufferClearValues values;
    for (auto& target : values.colors) {
        for (s32 i = 0; i < 4; ++i) target[i] = color[i];
    }
    const bool clearsSecond = (config.flags & RenderPassConfig::Flag_QueueSet13) != 0;
    if (clearsSecond) {
        for (f32& channel : values.colors[1]) channel = 0.0f;
    }
    values.depth = (flags & SceneClearFlag::DepthToZero) != 0 ? 0.0f : 1.0f;
    values.stencil = config.clearStencil;

    const bool hasStencil = static_cast<u32>(GetRawDepth(entry).format) - kFirstStencilFormat < kStencilFormats;
    const u32 depth = hasStencil ? kDepth | kStencil : kDepth;
    const bool clearsColor = (flags & SceneClearFlag::ClearsColor) != 0;
    const bool usesColors = keepsColor || clearsColor || (entry.flags & RenderPassConfigEntry::Flag_ToneMappedTarget) != 0;
    const u32 used = usesColors ? kColors | depth : depth;
    const u32 cleared = (!keepsColor && clearsColor ? 1u : 0u) | (clearsSecond ? kSecondCleared : 0u) | depth;
    agl::RenderBuffer& buffer = GetTargetBuffer(entry);
    agl::record::SetViewport(holder, entry.viewport, buffer);
    agl::record::SetUpTargets(holder, buffer, entry.viewport, used, cleared, values);
}

}  // namespace

void ClearSceneTargets(RenderPassConfig& config, agl::DrawHolder& holder, u32 viewSlot, u32 flags, const f32 (&color)[4]) {
    RenderPassConfigEntry& entry = config.GetEntry(viewSlot);
    const bool keepsColor = entry.pColorTexture != nullptr && (flags & SceneClearFlag::KeepsColor) != 0;
    ClearTargets(config, holder, entry, flags, keepsColor, color);
    if (keepsColor) CopyColor(holder, entry);
    agl::record::PopTarget(holder);

    DepthBufferDraw& depth = DepthBufferDraw::Get(entry.depthBuffer);
    depth.WriteConstants();
    if ((depth.flags & DepthBufferDraw::Flag_Grid) != 0) depth.ClearGrid(holder);
}

void ClearScene(RenderPassConfig& config, agl::DrawHolder& holder, RmViewRecord& view, const ViewWorkEnd* pDebug) {
    if (view.pViewport == nullptr) return;
    const ViewCameraHolder& camera = *view.pCameraHolder;
    const bool isDebug = pDebug != nullptr && ((pDebug->flags & (ViewWorkEnd::Flag_NoFrameOverride | ViewWorkEnd::Flag_ClearsColor)) != 0 ||
                                               pDebug->debugMode == 1 || pDebug->debugMode == 2);
    f32 color[4];
    if (isDebug) {
        const u8* pBytes = engine::debug_clear_color(const_cast<ViewWorkEnd*>(pDebug));
        for (s32 i = 0; i < 4; ++i) color[i] = static_cast<f32>(pBytes[3 - i]) / 255.0f;
    } else {
        for (s32 i = 0; i < 4; ++i) color[i] = camera.clearColor[i];
    }

    u32 flags = 0;
    if (!isDebug && (camera.flags884 & ViewCameraHolder::Flag884_KeepsColor) != 0) flags |= SceneClearFlag::KeepsColor;
    if (isDebug || (camera.flags92 & ViewCameraHolder::Flag92_ClearsColor) != 0) flags |= SceneClearFlag::ClearsColor;
    if ((view.pCameras->flags46a & RenderViewCamera::Flag46a_ProjectionSign) != 0) flags |= SceneClearFlag::DepthToZero;
    ClearSceneTargets(config, holder, view.viewSlot, flags, color);

    RenderPassConfigEntry& entry = config.GetEntry(view.viewSlot);
    view.SetTexture(kSlot_Color, entry.blurTextureA);
    view.SetTexture(kSlot_Depth, &GetRawDepth(entry));
}

}  // namespace gsys
