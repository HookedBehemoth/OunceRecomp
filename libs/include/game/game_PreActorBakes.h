// The baked lighting of the pre-actors' placements.
#pragma once

#include "engine/engine_Boundary.h"
#include "game/game_ActorJudge.h"
#include "gsys/gsys_BakeEntry.h"
#include "gsys/gsys_ModelViews.h"
#include "nn/os/os_Mutex.h"
#include "sead/sead_Buffer.h"
#include "sead/sead_PtrArray.h"

namespace gsys {
struct ModelUnit;   // gsys_ModelUnit.h
}

namespace game {

/// A displayed placement, in one of the two frames' lists
struct PreActorRecord {
    ActorSlot* pSlot = nullptr;                // +0x00: null: its model is not loaded
    gsys::ModelInstance* pInstance = nullptr;  // +0x08
    gsys::BakeWords bakeWords;                 // +0x10
    u32 probePoint = 0;                        // +0x18: 0: none
    u8 reserved1c[4] = {};
};
static_assert(sizeof(PreActorRecord) == 0x20);
static_assert(NN_OFFSETOF(PreActorRecord, probePoint) == 0x18);

/// The points the light probes are sampled at (the slots without a name are not used here)
struct BakeProbePoints {
    virtual void unkSlot00() = 0;
    virtual void unkSlot08() = 0;
    virtual u32 Allocate() = 0;                                            // +0x10: 0: none
    virtual void SetPosition(u32 point, const nn::util::Float3& position) = 0;   // +0x18
    virtual void Free(u32 point) = 0;                                      // +0x20
};

class PreActorBakes;

/// The engine's object at *[g_84ca75f0]
struct BakeSystem {
    u8 reserved000[0x110] = {};
    gsys::BakeFileList files;                  // +0x110
    u8 reserved160[0x1e0 - 0x160] = {};
    PreActorBakes* pPreActorBakes = nullptr;   // +0x1e0
    u8 reserved1e8[0x288 - 0x1e8] = {};
    u8 hasProbePoints = 0;                     // +0x288: 1
    u8 reserved289[0x2a0 - 0x289] = {};
    BakeProbePoints* pPoints = nullptr;        // +0x2a0: null: the default's
    BakeProbePoints* pDefaultPoints = nullptr; // +0x2a8

    BakeProbePoints& GetPoints() { return pPoints != nullptr ? *pPoints : *pDefaultPoints; }
};
static_assert(NN_OFFSETOF(BakeSystem, files) == 0x110);
static_assert(NN_OFFSETOF(BakeSystem, pPreActorBakes) == 0x1e0);
static_assert(NN_OFFSETOF(BakeSystem, hasProbePoints) == 0x288);
static_assert(NN_OFFSETOF(BakeSystem, pDefaultPoints) == 0x2a8);

/// The free entries, a list by index
struct BakeEntryPool {
    static constexpr u32 None = 0xffffffff;
    static constexpr u64 TagUnit = 1ull << 32;   // counts the changes

    /// A new entry; null: none is free
    gsys::BakeEntry* Allocate();

    gsys::BakeEntry* pEntries = nullptr;   // +0x00: a free one's first word is the next one's index
    u64 head = None;                       // +0x08: the index, the tag above it
};
static_assert(sizeof(BakeEntryPool) == 0x10);

/// Which models get a probe point
struct PreActorProbeFilter {
    virtual bool IsAccepted(const gsys::BakeModelObject* pModel);   // (not ported)
};

__attribute__((weak)) extern BakeSystem* const s_pBakeSystem;
__attribute__((weak)) extern const gsys::BakeOptionTable* const s_pBakeOptions;
__attribute__((weak)) extern const bool s_UsesBakeFileIndices;

/// The key of a placement's model: hashes of its id's digits, '_' and the number's digits (f_805d2520)
gsys::BakeKey MakeBakeKey(u64 id, u32 number);

/// The bake system's config flags (its files' +0x08, gsys::BakeFiles::configFlags)
enum class BakeConfigFlag : u32 {
    Enabled = 1u << 0,
    PreActors = 1u << 2,
    Unk3 = 1u << 3,
};
NN_UTIL_ENUM_FLAGS(BakeConfigFlag)

/// The baked lighting and the probe points of the displayed placements
class PreActorBakes {
public:
    /// Before the frame's placements
    void BeginFrame(BakeConfigFlag configFlags);
    /// A displayed placement's words and probe point into the record of the frame's list (the game's)
    GUEST_CALL(actor_preactor_bakes_update) void Update(u32 list, ActorSlot* pSlot, gsys::ModelInstance* pInstance,
                                                        const gsys::ModelUnit* pModel);
    /// After the frame's placements: what the placements not updated had is given back (the game's)
    GUEST_CALL(actor_preactor_bakes_end) void EndFrame();
    /// libs' ports of Update and EndFrame (not connected)
    void UpdateOwn(u32 list, ActorSlot* pSlot, gsys::ModelInstance* pInstance, const gsys::BakeModelObject* pModel);
    void EndFrameOwn();

    gsys::BakeEntry* pSpare = nullptr;                       // +0x00: taken and not yet a placement's
    u32 frame = 0;                                           // +0x08: its parity: the release list
    u32 serial = 0;                                          // +0x0c: counts the frames
    u8 unk10 = 0;                                            // +0x10
    u8 isInFrame = 0;                                        // +0x11
    u8 isEnabled = 0;                                        // +0x12
    u8 unk13 = 0;                                            // +0x13: BakeConfigFlag::Unk3
    s32 entryCount = 0;                                      // +0x14: taken from the pool
    nn::os::MutexType releaseMutex;                          // +0x18
    nn::os::MutexType mutex;                                 // +0x38
    u32 count = 0;                                           // +0x58: of the four buffers below
    u32 capacity = 0;                                        // +0x5c
    sead::Buffer<ActorSlot*> slots{};                        // +0x60
    sead::Buffer<gsys::BakeEntry*> entries{};                // +0x70
    sead::Buffer<u32> serials{};                             // +0x80: the last frame each was updated in
    sead::Buffer<u32> probePoints{};                         // +0x90
    BakeEntryPool pool;                                      // +0xa0
    sead::PtrArray<gsys::BakeEntry> releases[2]{};           // +0xb0
    PreActorProbeFilter probeFilter;                         // +0xd0

private:
    /// The placement's index, a new one when it has none; NoBakeIndex: no room
    u32 AcquireIndex(ActorSlot& slot);
    void UpdateBake(u32 index, u32 list, gsys::ModelInstance& instance, const gsys::BakeModelObject& model);
    void WriteWords(u32 index, u32 list, gsys::ModelInstance& instance, const gsys::BakeModelObject& model);
    void UpdateProbePoint(u32 index, u32 list, const gsys::BakeModelObject& model, BakeSystem& system);
    void ReleaseEntry(gsys::BakeEntry*& rpEntry);
    /// The last one takes the index
    void RemoveAt(u32 index);
};
static_assert(NN_OFFSETOF(PreActorBakes, isInFrame) == 0x11);
static_assert(NN_OFFSETOF(PreActorBakes, releaseMutex) == 0x18);
static_assert(NN_OFFSETOF(PreActorBakes, count) == 0x58);
static_assert(NN_OFFSETOF(PreActorBakes, probePoints) == 0x90);
static_assert(NN_OFFSETOF(PreActorBakes, pool) == 0xa0);
static_assert(NN_OFFSETOF(PreActorBakes, releases) == 0xb0);

}  // namespace game
