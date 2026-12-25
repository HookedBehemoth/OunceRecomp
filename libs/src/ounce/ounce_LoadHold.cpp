#include "ounce/ounce_LoadHold.h"

#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "hos.h"
#include "host/host_Mutex.h"
#include "host/host_Thread.h"
#include "nn/os/os_WakeHook.h"
#include "ounce/ounce_Diagnostics.h"
#include "ounce/ounce_Settings.h"
#include "vk_api.h"

namespace ounce {

namespace {

constexpr int kMaxThreads = 128;
constexpr s64 kNapNs = 50 * 1000;                 // between two looks
constexpr int kLogicAsleepLooks = 20;             // the looks in a row that find the game's logic asleep
constexpr u32 kRoundsPerFrame = 8;                // about 11 ms of OptimizeChangeBanc's work, which a frame is long
constexpr s64 kStuckNs = s64{60} * 1000000000;    // a loader at work for so long does not end (a loop that waits for the frame)

enum class Role {
    Loader,   // takes its messages only while the gate is open
    Logic,    // the game's logic, which runs while it is closed
    Other,    // not waited for
};

struct NamedRole {
    const char* pStart;   // of the thread's name
    Role role;
};
constexpr NamedRole kRoles[] = {
    {"sead::MainThread", Role::Logic}, {"ModuleSystemWorker", Role::Logic}, {"BaseProcExecutor", Role::Logic}, {"NavMesh", Role::Logic},
    // the frame's own, and those that are never done or work by the clock: sound, movies, vibration, reports
    {"Presentation Thread", Role::Other}, {"Audio", Role::Other}, {"OpusDecoder", Role::Other}, {"aal::", Role::Other},
    {"Movie", Role::Other}, {"VibrationThread", Role::Other}, {"PlayReporter", Role::Other},
};

// The loaders that take no messages: they work whenever the game gives them something, and are waited for all the same
constexpr const char* kFreeLoaders[] = {"PreActorModelCompose"};

struct Slot {
    std::atomic<bool> isUsed{false};
    std::atomic<Role> role{Role::Other};
    char name[48] = {};
    std::atomic<const nn::os::LightMessageQueueType*> pWaiting{nullptr};   // the queue it waits at; none: it works
    std::atomic<bool> isAtRound{false};   // it waits for a round of its work (WaitForRound)
    std::atomic<u32> looked{0};           // the last look it took (WaitForLook), while isAtLook
    std::atomic<bool> isAtLook{false};
    std::atomic<bool> isAtFrameWait{false};
    std::atomic<bool> isLooker{false};    // it has called WaitForLook: its own messages only bring it back to its look
    std::atomic<u32> taken{0};
    u32 threadId = 0;
    bool isNapSeen = false;   // (WaitLoadersIdle's: found napping, after so many sleeps)
    u64 napStart = 0;
};
Slot s_Slots[kMaxThreads];
std::atomic<u32> s_Rounds{0};        // the rounds left this frame
std::atomic<u32> s_Look{0};          // counts the looks (WaitForLook)
std::atomic<bool> s_IsGateOpen{true};   // the loaders may take messages: until the first frame's end, then as below
std::atomic<bool> s_AreLoadersRunMidFrame{false};   // the watch opened it (OnThreadWoken)
host::Mutex s_GateMutex;             // who opens it: the held frame, or the watch

// The calling thread's slot, given back when the thread ends
struct SlotOwner {
    Slot* pSlot = nullptr;
    ~SlotOwner() {
        if (pSlot == nullptr) return;
        pSlot->role = Role::Other;
        pSlot->isUsed = false;
    }
};

void OnThreadStart(const char* pName);

bool IsOn() {
    static const bool on = [] {
        const bool isHeld = host::CanSeeThreadsSleep() && setting_bool(SET_DBG_HOLD_LOADS) && setting_int(SET_STOP_AT) != 0 && setting_int(SET_INPUT_FIXED_STEP) != 0;
        if (isHeld) host::SetThreadStartListener(OnThreadStart);
        return isHeld;
    }();
    return on;
}

thread_local SlotOwner t_Owner;

Slot& MakeThisThreadsSlot(const char* pName) {
    int index = 0;
    while (index < kMaxThreads && s_Slots[index].isUsed.exchange(true)) ++index;
    if (index == kMaxThreads) hos_fatal(nullptr, "load hold: more than %d threads take messages", kMaxThreads);
    Slot& slot = s_Slots[index];
    std::snprintf(slot.name, sizeof(slot.name), "%s", pName);
    Role role = Role::Loader;
    for (const NamedRole& named : kRoles) {
        if (std::strncmp(slot.name, named.pStart, std::strlen(named.pStart)) == 0) role = named.role;
    }
    slot.pWaiting = nullptr;
    slot.isAtRound = slot.isAtLook = slot.isLooker = slot.isAtFrameWait = false;
    slot.threadId = host::CurrentThreadId();
    slot.role = role;
    t_Owner.pSlot = &slot;
    return slot;
}

Slot& ThisThreadsSlot() {
    if (t_Owner.pSlot != nullptr) return *t_Owner.pSlot;
    HosThread* pThread = hos_self();
    return MakeThisThreadsSlot(pThread != nullptr ? hos_thread_name(pThread) : "host");
}

void OnThreadStart(const char* pName) {
    for (const char* pStart : kFreeLoaders) {
        if (std::strncmp(pName, pStart, std::strlen(pStart)) != 0) continue;
        MakeThisThreadsSlot(pName);
    }
}

// Whether the thread is idle: at its empty queue, or asleep in the middle of its work, waiting for another thread, the
// GPU or a frame. What it waits for from another loader keeps that one busy; the rest may need the held frame.
// *pSteps grows with what it has done
bool IsIdle(const Slot& slot, u64* pSteps) {
    const nn::os::LightMessageQueueType* pQueue = slot.pWaiting.load();
    u64 message;
    *pSteps += slot.taken.load();
    if (slot.isAtFrameWait) return false;
    if (slot.isAtRound) return s_Rounds.load() == 0;
    if (slot.isAtLook) return slot.looked == s_Look;
    if (pQueue != nullptr) return !nn::os::TryPeekLightMessageQueue(&message, pQueue);
    uint64_t sleeps = 0;
    const bool isAsleep = host::IsThreadAsleep(slot.threadId, &sleeps);
    *pSteps += sleeps;
    return isAsleep;
}

// Whether every thread of the role is idle. One may give another one work between the looks at the two, so all are looked
// at twice, and none may have done a step between
bool AreIdle(Role role) {
    u64 steps[2] = {};
    for (u64& sum : steps) {
        for (const Slot& slot : s_Slots) {
            if (slot.role == role && !IsIdle(slot, &sum)) return false;
        }
    }
    return steps[0] == steps[1];
}

// Whether a loader has a message it may not take yet
bool IsLoaderWaiting() {
    u64 message;
    for (const Slot& slot : s_Slots) {
        const nn::os::LightMessageQueueType* pQueue = slot.role == Role::Loader ? slot.pWaiting.load() : nullptr;
        if (pQueue != nullptr && nn::os::TryPeekLightMessageQueue(&message, pQueue)) return true;
    }
    return false;
}

[[noreturn]] void StopStuck() {
    char names[512] = {};
    u32 taken[kMaxThreads];
    for (int i = 0; i < kMaxThreads; ++i) taken[i] = s_Slots[i].taken;
    hos_sleep_ns(100 * 1000 * 1000);
    for (int i = 0; i < kMaxThreads; ++i) {
        const Slot& slot = s_Slots[i];
        const size_t used = std::strlen(names);
        u64 steps = 0;
        const bool isNapping = slot.pWaiting == nullptr && !slot.isAtRound && !slot.isAtLook && host::IsThreadNapping(slot.threadId);
        const u32 took = slot.taken - taken[i];
        if (slot.role != Role::Loader || (IsIdle(slot, &steps) && !isNapping && took == 0)) continue;
        std::snprintf(names + used, sizeof(names) - used, "%s%s%s (%u messages in 100 ms)", used != 0 ? ", " : "", slot.name, isNapping ? ", napping" : "", took);
    }
    hos_fatal(nullptr, "load hold: still at work after a minute: %s", names);
    std::abort();
}

// The messages the loaders have taken so far, but for those that look for their work
u32 CountTaken() {
    u32 count = 0;
    for (const Slot& slot : s_Slots) count += slot.role == Role::Loader && !slot.isLooker ? slot.taken.load() : 0;
    return count;
}

// Whether the loaders that look again and again for something, a sleep of their own between, have all looked since
// `isNapSeen` was reset and sleep again: what they look for is not another loader's, or it would have come
bool HaveNappersLooked() {
    bool haveAll = true;
    for (Slot& slot : s_Slots) {
        if (slot.role != Role::Loader || slot.pWaiting != nullptr || slot.isAtRound || slot.isAtLook) continue;
        if (!host::IsThreadNapping(slot.threadId)) continue;
        uint64_t sleeps = 0;
        host::IsThreadAsleep(slot.threadId, &sleeps);
        if (!slot.isNapSeen) {
            slot.isNapSeen = true;
            slot.napStart = sleeps;
        }
        // (the nap it was found in, begun before, and a whole one)
        if (sleeps - slot.napStart < 2) haveAll = false;
    }
    return haveAll;
}

void WaitLoadersIdle() {
    const s64 start = hos_now_ns();
    for (u32 taken = CountTaken() - 1;;) {
        if (AreIdle(Role::Loader)) {
            if (const u32 now = CountTaken(); now != taken) {
                taken = now;
                for (Slot& slot : s_Slots) slot.isNapSeen = false;
            }
            if (HaveNappersLooked() && AreIdle(Role::Loader) && CountTaken() == taken) return;
        }
        if (hos_now_ns() - start > kStuckNs) StopStuck();
        hos_sleep_ns(kNapNs);
    }
}

// The gate opened, until the loaders have done what there is to do: also those that look for it, which look again until
// what they found gives no other loader work
void RunLoaders() {
    s_IsGateOpen = true;
    WaitLoadersIdle();
    for (u32 before = CountTaken() - 1; before != CountTaken();) {
        before = CountTaken();
        ++s_Look;
        WaitLoadersIdle();
    }
    s_IsGateOpen = false;
}

// The programs' making, which the frames since the load asked for, on the renderer's own threads: whether a scene has
// settled (wait_until settled) counts it, and so came at a present that followed the PC
void WaitShaderJobs() {
    const s64 start = hos_now_ns();
    int64_t drawn = 0, waiting = 0, jobs = 0;
    for (renderer_stats(&drawn, &waiting, &jobs); jobs != 0; renderer_stats(&drawn, &waiting, &jobs)) {
        // (a network's program alone takes the driver minutes when no cache has it)
        if (hos_now_ns() - start > 10 * kStuckNs) hos_fatal(nullptr, "load hold: still at work after ten minutes: %lld shader jobs", static_cast<long long>(jobs));
        hos_sleep_ns(kNapNs);
    }
}

// The watch's thread: a frame's logic may wait for a load it asked for, asleep, or looking again after a sleep each time.
// All its threads are then found asleep look after look, and nothing but the loaders can give it more to do: the gate is
// opened for them
[[noreturn]] void WatchLogic() {
    int looks = 0;
    for (;;) {
        hos_sleep_ns(kNapNs);
        looks = !s_IsGateOpen && IsLoaderWaiting() && AreIdle(Role::Logic) ? looks + 1 : 0;
        if (looks < kLogicAsleepLooks) continue;
        looks = 0;
        s_GateMutex.Lock();
        s_AreLoadersRunMidFrame = true;
        nn::os::SetWakeHook(OnThreadWoken);
        RunLoaders();
        nn::os::SetWakeHook(nullptr);
        s_AreLoadersRunMidFrame = false;
        s_GateMutex.Unlock();
    }
}

}  // namespace

void OnThreadWoken() {
    if (t_Owner.pSlot == nullptr || t_Owner.pSlot->role != Role::Logic) return;
    while (s_AreLoadersRunMidFrame) hos_sleep_ns(kNapNs);
}

u64 ReceiveThreadMessage(nn::os::LightMessageQueueType& queue) {
    u64 message = 0;
    if (!IsOn()) {
        nn::os::ReceiveLightMessageQueue(&message, &queue);
        return message;
    }
    Slot& slot = ThisThreadsSlot();
    slot.pWaiting = &queue;
    // (the message seen, the thread marked at work, and only then taken: the queue is not empty until it is)
    while (!nn::os::TimedPeekLightMessageQueue(&message, &queue, s64{3600} * 1000000000)) {}
    while (slot.role == Role::Loader && !s_IsGateOpen) hos_sleep_ns(kNapNs);
    ++slot.taken;
    slot.pWaiting = nullptr;
    nn::os::ReceiveLightMessageQueue(&message, &queue);
    return message;
}

FrameWait::FrameWait() {
    if (IsOn()) ThisThreadsSlot().isAtFrameWait = true;
}

FrameWait::~FrameWait() {
    if (IsOn()) ThisThreadsSlot().isAtFrameWait = false;
}

void HoldForLoads() {
    if (!IsOn()) return;
    const FrameWait wait;
    static u64 s_Frames = 0;
    if (s_Frames++ == 0) {
        DeviationRan("load-hold");
        ThisThreadsSlot();
        os_thread_release(os_thread_start([](auto*) { WatchLogic(); }, nullptr, 0, "load hold"));
    }
    s_GateMutex.Lock();
    RunLoaders();
    s_Rounds = kRoundsPerFrame;
    RunLoaders();
    s_Rounds = 0;
    WaitShaderJobs();
    s_GateMutex.Unlock();
}

void WaitForRound() {
    if (!IsOn()) return;
    Slot& slot = ThisThreadsSlot();
    slot.isAtRound = true;
    // (marked at work before the round is taken, as for a message)
    for (u32 left = 0;;) {
        while ((left = s_Rounds.load()) == 0) hos_sleep_ns(kNapNs);
        slot.isAtRound = false;
        if (s_Rounds.compare_exchange_strong(left, left - 1)) break;
        slot.isAtRound = true;
    }
    ++slot.taken;
}

bool WaitForLook() {
    if (!IsOn()) return false;
    Slot& slot = ThisThreadsSlot();
    slot.isLooker = true;
    const u32 seen = slot.looked = s_Look.load();
    slot.isAtLook = true;
    while (s_Look == seen) hos_sleep_ns(kNapNs);
    slot.isAtLook = false;
    return true;
}

bool EndRounds() {
    if (!IsOn()) return false;
    s_Rounds = 0;
    return true;
}

}  // namespace ounce

extern "C" {
void hos_load_round(void) { ounce::WaitForRound(); }
int hos_load_rounds_end(void) { return ounce::EndRounds(); }
int hos_load_look(void) { return ounce::WaitForLook(); }
void hos_load_woken(void) { ounce::OnThreadWoken(); }
}
