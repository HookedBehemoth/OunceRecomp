#include <new>

#include "gsys/gsys_BakeStream.h"
#include "gsys/gsys_LightProbeStorage.h"
#include "nn/util/util_Math.h"

namespace gsys {

namespace {
constexpr s32 HeapAlignment = 8;
}  // namespace

void ProbeStreamState::Initialize(const ProbeGrid& grid, sead::Heap* pHeap) {
    pGrid = &grid;
    const s32 count = grid.GetCellCount();
    if (count <= 0) return;
    if (auto* pNew = new (pHeap, HeapAlignment, std::nothrow) s32[count]) {
        cellCount = count;
        pCellLevels = pNew;
    }
}

s32 ProbeRequestOrder::CalcPriority(const ProbeCellRequest& request) const {
    using nn::util::math::fma;
    constexpr s32 kTypePriorities[ProbeCellRequest::TypeCount] = {10, 40, 0, 20, 30};
    constexpr s32 kStep = 1000;
    constexpr u32 kNoCell = 0xffffffff;
    constexpr f32 kFar = 1000.0f;
    constexpr f32 kNearest = 999.0f;

    const u32 type = static_cast<u32>(request.type);
    const s32 base = type < ProbeCellRequest::TypeCount ? kTypePriorities[type] : 0;
    s32 nearness = kStep - 1;
    if (request.x != kNoCell && request.y != kNoCell && request.z != kNoCell) {
        const bool isAhead = request.type == ProbeCellRequest::Type::LoadAhead;
        nn::os::MutexType* pMutex = isAhead ? &pStream->askedMutex : &pStream->mutex;
        nn::os::LockMutex(pMutex);
        const nn::util::Float3 position = isAhead ? pStream->askedPosition : pStream->position;
        nn::os::UnlockMutex(pMutex);
        const ProbeGrid& grid = *pStream->pGrid;
        const auto calcOffset = [&](f32 from, u32 cell, f32 origin) {
            return from - (origin + (static_cast<f32>(static_cast<s32>(cell)) + 0.5f) * grid.cellSize);
        };
        const f32 x = calcOffset(position.x, request.x, grid.origin.x);
        const f32 y = calcOffset(position.y, request.y, grid.origin.y);
        const f32 z = calcOffset(position.z, request.z, grid.origin.z);
        const f32 distance = nn::util::math::sqrt(fma(z, z, fma(x, x, y * y))) / kFar;
        nearness = static_cast<s32>((1.0f - (distance > 1.0f ? 1.0f : distance)) * kNearest);
    }
    return nearness + (request.level + base) * kStep;
}

// The requests' heap

s32 ProbeRequestQueue::SiftUp(s32 index) {
    const ProbeCellRequest moved = pRequests[index];
    while (index > 0) {
        const s32 parent = (index + 1) / 2 - 1;
        if (pRequests[parent].priority >= moved.priority) break;
        pRequests[index] = pRequests[parent];
        index = parent;
    }
    pRequests[index] = moved;
    return index;
}

void ProbeRequestQueue::SiftDown(s32 index) {
    const ProbeCellRequest moved = pRequests[index];
    for (s32 child = index * 2 + 1; child < count; child = index * 2 + 1) {
        if (child + 1 < count && pRequests[child + 1].priority > pRequests[child].priority) ++child;
        if (pRequests[child].priority <= moved.priority) break;
        pRequests[index] = pRequests[child];
        index = child;
    }
    pRequests[index] = moved;
}

void ProbeRequestQueue::Remove(s32 index) {
    --count;
    if (index == count) return;
    pRequests[index] = pRequests[count];
    if (SiftUp(index) == index) SiftDown(index);
}

bool ProbeRequestQueue::Push(const ProbeCellRequest& request) {
    nn::os::LockMutex(&mutex);
    bool isTaken = false;
    if (request.type == ProbeCellRequest::Type::Release) {
        for (s32 i = 0; i < count && !isTaken; ++i) {
            if (pRequests[i].type != ProbeCellRequest::Type::Load || !pRequests[i].IsSameCell(request)) continue;
            Remove(i);
            isTaken = true;
        }
    }
    if (!isTaken && count != capacity) {
        pRequests[count] = request;
        ++count;
        SiftUp(count - 1);
        isWaiting = 1;
        isTaken = true;
    }
    nn::os::UnlockMutex(&mutex);
    return isTaken;
}

// The levels' cells

u32 ProbeStreamLevel::GetCellCount() const { return static_cast<u32>(pStream->pGrid->GetCellCount()); }

void ProbeStreamLevel::Send(ProbeCellRequest::Type type, u32 cell) const {
    const u32 width = pStream->pGrid->width;
    const u32 height = pStream->pGrid->height;
    ProbeCellRequest request;
    request.type = type;
    request.x = cell % width;
    request.y = cell / width % height;
    request.z = cell / (width * height);
    request.level = level;
    request.pOrder = &pStream->order;
    request.priority = request.pOrder->CalcPriority(request);
    pStream->pQueue->Push(request);
    s_pProbeManager->pWorker->Wake();
}

void ProbeStreamLevel::Update(const ProbeStreamState& state) {
    for (u32 i = 0; i < GetCellCount(); ++i) {
        if (cells.get(static_cast<s32>(i)) != Cell_Loaded || level >= state.pCellLevels[i]) continue;
        Send(ProbeCellRequest::Type::Release, i);
        cells.get(static_cast<s32>(i)) = Cell_Free;
    }
    for (u32 i = 0; i < GetCellCount(); ++i) {
        if (cells.get(static_cast<s32>(i)) != Cell_Free || level < state.pCellLevels[i]) continue;
        Send(ProbeCellRequest::Type::Load, i);
        cells.get(static_cast<s32>(i)) = Cell_Loaded;
    }
}

void ProbeStreamLevel::LoadAhead(const ProbeStreamState& state) const {
    for (u32 i = 0; i < GetCellCount(); ++i) {
        if (cells.get(static_cast<s32>(i)) != Cell_Free || level < state.pCellLevels[i]) continue;
        Send(ProbeCellRequest::Type::LoadAhead, i);
    }
}

void ProbeStream::LoadAhead() {
    isAsked = 0;
    if (pAskedState == nullptr) return;
    nn::os::LockMutex(&askedMutex);
    const nn::util::Float3 position = askedPosition;
    nn::os::UnlockMutex(&askedMutex);
    pAskedState->position = position;
    pAskedState->Update();
    for (s32 i = levelCount - 2; i >= 0; --i) levels.get(i).LoadAhead(*pAskedState);
}

void ProbeScene::UpdateStream() {
    if (state != State_Ready) return;
    if (pStream->isAsked == 1) pStream->LoadAhead();
    pStorage->Update();
}

}  // namespace gsys
