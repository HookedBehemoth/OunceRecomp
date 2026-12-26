#include "game/game_PlacementGrid.h"

#include "game/game_ActorJudge.h"
#include "game/game_PreActorRenderer.h"
#include "nn/os/os_Atomic.h"
#include "nn/util/util_Math.h"
#include "nn/util/util_MinMax.h"
#include "ounce/ounce_WorldFreeze.h"
#include "sead/sead_Thread.h"

namespace game {

namespace {

using nn::util::Float3;

/// The jobs, as the thread's messages
constexpr s64 kMessageRender = 0x75707264;    // "uprd"
constexpr s64 kMessageDisplay = 0x74726176;   // "trav"
constexpr s64 kMessageCells = 0x66726368;     // "frch"

bool HasValue(const Float3& point) { return __builtin_bit_cast(u32, point.x) != 0x7fc00000; }

}  // namespace

u32 PlacementGrid::Layer::FindCell(const Float3& point) const {
    const f32 size = static_cast<f32>(cellSize);
    const auto find = [&](f32 position, s32 origin, u32 count) -> u32 {
        if (count == 0) return 0;
        const s32 cell = nn::util::Min(static_cast<s32>((position - static_cast<f32>(origin)) / size), static_cast<s32>(count - 1));
        return static_cast<u32>(cell < 0 ? 0 : cell);
    };
    return find(point.z, originZ, depth) * width + find(point.x, originX, width) + firstCell;
}

void PlacementGrid::Post(u32 request, u32 posted, u32 others, s64 message) {
    nn::os::AtomicRef<u32> bits(requests);
    if ((bits.load() & others) != 0 || (bits.fetch_and(~request) & request) == 0) return;
    bits.fetch_or(posted);
    if (!pThread->SendMessage(message, sead::MessageQueue::BlockType::NoBlock)) bits.fetch_and(~posted);
}

void PlacementGrid::WaitForTypes() {
    constexpr f32 kInterval = 30.0f;
    const f32 timer = typesTimer;
    if (timer > 0.0f) typesTimer = timer - 1.0f;
    nn::os::AtomicRef<u32> bits(requests);
    if ((bits.load() & (Request_RenderPosted | Request_CellsPosted | Request_DisplayPosted | 1u << 4)) != 0) return;

    auto& renderer = *reinterpret_cast<PreActorRenderer*>(s_pPlacementManager->pLinkUnits);
    const PreActorRenderer::TypesState types = renderer.GetTypesState();
    if (types == PreActorRenderer::TypesState::HasNew) {
        if (timer > 0.0f) return;
        bits.fetch_or(Request_Render);
        typesTimer = kInterval;
    } else if (types == PreActorRenderer::TypesState::Loaded) {
        State expected = State::WaitsForTypes;
        if (!nn::os::AtomicRef<State>(state).compare_exchange_strong(expected, State::TypesLoaded)) return;
        bits.fetch_or(Request_RenderPosted);
        if (!pThread->SendMessage(kMessageRender, sead::MessageQueue::BlockType::NoBlock)) bits.fetch_and(~Request_RenderPosted);
    }
}

void PlacementGrid::FollowPoints() {
    constexpr f32 kPause = 6.0f;
    constexpr u32 kNoCell = ~0u;
    const ActorJudgePoints& points = GetActorJudge().points;
    bool hasMoved = false;
    for (s32 i = 0; i < ActorJudgePoints::Count; ++i) {
        u32& cell = pointCells.get(i);
        Float3 point;
        if (!points.Get(&point, i)) {
            cell = kNoCell;
            continue;
        }
        const u32 now = pLayers->pLayers[pLayers->count > 0 ? pLayers->count - 1 : 0].FindCell(point);
        if (cell != now) {
            cell = now;
            hasMoved = true;
        }
        const Float3& before = displayPoints.get(i);
        if (moveRadius >= 0.0f && HasValue(before) && !TestActorPointDistance(moveRadius, point, before, moveDistanceType)) hasMoved = true;
    }

    if (displayPause > 0.0f) {
        displayPause -= 1.0f;
        hasMoved = false;
    }
    if (!ounce::GetWorldFreeze().StopsClocks()) displayTimer -= 1.0f;   // DEVIATION(world-freeze)
    if (!(displayTimer < 0.0f) && !hasMoved) return;

    for (s32 i = 0; i < ActorJudgePoints::Count; ++i) {
        if (Float3 point; points.Get(&point, i)) displayPoints.get(i) = point;
    }
    displayPause = kPause;
    displayTimer = displayInterval;
    RequestDisplayUpdate();
}

void PlacementGrid::Update() {
    if (state == State::WaitsForTypes) WaitForTypes();
    if ((nn::os::AtomicRef<u32>(requests).load() & Request_Stop) == 0 && pointCells.mBuffer != nullptr) FollowPoints();

    if ((nn::os::AtomicRef<u32>(requests).load() & (Request_DisplayPosted | Request_DisplayBusy)) == 0) {
        Post(Request_UpdateDisplay, Request_DisplayPosted, Request_AnyInit, kMessageDisplay);
    }
    const State now = nn::os::AtomicRef<State>(state).load();
    if (now == State::Running || now == State::None) Post(Request_Cells, Request_CellsPosted, Request_CellsPosted | Request_CellsBusy, kMessageCells);
    Post(Request_Render, Request_RenderPosted, Request_RenderPosted | Request_Rendering, kMessageRender);
}

}  // namespace game
