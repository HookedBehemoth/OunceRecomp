// The libs side of a view's start: gsys::RenderPipeline::BeginView with SetupCullView and SunShadowModule::BeginView
// (arena.h). The calls that have their own tests check and replay the log.
#include "port/tests/arena.h"

#include "gsys/gsys_RenderPipeline.h"

using namespace arena;

namespace {

constexpr uint64_t kHead = kData + 0x10;   // the default block, camera, projection

struct Listener final : gsys::RenderPipelineListener {
    void OnViewEvent(u32 event, gsys::RenderPipeline& pipeline, gsys::RmViewRecord& view) override {
        next(8, {u(this), event, u(&pipeline), u(&view)});
    }
};

}  // namespace

namespace gsys {
void RmViewRecord::BeginFrame(bool draw, s32 copy) { next(1, {u(this), draw, static_cast<uint64_t>(copy)}); }
void UpdateMainCameraViews(RmViewRecord& element, bool cullWithMainCamera, agl::ViewFrustumCluster& cluster, const u64*) {
    next(2, {u(&element), cullWithMainCamera});
    if (u(&cluster) != u(&element) + 0x3160) fail("cluster");
}
void BuildGridOccluder(const agl::DepthBufferEx& depthBuffer, GridOccluder& o, const OccluderTimer*) { next(5, {u(&depthBuffer), u(&o)}); }
void CalcMiddleFrustum(sead::Frustum& out, const sead::Frustum& a, const sead::Frustum& b) {
    next(7, {u(&out), u(&a), u(&b)});
    out.nearZ = 3.5f;
}
const agl::ShaderStorageBlock* GetDefaultEnvObjectBlock() { return at<const agl::ShaderStorageBlock*>(kHead); }
const sead::Camera& GetDefaultCamera() { return *at<const sead::Camera*>(kHead + 8); }
sead::Projection& GetDefaultProjection() { return *at<sead::Projection*>(kHead + 16); }
void RenderPipelineListener::NotifyViewJob(u32, RenderPipeline&, RmViewRecord&, u32) {}
void RenderPipelineListener::NotifyFrameJob(u32, RenderPipeline&, s32) {}
u32 GetMemoryPoolFlags(const agl::detail::MemoryPool& pool) { return at<u32>(u(&pool) + 0x108); }
void FlushMappedRange(const agl::detail::MemoryPool& pool, u64 offset, u64 size) { next(kTagFlush, {u(&pool), offset, size}); }
u32 GetGraphicsDepthMode() { return 0; }
const u64* GetCameraViewUserData() { return nullptr; }
}  // namespace gsys

namespace agl {
void DepthBufferEx::ReadDepthGrid() { next(3, {u(this), flags08}); }
void DepthBufferEx::SetCamera(f32 scale, const sead::Frustum& frustum) { next(4, {u(this), u(&frustum), fb(scale)}); }
void DepthBufferEx::BeginFrame(const nn::util::MatrixRowMajor4x3f& view, const nn::util::MatrixRowMajor4x4f& projection) {
    next(6, {u(this), u(&view), u(&projection)});
}
}  // namespace agl

int main(int argc, char** argv) {
    static const Listener listener;
    return run(argc, argv, [](const Case& k) {
        auto& pipeline = at<gsys::RenderPipeline>(k.a[0]);
        if (pipeline.pListener != nullptr) put_vtable(u(pipeline.pListener), &listener);
        for (u32 i = 0; i < pipeline.pPassConfig->entryCount; ++i) {
            for (auto& data : pipeline.pPassConfig->pEntries[i].depthBuffer.occlusionData) block(&data);
        }
        pipeline.BeginView(static_cast<s32>(k.a[1]));
        // (the inverse view's and the projection's computed distances: the engine's fused forms can give a 0 the other sign)
        for (u32 slot = 0; slot < 32; slot++) {
            const auto& out = pipeline.envObjects.views.get(slot);
            floats(out.view.inverseView), floats(out.nearZ), floats(out.farZ);
        }
    });
}
