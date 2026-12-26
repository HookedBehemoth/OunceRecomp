// The foliage's compute work of a frame: every culling context in turn
#include "engine/engine_Calls.h"
#include "gsys/gsys_Foliage.h"
#include "nn/gfx/gfx_CommandBuffer.h"
#include "nn/os/os_Mutex.h"

namespace gsys {

namespace {

constexpr u32 kMode_Graphics = 0;
constexpr u32 kMode_Compute = 1;

/// A context with the flag records its dispatches in compute mode
class RecordingMode {
public:
    RecordingMode(agl::DrawHolder& holder, const FoliageCullContext& context) : m_Holder(holder), m_Context(context) { Set(kMode_Compute); }
    ~RecordingMode() { Set(kMode_Graphics); }

private:
    void Set(u32 mode) {
        if (!NN_UTIL_HAS_ANY(m_Context.flags, FoliageCullFlag::ComputeMode)) return;
        nn::gfx::CommandBuffer(m_Holder.GetCommands()).SetRecordingMode(mode);
        m_Holder.recordingMode = static_cast<u8>(mode);
    }

    agl::DrawHolder& m_Holder;
    const FoliageCullContext& m_Context;
};

}  // namespace

template <typename F>
void FoliageSystem::ForEachContext(F dispatch) {
    constexpr FoliageSystemFlag30 kState = FoliageSystemFlag30::NoShaderTable | FoliageSystemFlag30::Running;
    if ((flags30 & kState) != FoliageSystemFlag30::Running) return;
    nn::os::LockMutex(&contextMutex);
    for (FoliageCullContext* pContext : contexts) dispatch(*pContext);
    nn::os::UnlockMutex(&contextMutex);
}

void FoliageCullContext::CheckObjects() const {
    constexpr u32 kUsed = 3;
    for (u32 i = 0; i < objectCount; ++i) {
        const FoliageCtxObject& object = *ppObjects[i];
        if ((object.flags & kUsed) != kUsed || object.HasNoDispatch()) continue;
        engine::Fatal("gsys: a foliage object with a dispatch of its own, which libs does not have");   // DEVIATION(foliage-object-dispatch)
    }
}

void FoliageCullContext::DispatchCulling(agl::DrawHolder& holder, RmViewRecord& view) {
    CheckObjects();
    const bool hasGridsLater = NN_UTIL_HAS_ANY(flags, FoliageCullFlag::GridInVegetationPass);
    const RecordingMode mode(holder, *this);
    if (NN_UTIL_HAS_ANY(flags, FoliageCullFlag::UnifiedDrawList)) {
        DispatchUnifiedDrawList(holder, !hasGridsLater);
    } else {
        DispatchDrawLists(holder);
        if (!hasGridsLater) DispatchGridDrawLists(holder);
    }
    DispatchImpostorMeshes(holder, view, 0);
}

void FoliageSystem::DispatchCulling(agl::DrawHolder& holder, RmViewRecord& view) {
    ForEachContext([&](FoliageCullContext& context) { context.DispatchCulling(holder, view); });
}

void FoliageSystem::DispatchMeshPlacement(agl::DrawHolder& holder, RmViewRecord& view) {
    ForEachContext([&](FoliageCullContext& context) {
        const RecordingMode mode(holder, context);
        if (NN_UTIL_HAS_ANY(context.flags, FoliageCullFlag::GridInVegetationPass))
            context.DispatchGridDrawLists(holder);
        context.DispatchMeshPlacement(holder, view);
    });
}

void FoliageSystem::DispatchShadowImpostors(agl::DrawHolder& holder, RmViewRecord& view) {
    ForEachContext([&](FoliageCullContext& context) {
        const RecordingMode mode(holder, context);
        context.DispatchImpostorMeshes(holder, view, 1);
    });
}

}  // namespace gsys
