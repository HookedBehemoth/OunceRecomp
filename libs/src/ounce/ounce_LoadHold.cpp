#include "ounce/ounce_LoadHold.h"

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>

#include "hos.h"
#include "host/host_Clock.h"
#include "host/host_Futex.h"
#include "host/host_Log.h"
#include "host/host_Thread.h"
#include "ounce/ounce_Diagnostics.h"
#include "ounce/ounce_Settings.h"
#include "ounce_PresentNumber.h"
#include "ounce_Scene.h"
#include "vk_Renderer.h"

// How it knows that the loaders are idle: each thread it follows makes its waits here (host::WaitListener) and counts itself
// asleep; whoever wakes it counts it at work first. So the count of the loaders at work is right at every moment, however
// busy the PC is, and the last one to go to sleep wakes the thread that waits for them. Nothing looks again by the clock.
// The lock and the condition variables are the standard library's: host's own would wait here
namespace ounce {

namespace {

constexpr int kMaxThreads = 128;
constexpr u32 kRoundsPerFrame = 8;                // about 11 ms of OptimizeChangeBanc's work, which a frame is long
constexpr u32 kIdleNaps = 3;                      // a logic thread's looks in a row that found nothing changed
constexpr std::chrono::seconds kStuck{60};        // a loader at work for so long does not end (a loop that waits for the frame)
constexpr std::chrono::milliseconds kRest{100};    // nothing at work for so long, and the logic waits for a load
constexpr s64 kShaderJobsStuckNs = s64{600} * 1000000000;   // (a network's program alone takes the driver minutes when no cache has it)

enum class Role {
    Loader,   // takes its messages only while the gate is open
    Logic,    // the game's logic, which runs while it is closed
    Other,    // not followed
};
constexpr int kFollowedRoles = 2;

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

enum class Sleep {
    None,    // at work
    Word,    // in a wait of a lock, an event, a queue
    Gate,    // a loader with a message, which it may not take yet
    Round,   // a loader before its next round (WaitForRound)
    Look,    // a loader between two looks for work: it looks again when the others have come to rest
    Nap,     // a logic thread between two looks at something, by the clock
};

struct Slot {
    // (read without the lock by who wakes; written under it)
    std::atomic<const std::atomic<uint32_t>*> pWord{nullptr};
    // The rest is under s_Mutex
    bool isUsed = false;
    Role role = Role::Other;
    char name[48] = {};
    std::condition_variable woken;
    Sleep sleep = Sleep::None;
    bool isAtFrameWait = false;
    bool isLooker = false;   // it looks for its work: its own messages only bring it back to its look
    bool isMidWork = false;  // a loader that sleeps has taken a message since it was at its queue
    u32 taken = 0;
    u64 napCaller = 0;       // (Nap: where, since which of the logic's steps, and how often)
    u64 napStep = 0;
    u32 naps = 0;
};

std::mutex s_Mutex;
Slot s_Slots[kMaxThreads];
std::atomic<int> s_SlotCount{0};          // the slots ever used
int s_AtWork[kFollowedRoles] = {};        // the threads of each role that do not sleep
u64 s_LogicSteps = 0;                     // counts what the logic threads do, but for naps
u64 s_LoadersAskedAt = ~u64{0};           // the step at which the loaders last ran for the sleeping logic
u32 s_Rounds = 0;                         // the rounds left this frame
bool s_IsHolding = false;                 // from the first frame's end on
bool s_IsGateOpen = true;                 // the loaders may take messages: until the first frame's end, then as below
bool s_AreLoadersRunMidFrame = false;     // for a logic that waits for them, by RunLoadersMidFrame's thread
std::condition_variable s_LoadersIdle;    // no loader is at work
std::condition_variable s_MidFrameChanged;

int& AtWork(Role role) { return s_AtWork[static_cast<int>(role)]; }

bool IsLogicAsleep() {
    if (AtWork(Role::Logic) != 0) return false;
    for (const Slot& slot : s_Slots) {
        if (slot.isUsed && slot.sleep == Sleep::Nap && (slot.napStep != s_LogicSteps || slot.naps < kIdleNaps)) return false;
    }
    return true;
}

bool HasLoaderAt(Sleep sleep) {
    for (const Slot& slot : s_Slots) {
        if (slot.isUsed && slot.role == Role::Loader && slot.sleep == sleep) return true;
    }
    return false;
}

// A frame's logic may wait for a load it asked for, asleep, or looking again after a sleep each time. When all its threads
// do, nothing but the loaders can give it more to do: they are run for it, once for each such rest and for each new message
void AskForLoaders() {
    if (!s_IsHolding || s_IsGateOpen || s_AreLoadersRunMidFrame || !IsLogicAsleep()) return;
    if (!HasLoaderAt(Sleep::Gate) && (s_LoadersAskedAt == s_LogicSteps || !HasLoaderAt(Sleep::Look))) return;
    s_LoadersAskedAt = s_LogicSteps;
    s_AreLoadersRunMidFrame = true;
    s_MidFrameChanged.notify_all();
}

void CountAsleep(Role role) {
    if (--AtWork(role) == 0 && role == Role::Loader) s_LoadersIdle.notify_all();
    AskForLoaders();
}

// The thread is counted at work before it runs: so none is missed between its wake and its first step
void Wake(Slot& slot) {
    slot.sleep = Sleep::None;
    slot.pWord.store(nullptr, std::memory_order_relaxed);
    if (!slot.isAtFrameWait) ++AtWork(slot.role);
    slot.woken.notify_one();
}

void WakeLoadersAt(Sleep sleep) {
    for (Slot& slot : s_Slots) {
        if (slot.isUsed && slot.role == Role::Loader && slot.sleep == sleep) Wake(slot);
    }
}

// The calling thread sleeps until Wake or the time (negative: none); false: it was the time
bool SleepUntil(std::unique_lock<std::mutex>& lock, Slot& slot, Sleep sleep, s64 deadlineNs) {
    slot.sleep = sleep;
    if (slot.role == Role::Logic && sleep != Sleep::Nap) ++s_LogicSteps;
    if (!slot.isAtFrameWait) CountAsleep(slot.role);
    bool isWoken = true;
    while (slot.sleep != Sleep::None) {
        const s64 left = deadlineNs - host::NowNs();
        if (deadlineNs < 0) {
            slot.woken.wait(lock);
        } else if (left > 0) {
            slot.woken.wait_for(lock, std::chrono::nanoseconds(left));
        } else {
            Wake(slot);
            isWoken = false;
        }
    }
    if (slot.role == Role::Logic) {
        if (sleep != Sleep::Nap) ++s_LogicSteps;
        // (it was woken by the first load that it waited for, and would see as much of the others' as they got done meanwhile)
        s_MidFrameChanged.wait(lock, [] { return !s_AreLoadersRunMidFrame; });
    }
    return isWoken;
}

// The calling thread's slot, given back when the thread ends
struct SlotOwner {
    Slot* pSlot = nullptr;
    ~SlotOwner() {
        if (pSlot == nullptr) return;
        const std::lock_guard lock(s_Mutex);
        const Role role = pSlot->role;
        pSlot->isUsed = false;
        pSlot = nullptr;
        if (role != Role::Other) CountAsleep(role);
    }
};
thread_local SlotOwner t_Owner;

// The slot of a thread that is followed
Slot* FindFollowed() {
    Slot* pSlot = t_Owner.pSlot;
    return pSlot != nullptr && pSlot->role != Role::Other ? pSlot : nullptr;
}

bool WaitOnWord(std::atomic<uint32_t>* pWord, uint32_t expected, int64_t deadlineNs, bool* pIsWoken) {
    Slot* pSlot = FindFollowed();
    if (pSlot == nullptr) return false;
    std::unique_lock lock(s_Mutex);
    // (who wakes changes the word and then looks for sleepers, this the other way round: one of the two sees the other)
    pSlot->pWord.store(pWord, std::memory_order_seq_cst);
    *pIsWoken = true;
    if (pWord->load(std::memory_order_seq_cst) == expected) *pIsWoken = SleepUntil(lock, *pSlot, Sleep::Word, deadlineNs);
    pSlot->pWord.store(nullptr, std::memory_order_relaxed);
    return true;
}

void WakeWord(std::atomic<uint32_t>* pWord) {
    std::atomic_thread_fence(std::memory_order_seq_cst);
    const int count = s_SlotCount.load(std::memory_order_seq_cst);
    for (int i = 0; i < count; ++i) {
        Slot& slot = s_Slots[i];
        if (slot.pWord.load(std::memory_order_seq_cst) != pWord) continue;
        const std::lock_guard lock(s_Mutex);
        // (all of them, also for a wake of one: each looks at the word again)
        if (slot.isUsed && slot.sleep == Sleep::Word && slot.pWord.load(std::memory_order_relaxed) == pWord) Wake(slot);
    }
}

bool SleepBetweenLooks(int64_t ns, uint64_t caller) {
    Slot* pSlot = FindFollowed();
    if (pSlot == nullptr || ns <= 0) return false;
    std::unique_lock lock(s_Mutex);
    if (!s_IsHolding || pSlot->isAtFrameWait) return false;
    if (pSlot->role == Role::Loader) {
        pSlot->isLooker = true;
        SleepUntil(lock, *pSlot, Sleep::Look, -1);
        return true;
    }
    if (pSlot->napCaller != caller) ++s_LogicSteps;
    pSlot->naps = pSlot->napStep == s_LogicSteps ? pSlot->naps + 1 : 1;
    pSlot->napStep = s_LogicSteps;
    pSlot->napCaller = caller;
    SleepUntil(lock, *pSlot, Sleep::Nap, host::NowNs() + ns);
    return true;
}

constexpr host::WaitListener kWaitListener = {WaitOnWord, WakeWord, SleepBetweenLooks};

void OnThreadStart(const char* pName);

bool IsOn() {
    static const bool on = [] {
        const bool isHeld = setting_bool(SET_DBG_HOLD_LOADS) && setting_int(SET_STOP_AT) != 0 && setting_int(SET_INPUT_FIXED_STEP) != 0;
        if (isHeld) {
            host::SetThreadStartListener(OnThreadStart);
            host::SetWaitListener(&kWaitListener);
        }
        return isHeld;
    }();
    return on;
}

Slot& MakeThisThreadsSlot(const char* pName) {
    std::unique_lock lock(s_Mutex);
    int index = 0;
    while (index < kMaxThreads && s_Slots[index].isUsed) ++index;
    if (index == kMaxThreads) {
        lock.unlock();
        hos_fatal(nullptr, "load hold: more than %d threads take messages", kMaxThreads);
    }
    Slot& slot = s_Slots[index];
    std::snprintf(slot.name, sizeof(slot.name), "%s", pName);
    slot.role = Role::Loader;
    for (const NamedRole& named : kRoles) {
        if (std::strncmp(slot.name, named.pStart, std::strlen(named.pStart)) == 0) slot.role = named.role;
    }
    slot.sleep = Sleep::None;
    slot.isAtFrameWait = slot.isLooker = slot.isMidWork = false;
    slot.naps = 0;
    slot.isUsed = true;
    if (index >= s_SlotCount.load(std::memory_order_relaxed)) s_SlotCount.store(index + 1, std::memory_order_seq_cst);
    if (slot.role != Role::Other) ++AtWork(slot.role);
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
        if (std::strncmp(pName, pStart, std::strlen(pStart)) == 0) MakeThisThreadsSlot(pName);
    }
}

[[noreturn]] void StopStuck(std::unique_lock<std::mutex>& lock) {
    char names[512] = {};
    u32 taken[kMaxThreads];
    for (int i = 0; i < kMaxThreads; ++i) taken[i] = s_Slots[i].taken;
    lock.unlock();
    host::SleepNs(100 * 1000 * 1000);
    lock.lock();
    for (int i = 0; i < kMaxThreads; ++i) {
        const Slot& slot = s_Slots[i];
        const size_t used = std::strlen(names);
        const u32 took = slot.taken - taken[i];
        if (!slot.isUsed || slot.role != Role::Loader || (slot.sleep != Sleep::None && took == 0)) continue;
        std::snprintf(names + used, sizeof(names) - used, "%s%s (%u messages in 100 ms)", used != 0 ? ", " : "", slot.name, took);
    }
    lock.unlock();
    hos_fatal(nullptr, "load hold: still at work after a minute: %s", names);
    std::abort();
}

void WaitLoadersIdle(std::unique_lock<std::mutex>& lock) {
    if (!s_LoadersIdle.wait_for(lock, kStuck, [] { return AtWork(Role::Loader) == 0; })) StopStuck(lock);
}

// The messages the loaders have taken so far, but for those that look for their work
u32 CountTaken() {
    u32 count = 0;
    for (const Slot& slot : s_Slots) count += slot.role == Role::Loader && !slot.isLooker ? slot.taken : 0;
    return count;
}

// The gate opened, until the loaders have done what there is to do: also those that look for it, which look again until
// what they found gives no other loader work
void RunLoaders(std::unique_lock<std::mutex>& lock) {
    const auto start = std::chrono::steady_clock::now();
    s_IsGateOpen = true;
    WakeLoadersAt(Sleep::Gate);
    WaitLoadersIdle(lock);
    for (u32 before = CountTaken() - 1; before != CountTaken();) {
        before = CountTaken();
        WakeLoadersAt(Sleep::Look);
        WaitLoadersIdle(lock);
        if (std::chrono::steady_clock::now() - start > kStuck) StopStuck(lock);
    }
    s_IsGateOpen = false;
}

// The thread that runs the loaders for AskForLoaders
[[noreturn]] void RunLoadersMidFrame() {
    int rests = 0;
    std::unique_lock lock(s_Mutex);
    for (;;) {
        const u64 step = s_LogicSteps;
        if (!s_MidFrameChanged.wait_for(lock, kRest, [] { return s_AreLoadersRunMidFrame; })) {
            // (everything sleeps: what a loader looks for may come from a thread that is not followed, as the GPU's work)
            if (!s_IsHolding || s_IsGateOpen || step != s_LogicSteps || !IsLogicAsleep() || !HasLoaderAt(Sleep::Look)) continue;
            s_AreLoadersRunMidFrame = true;
            if (rests++ == 0) {
                char names[256] = {};
                for (const Slot& slot : s_Slots) {
                    const size_t used = std::strlen(names);
                    if (!slot.isUsed || (slot.sleep != Sleep::Look && slot.sleep != Sleep::Nap && !(slot.role == Role::Loader && slot.isMidWork))) continue;
                    std::snprintf(names + used, sizeof(names) - used, "%s%s", used != 0 ? ", " : "", slot.name);
                }
                lock.unlock();
                host::Log("load hold: the game's logic waits for a loader that waits for something else (%s): it looks again by the clock", names);
                lock.lock();
            }
        }
        RunLoaders(lock);
        s_AreLoadersRunMidFrame = false;
        s_MidFrameChanged.notify_all();
        AskForLoaders();   // (a message that came as they ended)
    }
}

}  // namespace

u64 ReceiveThreadMessage(nn::os::LightMessageQueueType& queue) {
    u64 message = 0;
    if (IsOn()) {
        Slot& slot = ThisThreadsSlot();
        if (slot.role == Role::Loader) {
            {
                const std::lock_guard lock(s_Mutex);
                slot.isMidWork = false;
            }
            nn::os::PeekLightMessageQueue(&message, &queue);
            std::unique_lock lock(s_Mutex);
            slot.isMidWork = true;
            while (!s_IsGateOpen) SleepUntil(lock, slot, Sleep::Gate, -1);
            ++slot.taken;
        }
    }
    nn::os::ReceiveLightMessageQueue(&message, &queue);
    return message;
}

FrameWait::FrameWait() {
    if (!IsOn()) return;
    Slot& slot = ThisThreadsSlot();
    const std::lock_guard lock(s_Mutex);
    slot.isAtFrameWait = true;
}

FrameWait::~FrameWait() {
    if (!IsOn()) return;
    const std::lock_guard lock(s_Mutex);
    ThisThreadsSlot().isAtFrameWait = false;
}

void HoldForLoads() {
    if (!IsOn()) return;
    ThisThreadsSlot();
    static bool s_IsStarted = false;
    if (!s_IsStarted) {
        s_IsStarted = true;
        DeviationRan("load-hold");
        os_thread_release(os_thread_start([](auto*) { RunLoadersMidFrame(); }, nullptr, 0, "load hold"));
    }
    {
        std::unique_lock lock(s_Mutex);
        s_IsHolding = true;
        RunLoaders(lock);
        s_Rounds = kRoundsPerFrame;
        WakeLoadersAt(Sleep::Round);
        RunLoaders(lock);
        s_Rounds = 0;
    }
    // (the programs' making, which the frames since the load asked for, on the renderer's own threads: whether a scene has
    // settled (wait_until settled) counts it, and so came at a present that followed the PC)
    if (!vk::WaitShaderJobs(kShaderJobsStuckNs)) hos_fatal(nullptr, "load hold: shader jobs still at work after ten minutes");
    // (whether the scene has settled, looked at here: the loaders' work that this frame asked for is counted whole)
    if (Scene::IsWatched()) GetScene().OnPresent(GetPresentNumber());
}

bool AreLoadsHeld() { return IsOn(); }

void WaitForRound() {
    if (!IsOn()) return;
    Slot& slot = ThisThreadsSlot();
    std::unique_lock lock(s_Mutex);
    while (s_Rounds == 0) SleepUntil(lock, slot, Sleep::Round, -1);
    --s_Rounds;
    ++slot.taken;
}

bool EndRounds() {
    if (!IsOn()) return false;
    const std::lock_guard lock(s_Mutex);
    s_Rounds = 0;
    return true;
}

}  // namespace ounce

extern "C" {
void hos_load_round(void) { ounce::WaitForRound(); }
int hos_load_rounds_end(void) { return ounce::EndRounds(); }
}
