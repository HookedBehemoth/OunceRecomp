// What the sun shadow's pass does with the game's textures and command buffers: the cascades' depth array, the targets,
// the scissor, the end of a view.
#include "agl/agl_DrawRecord.h"
#include "agl/agl_PrimitiveDraw.h"
#include "agl/agl_GameLayer.h"
#include "agl/agl_DynamicTextureAllocator.h"
#include "agl/agl_RecordTexture.h"
#include "agl/agl_TextureSampling.h"
#include "engine/engine_Calls.h"
#include "engine/engine_System.h"
#include "engine/engine_FunctionObject.h"
#include "gsys/gsys_GameLayer3D.h"
#include "gsys/gsys_Env.h"
#include "gsys/gsys_PassJobs.h"
#include "gsys/gsys_RenderPipeline.h"
#include "gsys/gsys_SunShadow.h"
#include "agl/agl_DepthBufferDraw.h"
#include "nn/gfx/gfx_CommandBuffer.h"
#include "nn/gfx/gfx_Enum.h"
#include "nn/util/util_Matrix.h"

namespace gsys {

namespace {

constexpr usize kReducedOffset = 0x758;   // of the reduced copy, in the target

agl::DrawHolder& Draw(agl::JobHolder* pHolder) { return *reinterpret_cast<agl::DrawHolder*>(pHolder); }

agl::Viewport MakeViewport(const ShadowViewport& from) {
    agl::Viewport viewport;
    viewport.vtable = agl::record::GetViewportVirtuals();
    viewport.bounds = {from.minX, from.minY, from.maxX, from.maxY, from.rotation, from.minZ, from.maxZ};
    return viewport;
}

void FreeTexture(void* pTexture) {
    if (pTexture == nullptr) return;
    agl::record::FreeTexture(pTexture);
}

agl::DepthPyramid& GetReduced(SunShadowTarget& target) {
    return *reinterpret_cast<agl::DepthPyramid*>(reinterpret_cast<u8*>(&target) + kReducedOffset);
}

/// What the target holds besides the cascades' own depth array
void ReleaseBlocks(SunShadowTarget& target) {
    FreeTexture(target.pHalfDepth);
    target.pHalfDepth = nullptr;
    FreeTexture(target.pQuarterDepth);
    target.pQuarterDepth = nullptr;
}

void SetTexture(agl::RenderTargetDepth& target, const ShadowViewSource& source) {
    target.Show(source, 0, 0);
}

}  // namespace

void SetShadowViewport(const ShadowViewport& viewport, agl::JobHolder* pHolder, agl::RenderBuffer& buffer) {
    agl::record::SetViewport(MakeViewport(viewport), Draw(pHolder), buffer);
}

void SetShadowScissor(const ShadowViewport& scissor, agl::JobHolder* pHolder, agl::RenderBuffer& buffer) {
    agl::record::SetScissor(MakeViewport(scissor), Draw(pHolder), buffer);
}

void SetupShadowRenderTarget(agl::RenderBuffer& buffer, agl::JobHolder* pHolder, const ShadowViewport& viewport, u32 targetFlags,
                             u32 clearFlags, const f32 clearValues[33]) {
    agl::Viewport view = MakeViewport(viewport);
    agl::RenderBufferClearValues values;
    const f32* pValue = clearValues;
    for (auto& color : values.colors) {
        for (f32& channel : color) channel = *pValue++;
    }
    values.depth = *pValue;
    agl::record::SetUpTargets(buffer, Draw(pHolder), view, targetFlags, clearFlags, values);
}

void FreeShadowBlock(agl::DynamicTexture* pTexture) { FreeTexture(pTexture); }

u32 GetGraphicsSystemFlags() { return agl::GetRenderManager().barrierFlags; }

void PopShadowRenderTarget(agl::RenderTarget* pTarget, agl::JobHolder* pHolder) {
    agl::record::BeginBuffer(Draw(pHolder), pTarget);
}

void ShadowBarrier(agl::JobHolder* pHolder, u32 bits) {
    nn::gfx::CommandBuffer(pHolder->commandBuffer.GetNativeCommandBuffer()).Barrier(bits);
}

s32 SunShadowTarget::GetNeededLayerCount() {
    const auto& shape = depthTarget.texture.shape;
    switch (shape.type) {
    case agl::DynamicTextureShape::Type_2dArray:
    case agl::DynamicTextureShape::Type_2dMultisampleArray:
    case agl::DynamicTextureShape::Type_Cube:
    case agl::DynamicTextureShape::Type_CubeArray:
        return shape.depth;
    }
    return 1;
}

void SunShadowTarget::Release() {
    FreeTexture(pDepthArray);
    pDepthArray = nullptr;
    FreeTexture(pVsmTarget);
    pVsmTarget = nullptr;
    ReleaseReduced();
}

void SunShadowTarget::ReleaseReduced() {
    if (NN_UTIL_HAS_ANY(flags, ShadowTargetFlag::Reduced)) GetReduced(*this).Release();
}

void AllocateSunShadowTarget(SunShadowTarget* pTarget, agl::JobHolder* pHolder, s32 cascadeCount, u32 levels) {
    SunShadowTarget& target = *pTarget;
    SunShadowQuality::FollowSizeSetting();
    target.layerCount = static_cast<u8>(cascadeCount);
    u32 layers = static_cast<u32>(cascadeCount);
    if (target.layersPerSlice != 0 && NN_UTIL_HAS_ANY(target.flags, ShadowTargetFlag::SliceByLayers)) {
        layers = target.layersPerSlice;
        levels = 2;
    }
    agl::DynamicTextureDesc desc;
    desc.pName = "shadow_map_depth";
    desc.format = target.keyVariant == 0 ? agl::TextureFormat::D32_Float : agl::TextureFormat::D16_Unorm;
    desc.type = layers != 1 || target.viewDescriptorSync != 0 ? agl::DynamicTextureShape::Type_2dArray
                                                              : agl::DynamicTextureShape::Type_2d;
    desc.width = static_cast<u32>(target.mapWidth);
    desc.height = static_cast<u32>(target.mapHeight);
    desc.depth = layers;
    desc.mipLevels = levels;

    const bool isTransient = (target.viewOverride & 1) == 0;
    FreeTexture(target.pDepthArray);
    target.pDepthArray = nullptr;
    agl::DrawHolder& holder = Draw(pHolder);
    agl::DynamicTexture* pTexture = &agl::record::AllocateTexture(holder, desc, engine::TexturePlace::SunShadow, isTransient);
    target.pDepthArray = pTexture;
    target.flags = (target.flags & ~ShadowTargetFlag::Dirty) | static_cast<ShadowTargetFlag>(target.viewOverride);

    SetTexture(target.depthTarget, *pTexture);
    target.depthView.ApplyTextureData(*pTexture);
    if (NN_UTIL_HAS_ANY(target.flags, ShadowTargetFlag::Reduced)) {
        agl::AllocateReducedShadow(&GetReduced(target), holder, pTexture, 1);
    }
}

void ShadowCascadeCallback::Invoke(ShadowCascadeArg* pArg) const {
    if (!engine::FunctionObject::Get(this).Calls(engine::addresses.pCascadeJobCall)) {
        engine::Invoke(this, pArg);
        return;
    }
    const auto& module = *static_cast<const SunShadowModule*>(pModule);
    if ((module.cascadeEnable >> (pArg->cascade & 31) & 1) == 0) return;
    const u32 worker = engine::WorkerIndex();
    const ShadowPassSlot& slot = module.pPassSlots[worker < module.passSlotCount ? worker : 0u];
    CallPassJobs(*slot.pView, *reinterpret_cast<agl::DrawHolder*>(pArg->pHolder), static_cast<u32>(pArg->cascade + 1));
}

s32 ShadowEntryObject::GetBoundKind() { return *engine::pShadowEntryKind; }

void WritePassSystemTextureTable(RmViewRecord* pView, u32 mode) { pView->WriteTextureTable(mode); }

namespace {

constexpr f32 kDebugLineWidth = 1.0f;
constexpr nn::util::Float4 kDebugRed = {1.0f, 0.0f, 0.0f, 1.0f};
constexpr nn::util::Float4 kDebugGreen = {0.0f, 1.0f, 0.0f, 1.0f};
constexpr nn::util::Float4 kDebugBlue = {0.0f, 0.0f, 1.0f, 1.0f};
constexpr nn::util::Float4 kDebugYellow = {1.0f, 1.0f, 0.0f, 1.0f};
constexpr nn::util::Float4 kDebugWhite = {1.0f, 1.0f, 1.0f, 1.0f};
constexpr nn::util::Float4 kDebugBlack = {0.0f, 0.0f, 0.0f, 1.0f};

/// The corners DrawShadowFrustumDebug unprojects: (-1, 1) (-1, -1) (1, -1) (1, 1) at z -1, then the same at z 0.99
constexpr nn::util::Float3 kFrustumDebugCorners[8] = {
    {-1.0f, 1.0f, -1.0f}, {-1.0f, -1.0f, -1.0f}, {1.0f, -1.0f, -1.0f}, {1.0f, 1.0f, -1.0f},
    {-1.0f, 1.0f, 0.99f}, {-1.0f, -1.0f, 0.99f}, {1.0f, -1.0f, 0.99f}, {1.0f, 1.0f, 0.99f},
};

/// The edges of a box by ShadowBox::GetCorners' corners, in the order the debug display draws them
constexpr u8 kBoxDebugEdges[12][2] = {{0, 1}, {4, 5}, {0, 4}, {1, 5}, {2, 3}, {6, 7},
                                      {2, 6}, {3, 7}, {0, 3}, {1, 2}, {4, 7}, {5, 6}};

/// The inverse of a view-projection; the product itself when it has none (the engine inverts it in place)
nn::util::MatrixRowMajor4x4f InverseProjView(const nn::util::MatrixRowMajor4x4f& projection, const nn::util::MatrixRowMajor4x3f& view) {
    const nn::util::MatrixRowMajor4x4f product = MultiplyProjView(projection, view);
    nn::util::MatrixRowMajor4x4f inverse = product;
    nn::util::MatrixInverse(&inverse, product);
    return inverse;
}

}  // namespace

void DrawShadowFrustumDebug(agl::DrawHolder& holder, const nn::util::MatrixRowMajor4x3f& frustumView,
                            const nn::util::MatrixRowMajor4x4f& frustumProjection, const nn::util::MatrixRowMajor4x3f& view,
                            const nn::util::MatrixRowMajor4x4f& projection, const nn::util::Float4& color) {
    agl::record::SetImmMatrices(holder, view, projection);
    const nn::util::MatrixRowMajor4x4f toWorld = InverseProjView(frustumProjection, frustumView);
    nn::util::Float3 corners[8];
    for (s32 k = 0; k < 8; k++) corners[k] = ProjectShadowPoint(toWorld, kFrustumDebugCorners[k]);
    for (s32 k = 0; k < 4; k++) {
        const s32 next = (k + 1) % 4;
        agl::record::DrawImmLine(kDebugLineWidth, holder, corners[k], corners[k + 4], color);
        agl::record::DrawImmLine(kDebugLineWidth, holder, corners[k], corners[next], kDebugGreen);
        agl::record::DrawImmLine(kDebugLineWidth, holder, corners[k + 4], corners[next + 4], color);
    }
}

void DrawShadowBodyDebug(const ShadowBody& body, agl::DrawHolder& holder, const nn::util::MatrixRowMajor4x3f& view,
                         const nn::util::MatrixRowMajor4x4f& projection, const nn::util::Float4& color) {
    agl::record::SetImmMatrices(holder, view, projection);
    for (s32 ring = 0; ring < 2; ring++) {
        const nn::util::Float3* pRing = &body.corners[ring * 4];
        for (s32 k = 0; k < 4; k++) agl::record::DrawImmLine(kDebugLineWidth, holder, pRing[k], pRing[(k + 1) % 4], color);
    }
    const ShadowBodyPolygonList& list = body.CurrentList();
    for (s32 i = 0; i < list.count; i++) {
        const ShadowBodyPolygon& polygon = *list.At(i);
        if (polygon.count == 0) continue;
        nn::util::Float3 from = polygon.At(polygon.count - 1);
        for (s32 v = 0; v < polygon.count; v++) {
            const nn::util::Float3& to = polygon.At(v);
            agl::record::DrawImmLine(kDebugLineWidth, holder, from, to, kDebugYellow);
            from = to;
        }
    }
}

void ShadowCascadeRecord::DrawDebug(agl::DrawHolder& holder, const ShadowCascadeFitState& /*fit*/,
                                    const nn::util::MatrixRowMajor4x3f& view, const nn::util::MatrixRowMajor4x4f& projection) const {
    if (debugShown == 0) return;
    agl::DrawState state;
    agl::record::Initialize(state);
    state.cullMode = static_cast<u8>(nn::gfx::Face::Back);
    state.flags &= ~1u;
    state.depthTest = 0;
    state.depthWrite = 1;
    agl::record::Apply(state, holder);

    if (!NN_UTIL_HAS_ANY(fitType, ShadowFitFlag::Lit)) DrawShadowFrustumDebug(holder, lightView, lightProj, view, projection, kDebugRed);
    DrawShadowFrustumDebug(holder, planesView, planesProj, view, projection, kDebugBlack);

    const ShadowBox& box = unionBox;
    if (box.min.x <= box.max.x && box.min.y <= box.max.y && box.min.z <= box.max.z) {
        nn::util::Float3 corners[8];
        box.GetCorners(corners);
        if (fitType == ShadowFitFlag::Lit) {
            nn::util::MatrixRowMajor4x3f toWorld{};
            nn::util::MatrixInverse(&toWorld, lightView);
            for (nn::util::Float3& corner : corners) corner = nn::util::VectorTransform(corner, toWorld);
        } else {
            const nn::util::MatrixRowMajor4x4f toWorld = InverseProjView(lightProj, lightView);
            for (nn::util::Float3& corner : corners) corner = ProjectShadowPoint(toWorld, corner);
        }
        for (const auto& edge : kBoxDebugEdges) {
            agl::record::DrawImmLine(kDebugLineWidth, holder, corners[edge[0]], corners[edge[1]], kDebugWhite);
        }
    }

    DrawShadowBodyDebug(body, holder, view, projection, kDebugBlue);
}

namespace {

/// The cascades the debug display is asked to show
void DrawDebug(SunShadow& shadow, agl::JobHolder* pHolder, const RmViewRecord& view) {
    const u32 shown = shadow.debugCascades;
    if (shown == 0 || shadow.cascadeCount <= 0) return;
    const agl::ViewCamera& camera = *view.pCameras;
    const void* pCamera = &camera;
    const void* pProjection = &camera.frustum.projection;
    for (u32 k = 0; k != static_cast<u32>(shadow.cascadeCount); k++) {
        ShadowCascadeRecord& record = shadow.pRecords[k < shadow.recordCount ? k : 0u];
        const u32 bits = shadow.debugCascades;
        record.debugShown = static_cast<u8>((bits >> (k & 31)) & 1u);
        if (((bits >> (k & 31)) & 1u) != 0) {
            record.DrawDebug(reinterpret_cast<agl::DrawHolder&>(*pHolder), shadow.fitState, camera.viewMatrix, camera.frustum.projection);
        }
        if (((shadow.debugCascades >> ((k + shadow.recordCount) & 31)) & 1u) != 0) {
            DrawShadowTargetDebug(&shadow.target, reinterpret_cast<agl::DrawHolder&>(*pHolder), k, &record.texMatrix, pCamera, pProjection);
        }
    }
}

/// The frame's textures of a shadow given back
void EndFrame(SunShadowTarget& target) {
    target.Release();
    ReleaseBlocks(target);
}

}  // namespace

void SunShadowModule::EndView(agl::JobHolder* pHolder, const RmViewRecord& view, bool releasesAll) {
    const u32 slot = view.viewSlot;
    const bool isOn = pParam->createDepthShadow == 1 && pParam->depthShadow == 1 && (pParam->maskedLightShadowOnly & 1) == 0;
    if (isOn && ((viewEnable >> (slot & 31)) & 1u) != 0) {
        SunShadow& shadow = pShadows[slot < shadowCount ? slot : 0u];
        DrawDebug(shadow, pHolder, view);
        if (releasesAll) {
            EndFrame(shadow.target);
        } else {
            shadow.target.DrawReduced(Draw(pHolder));
            shadow.target.Release();
        }
    }
    const s32 entryCount = static_cast<s32>(shadowEntryCount);
    for (s32 i = 0; i < entryCount; i++) {
        const ShadowEntry& entry = pShadowEntries[i];
        if (entry.pObject == nullptr || static_cast<s32>(entry.pObject->viewMask & (1u << (slot & 31))) <= 0) continue;
        SunShadow& shadow = entry.pShadows[slot < entry.shadowCount ? slot : 0u];
        DrawDebug(shadow, pHolder, view);
        EndFrame(shadow.target);
    }
}

}  // namespace gsys
