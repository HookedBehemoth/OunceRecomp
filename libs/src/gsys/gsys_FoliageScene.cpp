#include <bit>
#include <limits>

#include "engine/engine_Calls.h"
#include "gsys/gsys_Foliage.h"
#include "gsys/gsys_FrameTimer.h"
#include "gsys/gsys_ModelViews.h"
#include "nn/os/os_Atomic.h"
#include "nn/os/os_Mutex.h"
#include "nn/util/util_Math.h"
#include "nn/util/util_Memory.h"
#include "nn/util/util_MinMax.h"
#include "ounce/ounce_WorldFreeze.h"

namespace gsys {
namespace {

constexpr u32 kMaxTaskRecords = 0x400;
constexpr u32 kMaxCutRecords = 0x80;
constexpr s32 kMaxFramesWithoutCut = 0x100;

constexpr s32 kTaskCountMember = 0;
constexpr s32 kTaskRecordMember = 6;

// What a query sweeps over, from the cut's middle
struct GrassCutSweep {
    nn::util::Float3 start;
    nn::util::Float3 end;
    f32 radius;
    bool isSwept;
};

GrassCutSweep CalcSweep(const FoliageGrassCutQuery& query) {
    constexpr f32 kShortSweep = 0.35f;
    constexpr f32 kLongSweep = 0.75f;
    const nn::util::Float3& position = query.position;
    const bool isShort = NN_UTIL_HAS_ANY(query.flags, FoliageGrassCutQueryFlag::Swept);
    const bool byRadius = isShort && NN_UTIL_HAS_ANY(query.flags, FoliageGrassCutQueryFlag::SweptByRadius);

    GrassCutSweep sweep{position, position, query.radius, false};
    if (!NN_UTIL_HAS_ANY(query.flags, FoliageGrassCutQueryFlag::Swept | FoliageGrassCutQueryFlag::SweptByRadius))
        return sweep;
    const nn::util::Float3& vector = byRadius ? query.radiusSweep : query.sweep;
    if (std::bit_cast<u32>(vector.x) == std::bit_cast<u32>(std::numeric_limits<f32>::quiet_NaN())) return sweep;

    f32 scale = isShort ? kShortSweep : kLongSweep;
    if (byRadius) {
        scale = query.radius;
        sweep.radius = kShortSweep;
    }
    const nn::util::Float3 half = {vector.x * scale, vector.y * scale, vector.z * scale};
    sweep.start = {position.x - half.x, position.y - half.y, position.z - half.z};
    sweep.end = {position.x + half.x, position.y + half.y, position.z + half.z};
    sweep.isSwept = true;
    return sweep;
}

f32 Length(const nn::util::Float3& v) {
    return nn::util::math::sqrt(nn::util::math::fma(v.z, v.z, nn::util::math::fma(v.x, v.x, v.y * v.y)));
}

// Makes the vector a unit one; its length (both zero for almost no length)
f32 Normalize(nn::util::Float3* pVector) {
    f32 length = Length(*pVector);
    if (length <= 9.094947e-14f) {
        *pVector = {0.0f, 0.0f, 0.0f};
        return 0.0f;
    }
    f32 result = length;
    if (length == std::numeric_limits<f32>::infinity()) {
        // (too long for the squares: scaled down first)
        constexpr f32 kRescale = 3.1298223e-20f;
        constexpr f32 kRestore = 3.1950695e+19f;
        *pVector = {pVector->x * kRescale, pVector->y * kRescale, pVector->z * kRescale};
        length = Length(*pVector);
        result = length * kRestore;
    }
    const f32 inverse = 1.0f / length;
    *pVector = {inverse * pVector->x, inverse * pVector->y, inverse * pVector->z};
    return result;
}

template <typename T>
void WriteMember(const agl::ShaderStorageBlock& block, s32 member, const T& value) {
    nn::util::CopyMemory(block.GetMemberAddress(member), &value, sizeof(value));
}

// The records the GPU wrote: the units the game placed are told, the game's thread hears of the cuts
void TakeCuts(FoliageScene& scene) {
    scene.grassCut.SwapBuffer();
    u32 count;
    nn::util::CopyMemory(&count, scene.grassCut.GetCurrentBlock().GetMemberAddress(FoliageGrassCutMember::RecordCount),
                         sizeof(count));
    if (count == 0) return;

    WriteMember(scene.grassCut.GetCurrentBlock(), FoliageGrassCutMember::RecordCount, u32{0});
    for (u32 i = 0; i < nn::util::Min(count, kMaxCutRecords); i++) {
        const agl::ShaderStorageBlock& block = scene.grassCut.GetCurrentBlock();
        const auto* pRecords =
            reinterpret_cast<const FoliageCutRecord*>(block.GetMemberAddress(FoliageGrassCutMember::Records));
        block.AskCpuRead(sizeof(FoliageCutRecord));
        const FoliageCutRecord& cut = pRecords[i];
        if (NN_UTIL_HAS_ANY(cut.flags, FoliageCutRecordFlag::Task)) {
            const u32 kind = NN_UTIL_HAS_ANY(cut.flags, FoliageCutRecordFlag::LowTree) ? 0u : 1u;
            if (!scene.tasks[kind].NotifyCut(cut)) continue;
        }
        if (scene.pCutReceiver == nullptr) continue;
        FoliageCutRecord* pMessage = scene.pCutReceiver->cuts.Allocate();
        if (pMessage == nullptr) continue;
        *pMessage = cut;
        scene.pCutReceiver->cuts.ring.Push(pMessage);
    }
}

void WriteGrassCut(const StorageBlockList& grassCut, const FoliageGrassCutQuery& query) {
    constexpr u32 kFlag_Swept = 1u << 0;
    constexpr u32 kFlag_Unk1 = 1u << 1;
    const GrassCutSweep sweep = CalcSweep(query);
    nn::util::Float3 direction = {sweep.end.x - sweep.start.x, sweep.end.y - sweep.start.y, sweep.end.z - sweep.start.z};
    const f32 length = Normalize(&direction);
    const u32 flags = (sweep.isSwept ? kFlag_Swept : 0u) |
                      (NN_UTIL_HAS_ANY(query.flags, FoliageGrassCutQueryFlag::Unk2) ? kFlag_Unk1 : 0u);

    const agl::ShaderStorageBlock& block = grassCut.GetCurrentBlock();
    WriteMember(block, FoliageGrassCutMember::Start, sweep.start);
    WriteMember(block, FoliageGrassCutMember::Radius, sweep.radius);
    WriteMember(block, FoliageGrassCutMember::Direction, direction);
    WriteMember(block, FoliageGrassCutMember::Length, length);
    WriteMember(block, FoliageGrassCutMember::Unk5, query.unk10);
    WriteMember(block, FoliageGrassCutMember::Flags, flags);
}

// The oldest cut the game asked for goes to the GPU
void PostGrassCut(FoliageScene& scene) {
    FoliageGrassCutQuery* pQuery = scene.grassCutQueries.ring.TakeOldest();
    if (pQuery == nullptr) {
        if (scene.grassCutOff < kMaxFramesWithoutCut) scene.grassCutOff++;
        return;
    }
    WriteGrassCut(scene.grassCut, *pQuery);
    scene.grassCutQueries.Free(pQuery);
    scene.grassCutOff = 0;
}

void ReadCounters(FoliageCounterList& list) {
    list.blocks.SwapBuffer();
    list.ReadBack();
}

}  // namespace

void FoliageTask::NotifyCut() {
    flags = flags | FoliageTaskFlag::Cut;
    if (pOwner != nullptr) NotifyOwner(pOwner);
}

bool FoliageTaskList::NotifyCut(const FoliageCutRecord& cut) {
    nn::os::LockMutex(&mutex);
    bool isNew = false;
    for (s32 i = 0; i < taskCount; i++) {
        FoliageTask& task = *ppTasks[i];
        const FoliageTaskRecord& record = task.record;
        if (record.position.x != cut.position.x || record.position.y != cut.position.y ||
            record.position.z != cut.position.z || record.kind != cut.kind) {
            continue;
        }
        if (!NN_UTIL_HAS_ANY(task.flags, FoliageTaskFlag::Cut)) isNew = true;
        task.NotifyCut();
    }
    nn::os::UnlockMutex(&mutex);
    return isNew;
}

void FoliageUnitRecord::WriteTasks(const FoliageTaskList& tasks) {
    if (!IsDynamic()) return;

    // (past the last record the first is written over; the count stays)
    FoliageTaskRecord records[kMaxTaskRecords];
    const u32 count = static_cast<u32>(tasks.taskCount);
    for (u32 i = 0; i < count; i++) records[i < kMaxTaskRecords ? i : 0u] = tasks.ppTasks[i]->record;

    const agl::ShaderStorageBlock& block = GetCurrentList().GetCurrentBlock();
    WriteMember(block, kTaskCountMember, count);
    nn::util::CopyMemory(block.GetMemberAddress(kTaskRecordMember), records,
                         nn::util::Min(count, kMaxTaskRecords) * sizeof(FoliageTaskRecord));
    unitCount = count;
}

void FoliageScene::BeginFrame(const FoliageSystem& system, sead::Random& random) {
    nn::os::AtomicRef<u32> currentState(state);
    if ((currentState.load(nn::os::MemoryOrder_Acquire) & FoliageSceneState::TasksChanged) != 0) {
        currentState.fetch_and(~FoliageSceneState::TasksChanged);
        for (FoliageUnitRecord& record : units[0]) {
            if (record.IsDynamic()) record.currentIndex = 1u - record.currentIndex;
        }
        units[0][0].WriteTasks(tasks[0]);
        units[0][1].WriteTasks(tasks[1]);
    }

    ReadCounters(drawListLowTree);
    ReadCounters(drawListOrnament);
    for (FoliageGridRecord& grid : grids) ReadCounters(grid.drawList);
    TakeCuts(*this);
    PostGrassCut(*this);
    gather.ReadBack(system, random);
    gridGather.ReadBack(system, random);
    drawGather.ReadBack(system, random);
    if (gather.cutItemCounts[gather.cutItemBuffer < 2 ? gather.cutItemBuffer : 0u] != 0) pCutReceiver->hasCutItems = 1;
}

// Test-only, while the world is frozen (DEVIATION(world-freeze)): the plants sway by the count of frames, so each frozen frame counts from
// the first one's
static void HoldFrameCount(u32& count) {
    static constinit bool s_IsHeld = false;
    static constinit u32 s_Count = 0;
    if (!ounce::GetWorldFreeze().IsFrozen()) {
        s_IsHeld = false;
    } else if (!s_IsHeld) {
        s_Count = count;
        s_IsHeld = true;
    } else {
        count = s_Count;
    }
}

void FoliageCullContext::BeginFrame(const ModelView* pCullViews, s32 cullViewCount) {
    BeginFrame(*s_pFoliageSystem, *gsys::s_pFrameTimer, *engine::s_pRandom,
               pCullViews, cullViewCount);
}

void FoliageCullContext::BeginFrame(const FoliageSystem& system, const FrameTimer& timer, sead::Random& random,
                                    const ModelView* pCullViews, s32 cullViewCount) {
    nn::util::CopyMemory(&ctxArg, &system.ctxArg, FoliageCtxArgSize);

    const bool wasOff = NN_UTIL_HAS_ANY(flags, FoliageCullFlag::OcclusionOffNow);
    flags = flags & ~(FoliageCullFlag::OcclusionOffNow | FoliageCullFlag::OcclusionOffLast);
    if (wasOff) flags = flags | FoliageCullFlag::OcclusionOffLast;
    if (NN_UTIL_HAS_ANY(flags, FoliageCullFlag::OcclusionOffNext)) {
        flags = flags & ~FoliageCullFlag::OcclusionOffNext;
        flags = flags | FoliageCullFlag::OcclusionOffNow;
    }
    stepRate = timer.stepRatio;
    HoldFrameCount(frameCount);
    frameCount++;
    if (frameCount == 0xffffffffu) frameCount = 0;

    pScene->BeginFrame(system, random);
    pMeshObjects->ResetLists();
    for (u32 i = 0; i < viewCount; i++) {
        FoliageCullView& view = pViews[i];
        if (view.cullViewId < 0) continue;
        for (s32 j = 0; j < cullViewCount; j++) {
            if (view.cullViewId != pCullViews[j].viewIndex) continue;
            UpdateCtxBlocks(view, ctxArg);
            break;
        }
    }

    FoliageGatherQuery* pQuery = gatherQueriesTaken.Pop();
    if (pQuery != nullptr) pQuery->ReadBack();
}

}  // namespace gsys
