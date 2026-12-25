// The calc's jobs: what each thread runs of a frame's start, its views and its culls

#include "gsys/gsys_RenderPipeline.h"
#include "gsys/gsys_VfxDraw.h"
#include "nn/os/os_Atomic.h"
#include "nn/os/os_Thread.h"
#include "nn/util/util_Hash.h"

namespace gsys {

namespace {

/// Sets the bit; true when it was not set
template <typename T>
bool Claim(T& bits, T bit) {
    return (nn::os::AtomicRef<T>(bits).fetch_or(bit) & bit) == T{};
}

void SetBit(u32& bits, u32 bit) {
    nn::os::AtomicRef<u32>(bits).fetch_or(bit);
}

bool HasBit(u32& bits, u32 bit) {
    return (nn::os::AtomicRef<u32>(bits).load() & bit) != 0;
}

u32 GetBit(s32 pipeline) {
    return 1u << (pipeline & 31);
}

}  // namespace

bool RenderPipeline::BeginClaimedViews() {
    s32 claim = nn::os::AtomicRef<s32>(viewClaims).fetch_add(1);
    const s32 count = viewCount;
    if (claim == 0 && count == 0) return true;
    if (claim >= count) return false;
    s32 done = 0;
    for (; claim < count; claim = nn::os::AtomicRef<s32>(viewClaims).fetch_add(1)) {
        BeginView(claim);
        ++done;
    }
    if (nn::os::AtomicRef<s32>(viewsDone).fetch_add(done) != count - done) return false;
    nn::os::AtomicRef<PipelineFlag3b1c>(flags3b1c).fetch_or(PipelineFlag3b1c::ViewsBegan);
    return true;
}

bool RenderPipeline::RunViewStarts() {
    s32 claim = nn::os::AtomicRef<s32>(viewStartClaims).fetch_add(1);
    if (claim >= ViewStart_Count) return false;
    s32 done = 0;
    for (; claim < ViewStart_Count; claim = nn::os::AtomicRef<s32>(viewStartClaims).fetch_add(1)) {
        if (claim == ViewStart_Views) BeginViews();
        if (claim == ViewStart_Changes) CheckSceneChanges();
        ++done;
    }
    if (nn::os::AtomicRef<s32>(viewStartsDone).fetch_add(done) != ViewStart_Count - done) return false;
    nn::os::AtomicRef<PipelineFlag3b1c>(flags3b1c).fetch_or(PipelineFlag3b1c::ViewsStarted);
    return true;
}

void RenderPipeline::CheckSceneChanges() {
    bool hasChanged = settingsChanged != 0;
    for (s32 i = 0; i < workItemCount; ++i) {
        const u32 changeCount = ppWorkItems[i]->changeCount;
        if (changeCount == workItemChanges[i]) continue;
        workItemChanges[i] = changeCount;
        hasChanged = true;
    }
    if (hasChanged) {
        ++sceneChangeCount;
        const struct {
            const RenderPipeline* pPipeline;
            u64 count;
        } key = {this, sceneChangeCount};
        sceneChangeHash = nn::util::CalculateCrc32(&key, sizeof(key));
    }
    settingsChanged = 0;
}

void RenderPipelineManager::RunCalcJobs(f32 frameStep, nn::os::TlsSlot coreSlot) {
    const s32 count = pipelineCount;
    const u32 allPipelines = ~(0xffffffffu << (count & 31));
    for (s32 i = 0; i < count; ++i) {
        RenderViewUpdateArg arg;
        arg.coreIndex = GetCoreIndex(coreSlot);
        ppPipelines[i]->RunFrameJobs(frameStep, arg);
        if (arg.unk08 == 1) SetBit(resolutionDone, GetBit(i));
    }
    nn::os::YieldThread();
    for (s32 i = 0; i < pipelineCount; ++i) {
        const u32 bit = GetBit(i);
        if (!HasBit(resolutionDone, bit) || !Claim(frameStarted, bit)) continue;
        ppPipelines[i]->BeginFrame();
        SetBit(frameDone, bit);
    }
    nn::os::YieldThread();

    // the views, until every pipeline's groups are sorted (or being so)
    for (;;) {
        for (s32 i = 0; i < pipelineCount; ++i) {
            if (!HasBit(frameDone, GetBit(i))) continue;
            GetCoreIndex(coreSlot);   // (read and not used)
            if (ppPipelines[i]->BeginClaimedViews()) SetBit(viewsDone, GetBit(i));
        }
        nn::os::YieldThread();
        for (s32 i = 0; i < pipelineCount; ++i) {
            if (!HasBit(viewsDone, GetBit(i))) continue;
            GetCoreIndex(coreSlot);   // (read and not used)
            if (ppPipelines[i]->RunViewStarts()) SetBit(viewsBegun, GetBit(i));
        }
        nn::os::YieldThread();
        for (s32 i = 0; i < pipelineCount; ++i) {
            const u32 bit = GetBit(i);
            if (!HasBit(viewsBegun, bit)) continue;
            if (Claim(biasStarted, bit)) {
                ppPipelines[i]->UpdateViewBiases();
                SetBit(biasDone, bit);
            }
            if (Claim(groupSortStarted, bit)) {
                ppPipelines[i]->SortGroups();
                SetBit(groupSortDone, bit);
            }
        }
        nn::os::YieldThread();
        if (biasStarted == allPipelines && groupSortStarted == allPipelines) break;
        WaitForCalc();
    }

    if (Claim(singleSteps, PipelineSingleStep::Groups)) {
        if (VfxManager* pEffects = GetPipelineVfxManager()) pEffects->Calc();
        for (s32 i = 0; i < pipelineCount; ++i) {
            RenderViewUpdateArg arg;
            arg.coreIndex = GetCoreIndex(coreSlot);
            ppPipelines[i]->CullGroups(arg);
        }
    }
    if (biasDone == allPipelines && Claim(singleSteps, PipelineSingleStep::Object58)) {
        dynamicResolution.Update(pipelineCount, ppPipelines);
    }

    // the groups, until every pipeline has its visible heads listed
    for (;;) {
        const u32 sorted = groupSortDone;
        for (s32 i = 0; i < pipelineCount; ++i) {
            if ((sorted & GetBit(i)) == 0) continue;
            GetCoreIndex(coreSlot);   // (read and not used)
            if (ppPipelines[i]->ListVisibleHeads()) SetBit(visibleHeadsDone, GetBit(i));
        }
        nn::os::YieldThread();
        if (sorted == allPipelines) break;
        WaitForCalc();
    }
    // the culls
    for (;;) {
        const u32 listed = visibleHeadsDone;
        for (s32 i = 0; i < pipelineCount; ++i) {
            RenderPipeline& pipeline = *ppPipelines[i];
            if ((listed & GetBit(i)) != 0) pipeline.CullVisibleHeads(static_cast<s32>(GetCoreIndex(coreSlot)));
            pipeline.CullSingleGroups(static_cast<s32>(GetCoreIndex(coreSlot)));
        }
        nn::os::YieldThread();
        if (listed == allPipelines) return;
        WaitForCalc();
    }
}

}  // namespace gsys
