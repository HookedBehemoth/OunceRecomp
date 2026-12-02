#pragma once

#include "agl/agl_OcclusionDepth.h"
#include "nn/types.h"
#include "sead/sead_Delegate1.h"

namespace gsys {

struct PassShapeDraw;

/// RenderPassKey::passFlags bits
namespace RenderPassKeyFlag {
constexpr u64 RegisterQueue = 1u << 0;   // the key's queue gets its item mask in the registered mask
constexpr u64 DepthClamp = 1u << 4;
constexpr s32 Bit19 = 19;
constexpr u64 Bit22 = 1u << 22;
}  // namespace RenderPassKeyFlag

/// RenderPassKey::jobHintMode: the job entries' cost hint from their record count
namespace RenderJobHintMode {
constexpr u32 Half = 1u;
constexpr u32 Tenth = 2u;
constexpr u32 Times10 = 3u;
}  // namespace RenderJobHintMode

constexpr s32 RenderPassCount = 0x23;

/// A render pass's key (0xc0 bytes): which records it draws, its view and pass words, its draw delegate (called per
/// shape when bound), its name, scissor and viewport, its target channels and job cost hint. The pass setup builds one
/// per pass into the view element's pass entry; the job records and the key draw match on +0x00..+0x6f.
struct RenderPassKey {
    u32 itemMask = 0;                              // +0x00: & the records' pass masks
    u32 passByte = 0;                              // +0x04
    u32 viewIndex = 0;                             // +0x08
    u32 unk0c = 0;                                 // +0x0c
    u32 unk10 = 0;                                 // +0x10
    u32 unk14 = 0;                                 // +0x14
    u64 passFlags = 0;                             // +0x18: RenderPassKeyFlag
    u64 queueIndex = 0;                            // +0x20
    u64 unk28 = 0;                                 // +0x28: low byte the blend target bits
    s32 unk30 = 0;                                 // +0x30
    s32 passKind = 0;                              // +0x34: the observer events' pass kind
    s32 cascade = 0;                               // +0x38
    f32 unk3c[4] = {};                             // +0x3c
    u32 registeredMask = 0;                        // +0x4c: the queue's registered mask when registered
    sead::AnyDelegate1<const PassShapeDraw&> perShapeDraw;   // +0x50: per shape (bound: the local shadow's bias)
    const char* pName = nullptr;                   // +0x70
    f32 scissor[4] = {};                           // +0x78: min x, min y, max x, max y
    agl::Viewport viewport;                        // +0x88
    u8 channels[10] = {};                          // +0xb0: the target channels' bytes
    u16 reservedBa = 0;                            // +0xba
    u32 jobHintMode = 0;                           // +0xbc: the job entries' cost hint (RenderJobHintMode)
};
static_assert(NN_OFFSETOF(RenderPassKey, passFlags) == 0x18);
static_assert(NN_OFFSETOF(RenderPassKey, unk3c) == 0x3c);
static_assert(NN_OFFSETOF(RenderPassKey, registeredMask) == 0x4c);
static_assert(NN_OFFSETOF(RenderPassKey, perShapeDraw) == 0x50);
static_assert(NN_OFFSETOF(RenderPassKey, pName) == 0x70);
static_assert(NN_OFFSETOF(RenderPassKey, scissor) == 0x78);
static_assert(NN_OFFSETOF(RenderPassKey, viewport) == 0x88);
static_assert(NN_OFFSETOF(RenderPassKey, channels) == 0xb0);
static_assert(NN_OFFSETOF(RenderPassKey, jobHintMode) == 0xbc);
static_assert(sizeof(RenderPassKey) == 0xc0);

/// A view element's pass entry (0xd0 bytes): its key once registered
struct RenderPassEntry {
    static constexpr u8 Flag_On = 1u << 0;

    u8 flags = 0;                                  // +0x00
    u8 reserved01[7] = {};
    RenderPassKey key;                             // +0x08
    u32 out = 0;                                   // +0xc8
    u32 reservedCc = 0;
};
static_assert(NN_OFFSETOF(RenderPassEntry, key) == 0x08);
static_assert(NN_OFFSETOF(RenderPassEntry, out) == 0xc8);
static_assert(sizeof(RenderPassEntry) == 0xd0);

}  // namespace gsys
