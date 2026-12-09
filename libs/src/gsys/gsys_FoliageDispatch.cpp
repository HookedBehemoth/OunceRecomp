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
        if ((m_Context.flags & FoliageCullFlag::ComputeMode) == 0) return;
        nn::gfx::CommandBuffer(m_Holder.GetCommands()).SetRecordingMode(mode);
        m_Holder.recordingMode = static_cast<u8>(mode);
    }

    agl::DrawHolder& m_Holder;
    const FoliageCullContext& m_Context;
};

}  // namespace

template <typename F>
void FoliageSystem::ForEachContext(F dispatch) {
    constexpr u8 kState = Flag30_NoShaderTable | Flag30_Running;
    if ((flags30 & kState) != Flag30_Running) return;
    nn::os::LockMutex(&contextMutex);
    for (FoliageCullContext* pContext : contexts) dispatch(*pContext);
    nn::os::UnlockMutex(&contextMutex);
}

void FoliageCullContext::CheckObjects() const {
    constexpr usize kVirtual_Dispatch = 0x60 / 8;
    constexpr u32 kUsed = 3;
    const void* pNothing = hr_pFoliageObjectDispatch;
    for (u32 i = 0; i < objectCount; ++i) {
        const FoliageCtxObject& object = *ppObjects[i];
        if ((object.flags & kUsed) != kUsed || engine::GetVirtual(&object, kVirtual_Dispatch) == pNothing) continue;
        engine::fatal("gsys: a foliage object with a dispatch of its own, which libs does not have");   // DEVIATION(foliage-object-dispatch)
    }
}

void FoliageCullContext::DispatchCulling(agl::DrawHolder& holder, RmViewRecord& view) {
    CheckObjects();
    const bool hasGridsLater = (flags & FoliageCullFlag::GridInVegetationPass) != 0;
    const RecordingMode mode(holder, *this);
    if ((flags & FoliageCullFlag::UnifiedDrawList) != 0) {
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
        if ((context.flags & FoliageCullFlag::GridInVegetationPass) != 0) context.DispatchGridDrawLists(holder);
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
