#pragma once

#include "agl/agl_DrawContext.h"
#include "gsys/gsys_Env.h"
#include "gsys/gsys_RenderQueue.h"
#include "nn/types.h"
#include "nn/util/util_EnumFlags.h"

namespace gsys {

/// What a view's observer is told of a pass (PassDrawEvent::kind)
enum class PassDrawEventKind : s32 {
    Begin = 0,
    End = 4,
};

/// PassKeyJob::flags
enum class PassKeyJobFlag : u8 {
    None = 0,
    Recorded = 1u << 0,
};
NN_UTIL_ENUM_FLAGS(PassKeyJobFlag)

// A job recorded into a pass queue (the job scheduler's)
struct PassKeyJob {
    u8 reserved00[0x50] = {};
    u64 commandList = 0;          // +0x50 (its command list handle)
    PassKeyJobFlag flags = PassKeyJobFlag::None;   // +0x58
    u8 reserved59[0x68 - 0x59] = {};
    s32 order = 0;                // +0x68 (the call order: the job's range start)
};
static_assert(NN_OFFSETOF(PassKeyJob, commandList) == 0x50);
static_assert(NN_OFFSETOF(PassKeyJob, flags) == 0x58);
static_assert(NN_OFFSETOF(PassKeyJob, order) == 0x68);

// A pass key's record in a pass queue: the key it was recorded for and its jobs
struct PassKeyRecord {
    u8 key[0x70] = {};            // +0x00 (the pass key's first 0x70 bytes)
    u8 reserved70[0xc0 - 0x70] = {};
    u32 checksum = 0;             // +0xc0 (~CRC-32 of the key's first 0x70 bytes)
    u32 reservedC4 = 0;
    s32 jobCount = 0;             // +0xc8
    u32 jobCapacity = 0;          // +0xcc
    PassKeyJob** ppJobs = nullptr;   // +0xd0
    u32 outValue = 0;             // +0xd8 (stored to the caller's out word when the jobs are called)
    u32 reservedDc = 0;
};
static_assert(NN_OFFSETOF(PassKeyRecord, checksum) == 0xc0);
static_assert(NN_OFFSETOF(PassKeyRecord, ppJobs) == 0xd0);
static_assert(sizeof(PassKeyRecord) == 0xe0);

// The call of a pass by its key (the key, the queue it was recorded on, the out word)
struct PassCallKey {
    RenderPassKey key{};         // +0x00 (+0x00..+0x6f matched against the records; +0x34 the pass kind)
    RenderQueue* pQueue = nullptr;   // +0xc0
    u64 range = 0;                // +0xc8
    u32* pOut = nullptr;          // +0xd0
    u32 reservedD8 = 0;
    u32 reservedDc = 0;
};
static_assert(NN_OFFSETOF(PassCallKey, pQueue) == 0xc0);
static_assert(NN_OFFSETOF(PassCallKey, pOut) == 0xd0);
static_assert(sizeof(PassCallKey) == 0xe0);

// The engine's (not ported): draws the queue's items of the key directly.
void DrawPassInline(RenderQueue* pQueue, agl::JobHolder* pHolder, const PassCallKey* pKey, RmViewRecord* pPass,
                    const u64* pRange, s32 arg5, u32* pOut, PassInlineArg* pInlineArg);

/// The queue's record of the key, null when no job was recorded for it
const PassKeyRecord* FindPassKeyRecord(const RenderQueue& queue, const RenderPassKey& key);

u32 CalcPassKeyChecksum(const PassCallKey& key);
u32 CalcPassKeyChecksum(const RenderPassKey& key);

// Draws a pass by its key: the jobs recorded for the key in call order, else the inline draw.
void DrawPassByKey(RmViewRecord& pass, agl::JobHolder& holder, const PassCallKey& key);

}  // namespace gsys
