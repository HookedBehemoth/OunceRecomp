#include "gsys/gsys_VolumeFog.h"
#include "nn/util/util_MinMax.h"

#include <algorithm>
#include <iterator>
#include <limits>

#include "engine/engine_Calls.h"
#include "gsys/gsys_VfxCallback.h"
#include "gsys/gsys_GameState.h"
#include "nn/os/os_Atomic.h"
#include "nn/util/util_Math.h"
#include "nn/util/util_Matrix.h"
#include "nn/util/util_Memory.h"

namespace gsys {

namespace {

using nn::util::Float3;
using nn::util::MatrixRowMajor4x3f;
using nn::util::MatrixRowMajor4x4f;

constexpr f32 CameraJump = 5.0f;
constexpr f32 BrightLight = 10.0f;

// The areas: their queues and their order

/// Puts an area's record at the head of the free list (its first word is then the next free index)
void FreeArea(EnvVolumeFog& fog, VolumeFogRecord* pArea) {
    constexpr u64 ChangeCountStep = 1ull << 32;
    nn::os::AtomicRef<u64> head(fog.freeAreas);
    u64 old = head.load(nn::os::MemoryOrder_Acquire);
    u64 next;
    do {
        const u32 nextFree = static_cast<u32>(old);
        nn::util::CopyMemory(pArea, &nextFree, sizeof(nextFree));
        const u64 changes = (old & ~(ChangeCountStep - 1)) + ChangeCountStep;
        next = static_cast<u64>(pArea - fog.pAreaPool) | changes;
    } while (!head.compare_exchange_strong(old, next));
}

bool RemoveAreas(EnvVolumeFog& fog) {
    bool changed = false;
    const s32 count = static_cast<s32>(fog.removedAreas.writePosition - fog.removedAreas.readPosition);
    for (s32 i = 0; i < count; ++i) {
        VolumeFogRecord* pArea = fog.removedAreas.TakeOldest(true);
        VolumeFogRecord** ppEnd = fog.ppAreas + nn::util::Max(fog.areaCount, 0);
        VolumeFogRecord** ppFound = std::find(fog.ppAreas, ppEnd, pArea);
        if (pArea == nullptr || ppFound == ppEnd) continue;
        std::copy(ppFound + 1, ppEnd, ppFound);
        --fog.areaCount;
        FreeArea(fog, pArea);
        changed = true;
    }
    return changed;
}

bool AddAreas(EnvVolumeFog& fog) {
    bool changed = false;
    const s32 count = static_cast<s32>(fog.addedAreas.writePosition - fog.addedAreas.readPosition);
    for (s32 i = 0; i < count; ++i) {
        VolumeFogRecord* pArea = fog.addedAreas.TakeOldest();
        if (pArea == nullptr || fog.areaCount >= EnvVolumeFog::AreaCountMax) continue;
        if (fog.areaCount < fog.areaCapacity) fog.ppAreas[fog.areaCount++] = pArea;
        changed = true;
    }
    return changed;
}

bool IsBefore(const VolumeFogRecord* pA, const VolumeFogRecord* pB) {
    if (pA->volume != pB->volume) return pA->volume > pB->volume;
    if (pA->matrix[0].w != pB->matrix[0].w) return pA->matrix[0].w > pB->matrix[0].w;
    if (pA->matrix[1].w != pB->matrix[1].w) return pA->matrix[1].w > pB->matrix[1].w;
    return pA->matrix[2].w > pB->matrix[2].w;
}

void UpdateAreas(EnvVolumeFog& fog, VolumeFogSceneContext& context) {
    const bool removed = RemoveAreas(fog);
    const bool added = AddAreas(fog);
    const bool needsSort = (fog.needsSort & 1) != 0;
    fog.needsSort = 0;
    const s32 count = fog.areaCount;
    if (removed || added || needsSort) {
        if (count > 1) std::stable_sort(fog.ppAreas, fog.ppAreas + count, IsBefore);
        for (s32 i = 0; i < count; ++i) PackVolumeFogRecord(*fog.ppAreas[i], &context.areas[i]);
    }
    context.areaCount = static_cast<u32>(count);
}

// The clock and the wind

void UpdateClockAndWind(EnvVolumeFog& fog) {
    const f32 step = GetFrameUnk08();
    fog.clock += step;
    const VfxGsysState& vfx = *gsys::s_pVfxGsys;
    const f32 distance = vfx.windSpeed * step;
    fog.wind.x = nn::util::math::fma(distance, vfx.windDirection.x, fog.wind.x);
    fog.wind.y = nn::util::math::fma(distance, vfx.windDirection.y, fog.wind.y);
    fog.wind.z = nn::util::math::fma(distance, vfx.windDirection.z, fog.wind.z);
}

// The camera

MatrixRowMajor4x4f To4x4(const MatrixRowMajor4x3f& matrix) {
    MatrixRowMajor4x4f result{{{}, {}, {}, {0.0f, 0.0f, 0.0f, 1.0f}}};
    for (s32 row = 0; row < 3; ++row) std::copy(std::begin(matrix.m[row]), std::end(matrix.m[row]), result.m[row]);
    return result;
}

/// Whether the camera moved far since the last frame
bool UpdateCamera(EnvVolumeFog& fog, VolumeFogSceneContext& context, const EnvCameraRecord& camera) {
    context.view = To4x4(camera.viewMatrix);
    context.projection = camera.camera.projection;
    context.inverseView = To4x4(camera.worldMatrix);
    nn::util::MatrixInverse(&context.inverseProjection, camera.camera.projection);

    context.previousView = fog.previousView;
    context.previousProjection = fog.previousProjection;
    MatrixRowMajor4x4f world{};
    MatrixRowMajor4x4f previousWorld{};
    nn::util::MatrixInverse(&world, context.view);
    nn::util::MatrixInverse(&previousWorld, fog.previousView);
    fog.previousView = context.view;
    fog.previousProjection = context.projection;

    const f32 x = previousWorld.m[0][3] - world.m[0][3];
    const f32 y = previousWorld.m[1][3] - world.m[1][3];
    const f32 z = previousWorld.m[2][3] - world.m[2][3];
    return nn::util::math::sqrt(x * x + y * y + z * z) > CameraJump;
}

// The distances

void UpdateZPower(EnvVolumeFog& fog, const RmScene& scene) {
    fog.nearRatio = -1.0f;
    if (fog.usesFixedZPower == 1) {
        fog.zPower = fog.fixedZPower;
        return;
    }
    if (scene.pCascades == nullptr) return;

    const RmCascadeRecord& cascades = scene.pCascades->pRecords[0];
    const auto nearCount = std::count_if(std::begin(cascades.fogWords), std::end(cascades.fogWords),
                                         [&](const auto& word) { return word.value < fog.nearDistance; });
    fog.nearRatio = static_cast<f32>(nearCount) * (1.0f / RmCascadeRecord::FogWordCount);
    const f32 change = fog.zPowerSpeed * GetFrameUnk08();
    fog.zPower = fog.nearRatio <= fog.nearRatioThreshold ? nn::util::math::fmax(fog.zPower - change, 0.5f) : nn::util::math::fmin(fog.zPower + change, 1.0f);
}

void SetDistances(EnvVolumeFog& fog, VolumeFogSceneContext& context) {
    fog.startDistance = nn::util::math::fmax(fog.startDistance, 0.01f);
    context.startDistance = fog.startDistance;
    context.endDistance = fog.endDistance;
    context.clock = fog.clock;
    context.zPower = fog.zPower;
}

// The light

Float3 Normalize(Float3 v) {
    constexpr f32 ShortestLength = 9.094947e-14f;
    constexpr f32 OverflowScale = 3.1298223e-20f;
    const auto length = [](const Float3& a) { return nn::util::math::sqrt(nn::util::math::fma(a.z, a.z, nn::util::math::fma(a.y, a.y, a.x * a.x))); };
    f32 size = length(v);
    if (size <= ShortestLength) return {0.0f, 0.0f, 0.0f};
    if (size == std::numeric_limits<f32>::infinity()) {
        v = {v.x * OverflowScale, v.y * OverflowScale, v.z * OverflowScale};
        size = length(v);
    }
    const f32 scale = 1.0f / size;
    return {v.x * scale, v.y * scale, v.z * scale};
}

void SetLight(EnvVolumeFog& fog, VolumeFogSceneContext& context, const EnvLightState& light) {
    const Float3& color = fog.usesOwnLightColor != 0 ? fog.ownLightColor : light.color;
    context.lightColor = {color.x * light.intensity, color.y * light.intensity, color.z * light.intensity};
    context.mainLightScale = fog.mainLightScale;
    context.lightDirection = Normalize(light.direction);
    context.previousZPower = fog.previousZPower;
    fog.previousZPower = fog.zPower;
    context.probeLightScales = fog.probeLightScales;
}

/// Whether the mode's values changed
bool UpdateModeValues(EnvVolumeFog& fog) {
    const Float3 value = s_pConsoleMode->mode == ConsoleKind::Docked ? fog.resScaleMode1 : fog.resScaleDefault;
    fog.resScale = value;
    const Float3 last = fog.lastResScale;
    fog.lastResScale = value;
    return last.x != value.x || last.y != value.y || last.z != value.z;
}

void UpdateExposure(EnvVolumeFog& fog, const RmScene& scene, f32 intensity) {
    fog.ev = scene.ev;
    const f32 evRatio = nn::util::math::exp2(fog.previousEv - fog.ev);
    fog.lightScale = nn::util::math::exp2(fog.ev) * intensity;
    fog.exposureRatio = 1.0f;
    if (fog.lightScale > BrightLight && fog.previousLightScale > BrightLight) {
        fog.exposureRatio = evRatio * fog.lightScale / fog.previousLightScale;
    }
    fog.previousLightScale = fog.lightScale;
    fog.previousEv = fog.ev;
}

// The history

u32 GetUsesHistory(const EnvVolumeFog& fog, u32 wasEnabled, bool jumped, bool modeChanged) {
    const bool noHistory = (s_pVolumeFogHistorySource->flags & VolumeFogHistorySource::Flag_NoHistory) != 0;
    const bool restarts = fog.framesWithoutHistory > 0 || jumped || modeChanged || noHistory;
    return restarts ? 0 : wasEnabled & static_cast<u32>(fog.flags) >> 1;
}

}  // namespace

void UpdateVolumeFog(EnvVolumeFog& fog, const RmModelScene& modelScene, const EnvView& view) {
    const RmScene& scene = *s_pEnvPlayer->pScene;
    auto& context = static_cast<VolumeFogSceneContext&>(*fog.pContext);
    fog.imageIndex = (fog.imageIndex + 1) % 2;
    ++fog.frame;
    UpdateAreas(fog, context);

    const u32 wasEnabled = fog.wasEnabled;
    fog.wasEnabled = fog.enabled;
    bool draws = fog.enabled != 0;
    if (modelScene.deltaTime > 0.0f) {
        UpdateClockAndWind(fog);
        draws = (fog.enabled & 1) != 0;
    }
    if (!draws) return;

    const bool jumped = UpdateCamera(fog, context, *view.pCameras);
    UpdateZPower(fog, scene);
    SetDistances(fog, context);
    const EnvLightState& light = *scene.lights.pMain;
    SetLight(fog, context, light);
    const bool modeChanged = UpdateModeValues(fog);
    UpdateExposure(fog, scene, light.intensity);

    context.wind = fog.wind;
    context.exposureRatio = fog.exposureRatio;
    context.resScale = {fog.resScale.x, fog.resScale.y, fog.resScale.z, 0.0f};
    context.frame = fog.frame;
    context.usesHistory = GetUsesHistory(fog, wasEnabled, jumped, modeChanged);
    if (fog.drewVolumes == 1) fog.framesWithoutHistory = nn::util::Max(fog.framesWithoutHistory, 1) - 1;
    context.unk1cc = 0;

    PackVolumeFogRecord(fog.sceneRecord, &context.sceneRecord);
    for (s32 i = 0; i < 5; ++i) PackVolumeFogSet(fog.fogSets[i], &context.fogSets[i]);

    fog.contextBlock.FlipCopy();
    nn::util::CopyMemory(fog.contextBlock.GetMemberAddress(0), &context, sizeof(context));
    fog.contextBlock.FlushCurrentCopy();
    fog.drewVolumes = 0;
}

}  // namespace gsys
