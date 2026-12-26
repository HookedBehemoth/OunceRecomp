// A view's start in the frame
#include "agl/agl_CubeMap.h"
#include "agl/agl_OcclusionDepth.h"
#include "agl/agl_ViewFrustumCluster.h"
#include "gsys/gsys_RenderPipeline.h"
#include "gsys/gsys_Smaa.h"
#include "nn/util/util_Matrix.h"

namespace gsys {

namespace {

constexpr u32 kDepthCameraCount = 3;   // the cameras that have the view's occluder and depth grid

/// The camera matrix a view is drawn with
const nn::util::MatrixRowMajor4x3f& GetViewMatrix(const agl::lyr::Layer& holder) {
    if (const agl::lyr::LayerAttachment* pAttachment = holder.GetUsedAttachment()) return pAttachment->view;
    return (holder.pCamera != nullptr ? *holder.pCamera : GetDefaultCamera()).getViewMatrix();
}

const nn::util::MatrixRowMajor4x4f& GetProjectionMatrix(const agl::lyr::Layer& holder) {
    const agl::lyr::LayerAttachment* pAttachment = holder.GetUsedAttachment();
    sead::ProjectionRoot& projection = pAttachment != nullptr          ? *pAttachment->pProjection
                                   : holder.pProjection != nullptr ? *holder.pProjection
                                                                   : GetDefaultProjection();
    return projection.GetProjectionMatrix();
}

void SetEnvObjectBlocks(RmViewRecord& view, const agl::ShaderStorageBlock* pBlock, agl::ShaderStorageBlock* pBounds) {
    view.pBlocks538[0] = pBlock;
    view.smallBlock.pBoundingData = pBounds;
}

}  // namespace

void RenderPipeline::SetViewEnvObjectBlocks(RmViewRecord& view) {
    const bool hasBlocks = NN_UTIL_HAS_ANY(flags3b16, PipelineFlag3b16::EnvObjectBlocks) && pEnvObjectBlock != nullptr;
    const agl::ShaderStorageBlock* pBlock = hasBlocks ? pEnvObjectBlock : GetDefaultEnvObjectBlock();
    agl::ShaderStorageBlock* pBounds = hasBlocks ? pEnvObjectDataBlock : nullptr;
    SetEnvObjectBlocks(view, pBlock, pBounds);
    if (view.viewSlot != 0 || pProbes == nullptr) return;
    pProbes->pEnvObjectBlock = pBlock;
    for (u32 i = 0; i < pProbes->clusterCount; ++i) pProbes->pClusters[i].pBoundingData = pBounds;
}

void RenderPipeline::BeginViewDepth(RmViewRecord& view) {
    const bool hasDepthGrid = NN_UTIL_HAS_ANY(flags3b16, PipelineFlag3b16::ViewTests);
    for (u32 i = 0; i < kDepthCameraCount; ++i) {
        agl::ViewCamera& camera = view.GetCamera(i);
        camera.pOccluder = hasDepthGrid ? &view.occluder : nullptr;
        camera.pDepthGrid = hasDepthGrid ? &view.depthGrid : nullptr;
        if (hasDepthGrid) camera.viewFlags = camera.viewFlags | agl::ViewCameraViewFlag::HasDepthGrid;
    }

    agl::DepthBufferEx& depthBuffer = pPassConfig->GetEntry(view.viewSlot).depthBuffer;
    const bool isCut = NN_UTIL_HAS_ANY(flags3b24, PipelineFlag3b24::NoDepthGrid);
    depthBuffer.flags08 = depthBuffer.flags08 & ~agl::DepthBufferExFlag::ReadDepthGrid;
    if (NN_UTIL_HAS_ANY(flags3b16, PipelineFlag3b16::Occluder) && !isCut) depthBuffer.flags08 = depthBuffer.flags08 | agl::DepthBufferExFlag::ReadDepthGrid;
    depthBuffer.ReadDepthGrid();
    depthBuffer.SetCamera(1.0f, view.pCameras[0].frustum);
    BuildGridOccluder(depthBuffer, pViews[view.viewSlot < static_cast<u32>(viewCount) ? view.viewSlot : 0].occluder);
    view.flags54dc &= static_cast<u16>(~RmViewRecord::Flag54dc_Unk8);
    depthBuffer.flags0c = depthBuffer.flags0c & ~agl::DepthBufferExSetting::NoDepthGrid;
    if (isCut) depthBuffer.flags0c = depthBuffer.flags0c | agl::DepthBufferExSetting::NoDepthGrid;

    depthBuffer.BeginFrame(GetViewMatrix(*view.pCameraHolder), GetProjectionMatrix(*view.pCameraHolder));
    StageDepthGrid(view.occluder, view.depthGrid);
    depthBuffer.WriteDepthGrid(view.depthGrid);
}

void RenderPipeline::SetEnvObjectView(const RmViewRecord& view) {
    EnvObjectSet::ViewSlot& out = envObjects.views.get(view.viewSlot);
    const nn::util::MatrixRowMajor4x4f& projection = GetProjectionMatrix(*view.pCameraHolder);
    out.view.view = GetViewMatrix(*view.pCameraHolder);
    nn::util::MatrixInverse(&out.view.inverseView, out.view.view);
    out.view.projection = projection;
    // the projection's near and far distance
    const f32 ratio = (1.0f - projection.m[2][2]) / (projection.m[2][2] + 1.0f);
    const f32 scale = projection.m[2][3] * 0.5f * (ratio + 1.0f);
    out.nearZ = -scale / ratio;
    out.farZ = scale;
    out.unkA8 = 0;
}

void RenderPipeline::SetViewQueues(RmViewRecord& view) {
    view.flags54dc &= static_cast<u16>(~RmViewRecord::Flag54dc_Queue5);
    if (NN_UTIL_HAS_ANY(flags3b16, PipelineFlag3b16::Queue5)) view.flags54dc |= RmViewRecord::Flag54dc_Queue5;
    const u32 index = SetupCullView(view);
    const bool hasKeyBit45 = NN_UTIL_HAS_ANY(flags3b16, PipelineFlag3b16::KeyBit45) && (pOptions->samplesPassedQuery & 1) != 0;

    ModelView& modelView = pQueueSets[index < queueSetCount ? index : 0];
    view.pQueues = modelView.queues;
    view.queueSet = static_cast<s8>(index);
    for (RenderQueue& queue : modelView.queues) {
        queue.itemBit = view.viewSlot;
        queue.flags = queue.flags & ~RenderQueueFlag::KeyBit45;
    }
    RenderQueue& queue = view.pQueues[(view.flags54dc & RmViewRecord::Flag54dc_Queue5) != 0 ? 5 : 0];
    if (hasKeyBit45) queue.flags = queue.flags | RenderQueueFlag::KeyBit45;
}

void RenderPipeline::BeginView(s32 index) {
    RmViewRecord& view = pViews[static_cast<u32>(index) < static_cast<u32>(viewCount) ? index : 0];
    const u32 slot = view.viewSlot;
    const ViewTurn& turn = pViewTurns[static_cast<s32>(slot) < viewTurnCount ? slot : 0];
    const bool isDrawn = turn.state != ViewTurn::State_Skipped && NN_UTIL_HAS_ANY(flags3b18, PipelineFlag3b18::TwoCopies);
    view.BeginFrame(isDrawn, blockCopy);

    const bool isInUse = (view.flags54dc & RmViewRecord::Flag54dc_Phases) != 0;
    envObjects.viewMask &= ~(1u << (slot & 31u));
    if (!isInUse) return;
    envObjects.viewMask |= 1u << (slot & 31u);

    SetViewEnvObjectBlocks(view);
    UpdateMainCameraViews(view, NN_UTIL_HAS_ANY(flags3b24, PipelineFlag3b24::CullWithMainCamera));
    view.viewMask = cameraFlagMask;
    BeginViewDepth(view);
    SetEnvObjectView(view);
    SetViewQueues(view);
    if (pListener != nullptr) pListener->OnViewEvent(RenderPipelineListener::Event_ViewBegin, *this, view);
    shadowModule.BeginView(view, pPassConfig->GetEntry(slot).targetBuffer.GetPhysicalArea());
}

void RenderPipelineDeferred::CalcRenderSize(nn::util::Float2* pSize, nn::util::Float2* pTargetScale, u32 viewSlot, const agl::RenderBuffer& target,
                                            const agl::Viewport& viewport, bool isLeast, const FrameOverride* pOverride) {
    constexpr f32 kLeast = 8.0f, kLargest = 32768.0f;
    const agl::ViewportBounds& bounds = viewport.bounds;
    nn::util::Float2 shown = {bounds.x1 - bounds.x0, bounds.y1 - bounds.y0};
    if (bounds.mode == sead::DeviceRotation::kRot90 || bounds.mode == sead::DeviceRotation::kRot270) shown = {shown.y, shown.x};
    const RenderPassConfigEntry& entry = pPassConfig->GetEntry(viewSlot);
    nn::util::Float2 scale = {entry.renderScale[0], entry.renderScale[1]};
    if (pOverride != nullptr && NN_UTIL_HAS_ANY(pOverride->flags, FrameOverrideFlag::On)) {
        const f32 factor = pOverride->GetEntry().renderScale;
        scale = {scale.x * factor, scale.y * factor};
    }
    const f32(&area)[4] = target.GetPhysicalArea();
    const nn::util::Float2 full = {(area[2] - area[0]) * shown.x / target.GetVirtualWidth(), (area[3] - area[1]) * shown.y / target.GetVirtualHeight()};

    SmaaRenderer& renderer = *reinterpret_cast<SmaaLayer&>(GetPipelineOfDeferred(*this).ndsrLayer).pRenderer;
    if (pDeferredOptions->ndsr == 1 && renderer.isEnabled == 1 && (renderer.viewMask & 1u << (viewSlot & 31)) != 0) {
        const f32 used = isLeast ? 0.0f : scale.x < scale.y ? scale.x : scale.y;
        const SmaaSize size = renderer.UpdateScale({static_cast<s32>(full.x), static_cast<s32>(full.y)}, static_cast<u32>(kLeast), used, used);
        *pSize = {static_cast<f32>(size.width), static_cast<f32>(size.height)};
    } else if (isLeast) {
        *pSize = {kLeast, kLeast};
    } else {
        const auto unit = static_cast<f32>(entry.renderSizeUnit);
        const auto calc = [&](f32 size) { return nn::util::math::floor(nn::util::Clamp(size, kLeast, kLargest) / unit) * unit; };
        *pSize = {calc(full.x * scale.x), calc(full.y * scale.y)};
    }
    *pTargetScale = {full.x / pSize->x, full.y / pSize->y};
}

}  // namespace gsys
