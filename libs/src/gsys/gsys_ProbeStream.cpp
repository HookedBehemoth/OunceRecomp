#include <new>

#include "gsys/gsys_BakeStream.h"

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

void ProbeStreamLevel::Send(ProbeCellRequest::Type type, u32 cell, ProbeWorker& worker) {
    const u32 width = pSource->pGrid->width;
    const u32 height = pSource->pGrid->height;
    ProbeCellRequest request;
    request.type = type;
    request.x = cell % width;
    request.y = cell / width % height;
    request.z = cell / (width * height);
    request.level = level;
    request.pTarget = pSource->GetTarget();
    request.index = request.pTarget->GetIndex(request);
    pSource->pQueue->Push(request);
    worker.Wake();
}

void ProbeStreamLevel::Update(const ProbeStreamState& state, ProbeWorker& worker) {
    const auto getCount = [&] { return static_cast<u32>(pSource->pGrid->GetCellCount()); };
    for (u32 i = 0; i < getCount(); ++i) {
        if (cells.get(static_cast<s32>(i)) != Cell_Loaded || level >= state.pCellLevels[i]) continue;
        Send(ProbeCellRequest::Type::Release, i, worker);
        cells.get(static_cast<s32>(i)) = Cell_Free;
    }
    for (u32 i = 0; i < getCount(); ++i) {
        if (cells.get(static_cast<s32>(i)) != Cell_Free || level < state.pCellLevels[i]) continue;
        Send(ProbeCellRequest::Type::Load, i, worker);
        cells.get(static_cast<s32>(i)) = Cell_Loaded;
    }
}

}  // namespace gsys
