#include "game/game_ActorRandom.h"

#include <atomic>
#include <mutex>
#include <optional>

#include "engine/engine_Calls.h"
#include "game/game_ActorJudge.h"
#include "game/game_ActorModelCalc.h"
#include "game/game_ProcLink.h"
#include "host/host_Log.h"
#include "nn/util/util_Hash.h"
#include "ounce/ounce_Diagnostics.h"
#include "sead/sead_Random.h"

// Where the calling thread's draws from the game's generator find it: the address of a sead::Random*, or 0: the game's
// (the PATCH_REDIRECT of games/oot/patches/hooks.cpp)
extern "C" __thread uint64_t rand_stream_cell;

namespace game {

namespace {

constexpr u32 StreamCount = 8192;
constexpr s64 NoFrame = -1;

struct Stream {
    // (the game's code reads these two)
    sead::Random* pRandom = nullptr;
    sead::Random random;

    const ActorFadeOwner* pActor = nullptr;
    const ActorSlot* pSlot = nullptr;
    u32 procId = 0;
    u32 firstFrame = 0;
    u64 id = 0;
};

constinit std::mutex s_Mutex;
Stream s_Streams[StreamCount];
/// The frame the steps count from; NoFrame: the anchor is not reached
constinit std::atomic<s64> s_StartFrame{NoFrame};
constinit std::atomic<bool> s_IsStartSet{false};   // by the scenario's early freeze, which no later anchor moves

/// The setting's seed; none: the setting is off
const std::optional<u32>& GetSeed() {
    static const std::optional<u32> seed = ounce::GetActorRandomSeed();
    return seed;
}
bool IsOn() { return GetSeed().has_value(); }

/// The same in every run of one build: its placement's hash. Of an actor made at run time its name's hash and that of the
/// place it was asked for at (they are made on several threads, so neither their order nor their ids are a run's own)
u64 MakeId(const ActorFadeOwner& actor) {
    constexpr u64 NoHash = ~u64{0};
    constexpr usize PlaceSize = sizeof(ActorSlot::position) + sizeof(ActorSlot::rotation) + sizeof(ActorSlot::scale);
    const ActorSlot* pSlot = actor.pSlot;
    if (pSlot != nullptr && pSlot->hash != 0 && pSlot->hash != NoHash) return pSlot->hash;
    const u32 place = pSlot != nullptr ? nn::util::CalculateMurmur3Hash32(&pSlot->position, PlaceSize, 0) : 0;
    return static_cast<u64>(reinterpret_cast<const Proc&>(actor).nameHash) << 32 | 0x80000000u | place;
}

Stream& GetStream(const ActorFadeOwner& actor, u32 frame) {
    u32 i = static_cast<u32>((reinterpret_cast<uintptr_t>(&actor) >> 4) * 0x9e3779b1u >> 16) % StreamCount;
    for (u32 left = StreamCount; s_Streams[i].pActor != nullptr && s_Streams[i].pActor != &actor; i = (i + 1) % StreamCount) {
        if (--left == 0) host::Fatal("debug.rand=actor: more than %u actors", StreamCount);
    }
    Stream& stream = s_Streams[i];
    const u32 procId = reinterpret_cast<const Proc&>(actor).id;
    if (stream.pActor == nullptr || stream.procId != procId || stream.pSlot != actor.pSlot) {   // (or another at its address)
        stream.pActor = &actor;
        stream.pSlot = actor.pSlot;
        stream.procId = procId;
        stream.id = MakeId(actor);
        stream.firstFrame = frame;
    }
    return stream;
}

}  // namespace

ActorRandomScope::ActorRandomScope(const ActorFadeOwner& actor, u32 step) : m_Outer(rand_stream_cell) {
    if (IsOn()) Enter(actor, step);
}

ActorRandomScope::ActorRandomScope(Proc& proc, u32 step) : m_Outer(rand_stream_cell) {
    if (!IsOn()) return;
    const Proc* pActor = proc.Cast(engine::MakeTypeObject(pActorBaseType, pActorBaseTypeVtable));
    if (pActor != nullptr) Enter(reinterpret_cast<const ActorFadeOwner&>(*pActor), step);
}

void ActorRandomScope::Enter(const ActorFadeOwner& actor, u32 step) {
    const u32 frame = s_pGameFrame->frame;
    const s64 start = s_StartFrame.load(std::memory_order_relaxed);
    const std::lock_guard lock(s_Mutex);
    Stream& stream = GetStream(actor, frame);
    struct {
        u64 id;
        u32 frame;
        u32 step;
    } key{stream.id, 0, step};
    if (step < Step_Making) {
        // (before the anchor from its first step on: the game's own count follows the load's length)
        key.frame = start != NoFrame && frame >= start ? static_cast<u32>(frame - start) : (frame - stream.firstFrame) | 0x80000000u;
    }
    stream.random = sead::Random(nn::util::CalculateMurmur3Hash32(&key, sizeof(key), *GetSeed()));
    stream.pRandom = &stream.random;
    rand_stream_cell = reinterpret_cast<uintptr_t>(&stream.pRandom);
}

ActorRandomScope::~ActorRandomScope() { rand_stream_cell = m_Outer; }

}  // namespace game

// (runtime/game_hooks.h)
extern "C" {
void game_streams_from_here(void) {
    using namespace game;
    if (!IsOn() || s_IsStartSet.load(std::memory_order_relaxed)) return;
    const u32 frame = s_pGameFrame->frame;
    s64 none = NoFrame;
    // (the frame after the next: another job thread may step its actor in this one still)
    if (s_StartFrame.compare_exchange_strong(none, s64{frame} + 2)) host::Log("rand: the actors' streams count from game frame %u", frame + 2);
}
void game_streams_from_next_frame(void) {
    using namespace game;
    if (!IsOn() || s_IsStartSet.exchange(true, std::memory_order_relaxed)) return;
    const u32 frame = s_pGameFrame->frame + 1;
    s_StartFrame.store(frame, std::memory_order_relaxed);
    host::Log("rand: an early freeze: the actors' streams count from game frame %u", frame);
}
}
