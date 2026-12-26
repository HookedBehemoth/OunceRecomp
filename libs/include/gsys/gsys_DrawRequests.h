#pragma once

#include "engine/engine_Boundary.h"
#include "nn/types.h"
#include "sead/sead_PtrArray.h"

namespace agl { struct DrawHolder; }

namespace gsys {

/// Something to be drawn before the scene, once for each time it is asked for (0x50 bytes; what the classes of it draw
/// is not known)
struct GUEST_CLASS() DrawRequest {
    GUEST_VIRTUAL(0x0) void Draw(agl::DrawHolder& holder);

    const void* pVirtuals = nullptr;   // +0x00: the image's
    u8 reserved08[0x48 - 0x08] = {};
    s32 order = 0;                     // +0x48: the lower first
    u8 isWritten = 0;                  // +0x4c: 1: it is in the queue
    u8 isAsked = 0;                    // +0x4d: 1: not withdrawn
    u8 reserved4e[2] = {};
};
static_assert(NN_OFFSETOF(DrawRequest, order) == 0x48);
static_assert(sizeof(DrawRequest) == 0x50);

/// The requests of a frame: a ring that other threads write
struct DrawRequestQueue {
    u8 reserved00[8] = {};
    u32 capacity = 0;                  // +0x08
    u8 reserved0c[4] = {};
    DrawRequest* pRequests = nullptr;  // +0x10
    u32 writeCount = 0;                // +0x18: of all time
    u32 readCount = 0;                 // +0x1c
    sead::PtrArray<DrawRequest> taken{};   // +0x20

    /// Takes the requests written so far and draws them in their order (prepare_requests)
    GUEST_REPLACE(prepare_requests) void Draw(agl::DrawHolder& holder);
};
static_assert(NN_OFFSETOF(DrawRequestQueue, pRequests) == 0x10);
static_assert(NN_OFFSETOF(DrawRequestQueue, taken) == 0x20);

}  // namespace gsys
