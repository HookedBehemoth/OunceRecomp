#pragma once

#include "engine/engine_Boundary.h"
#include "game/game_ActorJudge.h"
#include "nn/os/os_Atomic.h"
#include "nn/types.h"
#include "nn/util/util_MathTypes.h"
#include "sead/sead_Buffer.h"

namespace sead {
class Thread;
}  // namespace sead

namespace game {

/// The placements' grid, its word the culling writes
struct PlacementGrid {
    /// What is asked of the grid and what its thread has to do (set atomically)
    enum Request : u32 {
        Request_Render = 1u << 5,           // the pre-actors' lists filled anew
        Request_RenderPosted = 1u << 6,
        Request_Rendering = 1u << 7,
        Request_Cells = 1u << 8,
        Request_CellsPosted = 1u << 9,
        Request_CellsBusy = 1u << 10,
        Request_UpdateDisplay = 1u << 11,
        Request_DisplayPosted = 1u << 12,
        Request_DisplayBusy = 1u << 13,
        Request_Stop = 1u << 19,            // the points are not followed

        Request_AnyInit = 0xf,              // (the first jobs of a stage)
    };
    /// Where the stage's start is
    enum class State : u32 {
        None = 0,
        WaitsForTypes = 3,
        TypesLoaded = 4,
        Running = 6,
    };
    /// The placements' cells, of one size
    struct Layer {
        s32 originX = 0;       // +0x00
        s32 originZ = 0;       // +0x04
        u32 width = 0;         // +0x08: in cells
        u32 depth = 0;         // +0x0c
        u32 cellSize = 0;      // +0x10
        u32 firstCell = 0;     // +0x14

        /// The cell the point is over, or the nearest one
        u32 FindCell(const nn::util::Float3& point) const;
    };
    struct Layers {
        u8 reserved00[0x10] = {};
        s32 count = 0;                    // +0x10
        u8 reserved14[4] = {};
        const Layer* pLayers = nullptr;   // +0x18
    };

    const Layers* pLayers = nullptr;                // +0x00
    u8 reserved08[0x20] = {};
    sead::Thread* pThread = nullptr;                // +0x28: its messages are the names of the jobs
    u8 reserved30[0x70] = {};
    sead::Buffer<u32> pointCells{};                 // +0xa0: the cell of each of the judge's points, -1: none
    u8 reservedb0[8] = {};
    sead::Buffer<nn::util::Float3> displayPoints{}; // +0xb8: the points as they were at the last display update
    f32 moveRadius = 0.0f;                          // +0xc8: a point that is farther from there asks for the next; below 0: none does
    ActorDistanceType moveDistanceType{};           // +0xcc
    f32 displayTimer = 0.0f;                        // +0xd0: the frames until an update without a move
    f32 displayInterval = 0.0f;                     // +0xd4
    f32 displayPause = 0.0f;                        // +0xd8: the frames in which no move asks for one
    u8 reserveddc[0x20] = {};
    u32 requests = 0;                               // +0xfc: Request
    State state{};                                  // +0x100
    f32 typesTimer = 0.0f;                          // +0x104: the frames until the types' lists are filled again while they load

    void RequestDisplayUpdate() { nn::os::AtomicRef<u32>(requests).fetch_or(Request_UpdateDisplay); }
    /// Each frame: the points followed from cell to cell, and what is asked for handed to the thread. The timer stands in a world that
    /// stands still or waits for that (DEVIATION(world-freeze))
    GUEST_REPLACE() void Update();

private:
    void WaitForTypes();
    void FollowPoints();
    /// The thread told of a request, unless one of the others is set or it has no room (then the request is lost)
    void Post(u32 request, u32 posted, u32 others, s64 message);
};
static_assert(sizeof(PlacementGrid::Layer) == 0x18);
static_assert(NN_OFFSETOF(PlacementGrid::Layers, pLayers) == 0x18);
static_assert(NN_OFFSETOF(PlacementGrid, pThread) == 0x28);
static_assert(NN_OFFSETOF(PlacementGrid, pointCells) == 0xa0);
static_assert(NN_OFFSETOF(PlacementGrid, displayPoints) == 0xb8);
static_assert(NN_OFFSETOF(PlacementGrid, displayTimer) == 0xd0);
static_assert(NN_OFFSETOF(PlacementGrid, requests) == 0xfc);
static_assert(NN_OFFSETOF(PlacementGrid, typesTimer) == 0x104);

}  // namespace game
