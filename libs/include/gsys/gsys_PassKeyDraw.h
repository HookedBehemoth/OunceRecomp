#pragma once

#include "agl/agl_DrawContext.h"
#include "gsys/gsys_Env.h"
#include "nn/types.h"

namespace gsys {

struct ShapeListRecord;   // gsys_DrawList.h: a queue's record

// A job recorded into a pass queue (the job scheduler's)
struct PassKeyJob {
    static constexpr u8 Flag_Recorded = 1u << 0;

    u8 reserved00[0x50] = {};
    u64 commandList = 0;          // +0x50 (its command list handle)
    u8 flags = 0;                 // +0x58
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
    u32 reservedCc = 0;
    PassKeyJob** ppJobs = nullptr;   // +0xd0
    u32 outValue = 0;             // +0xd8 (stored to the caller's out word when the jobs are called)
    u32 reservedDc = 0;
};
static_assert(NN_OFFSETOF(PassKeyRecord, checksum) == 0xc0);
static_assert(NN_OFFSETOF(PassKeyRecord, ppJobs) == 0xd0);
static_assert(sizeof(PassKeyRecord) == 0xe0);

struct PassKeyQueue {
    u8 reserved00[0x14] = {};
    u32 presentMask = 0;          // +0x14
    u8 reserved18[0x20 - 0x18] = {};
    ShapeListRecord** ppRecords = nullptr;   // +0x20: the queue's records (recordCount of them)
    u8 reserved28[0x2c - 0x28] = {};
    s32 recordCount = 0;          // +0x2c
    u32 keyRecordCapacity = 0;    // +0x30
    u32 reserved34 = 0;
    PassKeyRecord* pKeyRecords = nullptr;   // +0x38
    s32 keyRecordCount = 0;       // +0x40
};
static_assert(NN_OFFSETOF(PassKeyQueue, presentMask) == 0x14);
static_assert(NN_OFFSETOF(PassKeyQueue, ppRecords) == 0x20);
static_assert(NN_OFFSETOF(PassKeyQueue, recordCount) == 0x2c);
static_assert(NN_OFFSETOF(PassKeyQueue, pKeyRecords) == 0x38);
static_assert(NN_OFFSETOF(PassKeyQueue, keyRecordCount) == 0x40);

// The call of a pass by its key (the key, the queue it was recorded on, the out word)
struct PassCallKey {
    RenderPassKey key{};         // +0x00 (+0x00..+0x6f matched against the records; +0x34 the pass kind)
    PassKeyQueue* pQueue = nullptr;   // +0xc0
    u64 range = 0;                // +0xc8
    u32* pOut = nullptr;          // +0xd0
    u32 reservedD8 = 0;
    u32 reservedDc = 0;
};
static_assert(NN_OFFSETOF(PassCallKey, pQueue) == 0xc0);
static_assert(NN_OFFSETOF(PassCallKey, pOut) == 0xd0);
static_assert(sizeof(PassCallKey) == 0xe0);

struct PassDrawEvent {
    agl::JobHolder* pHolder = nullptr;
    s32 kind = 0;                 // 0 begin, 4 end
    s32 passKind = 0;
    u64 reserved10 = 0;
    u64 reserved18 = 0;
    const void* pOwner = nullptr;
    const void* pOwner2 = nullptr;
};
static_assert(sizeof(PassDrawEvent) == 0x30);

// The pass's observer (an engine object; its methods are the engine's, not ported)
struct PassDrawObserver {
    bool IsEnabled();
    void Notify(const PassDrawEvent& event);
};

// The pass that draws by key (the probe passes, the depth probes, the fog depths, skin shading)
struct KeyDrawPass {
    static constexpr u16 Flag_NoJobs = 1u << 0;

    static constexpr u8 ViewFlag_KeepTextures = 1u << 1;
    static constexpr u8 State318_Bit0 = 1u << 0;

    u8 reserved000[0x0a] = {};
    u8 viewFlags = 0;             // +0x0a: ViewFlag_KeepTextures: no shadow texture or pass word is taken
    u8 reserved00b = 0;
    u16 flags = 0;                // +0x0c
    u8 reserved00e[0xe8 - 0x0e] = {};
    u64 passWord = 0;             // +0xe8: taken from the local shadow pass's view (meaning U)
    u8 reserved0f0[0x318 - 0xf0] = {};
    u8 state318 = 0;              // +0x318: bit 0 cleared with passWord (meaning U)
    u8 reserved319[0x4d0 - 0x319] = {};
    f32 depthBias[2] = {};        // +0x4d0: the local shadow casters' bias pair, reversed ([0] its second word)
    u8 reserved4d8[0x568 - 0x4d8] = {};
    PassDrawObserver observer;    // +0x568
    u8 reserved569[0x5e8 - 0x569] = {};
    u64 inlineArg = 0;            // +0x5e8 (passed on to the inline draw)
};
static_assert(NN_OFFSETOF(KeyDrawPass, viewFlags) == 0x0a);
static_assert(NN_OFFSETOF(KeyDrawPass, flags) == 0x0c);
static_assert(NN_OFFSETOF(KeyDrawPass, passWord) == 0xe8);
static_assert(NN_OFFSETOF(KeyDrawPass, state318) == 0x318);
static_assert(NN_OFFSETOF(KeyDrawPass, depthBias) == 0x4d0);
static_assert(NN_OFFSETOF(KeyDrawPass, observer) == 0x568);
static_assert(NN_OFFSETOF(KeyDrawPass, inlineArg) == 0x5e8);

// The engine's (not ported): draws the queue's items of the key directly.
void DrawPassInline(PassKeyQueue* pQueue, agl::JobHolder* pHolder, const PassCallKey* pKey, KeyDrawPass* pPass,
                    const u64* pRange, s32 arg5, u32* pOut, u64 inlineArg);

u32 CalcPassKeyChecksum(const PassCallKey& key);

// Draws a pass by its key: the jobs recorded for the key in call order, else the inline draw.
void DrawPassByKey(KeyDrawPass& pass, agl::JobHolder& holder, const PassCallKey& key);

}  // namespace gsys
