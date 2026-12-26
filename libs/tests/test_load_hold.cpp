// The hold of a test run's loads (libs/src/ounce/ounce_LoadHold.cpp) with threads of the test's own as the game's: which of
// them it counts at work, whoever wakes them, and what the logic sees of their work. With the argument "one-core" on one
// processor, where a woken thread runs late.
#include <atomic>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "guest/hos_guest.h"
#include "host/host_Clock.h"
#include "host/host_Futex.h"
#include "host/host_Thread.h"
#include "nn/os/os_LightEvent.h"
#include "nn/os/os_MessageQueue.h"
#include "ounce/ounce_LoadHold.h"
#include "ounce/ounce_Settings.h"
#include "src/ounce/ounce_PresentNumber.h"
#include "src/ounce/ounce_Scene.h"

namespace {

#define CHECK(x) do { if (!(x)) { std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #x); std::_Exit(1); } } while (0)

constexpr s64 kWorkNs = 5 * 1000 * 1000;
constinit thread_local const char* t_pName = nullptr;

}  // namespace

// ---- what the hold asks of the runtime and the renderer ----
int setting_bool(setting_id id) { return id == SET_DBG_HOLD_LOADS; }
int64_t setting_int(setting_id id) { return id == SET_STOP_AT || id == SET_INPUT_FIXED_STEP ? 60 : 0; }
extern "C" {
HosThread* hos_self(void) { return reinterpret_cast<HosThread*>(const_cast<char*>(t_pName)); }
const char* hos_thread_name(const HosThread* pThread) { return reinterpret_cast<const char*>(pThread); }
void hos_fatal(struct GuestContext*, const char* pFormat, ...) {
    std::va_list args;
    va_start(args, pFormat);
    std::vfprintf(stderr, pFormat, args);
    va_end(args);
    std::_Exit(1);
}
}
namespace vk {
bool WaitShaderJobs(int64_t) { return true; }
}  // namespace vk
namespace ounce {
void DeviationRan(const char*) {}
bool Scene::IsWatched() { return false; }
void Scene::OnPresent(int64_t) {}
Scene& GetScene() { std::abort(); }
int64_t GetPresentNumber() { return 0; }
}  // namespace ounce

namespace {

/// A loader of the game's: a sead thread that runs what it is sent, one after another
class Loader {
public:
    using Job = void (*)();

    explicit Loader(const char* pName) : m_pName(pName) {
        nn::os::InitializeLightMessageQueue(&m_Queue, m_Buffer, 64);
        m_Thread = host::ThreadRef::StartMethod<&Loader::Run>(this, 0, pName);
    }
    void Send(Job job) { nn::os::SendLightMessageQueue(&m_Queue, reinterpret_cast<u64>(job)); }

private:
    void Run() {
        t_pName = m_pName;
        for (;;) reinterpret_cast<Job>(ounce::ReceiveThreadMessage(m_Queue))();
    }

    const char* m_pName;
    nn::os::LightMessageQueueType m_Queue;
    u64 m_Buffer[64];
    host::ThreadRef m_Thread;
};

Loader* s_pA;
Loader* s_pB;
nn::os::LightEventType s_Event;
std::atomic<int> s_Done{0};

void Finish() {
    host::SleepNs(kWorkNs);
    ++s_Done;
}

// Closed, the gate keeps the messages; the hold ends when the last loader sleeps, also one that another loader gave work
void TestGate() {
    s_Done = 0;
    s_pA->Send([] {
        host::SleepNs(kWorkNs);
        s_pB->Send(Finish);
        ++s_Done;
    });
    host::SleepNs(4 * kWorkNs);
    CHECK(s_Done == 0);
    ounce::HoldForLoads();
    CHECK(s_Done == 2);
}

// A loader that waits in the middle of its work: for another loader, the hold waits too; for one that is none, it does not
void TestWaiter() {
    s_Done = 0;
    s_pA->Send([] {
        nn::os::WaitLightEvent(&s_Event);
        Finish();
    });
    s_pB->Send([] {
        host::SleepNs(kWorkNs);
        nn::os::SignalLightEvent(&s_Event);
        ++s_Done;
    });
    ounce::HoldForLoads();
    CHECK(s_Done == 2);

    s_Done = 0;
    s_pA->Send([] {
        nn::os::WaitLightEvent(&s_Event);
        Finish();
    });
    ounce::HoldForLoads();
    CHECK(s_Done == 0);
    nn::os::SignalLightEvent(&s_Event);   // (from here on it is at work, though it has not run yet)
    ounce::HoldForLoads();
    CHECK(s_Done == 1);
}

// The logic waits for a load in the middle of its frame: the loaders run, and it goes on when all are done, not at its wake
void TestMidFrame() {
    s_Done = 0;
    s_pA->Send([] {
        s_pB->Send(Finish);
        ++s_Done;
        nn::os::SignalLightEvent(&s_Event);
    });
    nn::os::WaitLightEvent(&s_Event);
    CHECK(s_Done == 2);

    // (the same for logic that sleeps and looks)
    s_Done = 0;
    s_pA->Send([] {
        s_pB->Send(Finish);
        ++s_Done;
    });
    while (s_Done == 0) host::SleepForGame(20000, 1);
    CHECK(s_Done == 2);

    // (a wait of the frame's own opens nothing)
    s_Done = 0;
    s_pA->Send(Finish);
    {
        const ounce::FrameWait wait;
        CHECK(!nn::os::TimedWaitLightEvent(&s_Event, 4 * kWorkNs));
    }
    CHECK(s_Done == 0);
    ounce::HoldForLoads();
    CHECK(s_Done == 1);
}

std::atomic<bool> s_IsWanted{false};
std::atomic<int> s_Looks{0};
std::atomic<int> s_Rounds{0};

// A loader that looks for its work, an hour between two looks, finds in the hold what another made in it
void TestLooker() {
    const host::ThreadRef looker = host::ThreadRef::Start([](auto*) {
        t_pName = "PreActorModelCompose";
        for (;;) {
            if (s_IsWanted.exchange(false)) s_pB->Send(Finish);
            ++s_Looks;
            host::SleepForGame(s64{3600} * 1000000000, 2);
        }
    }, nullptr, 0, "PreActorModelCompose");
    while (s_Looks == 0) ounce::HoldForLoads();   // (until it has looked the first time)
    s_Done = 0;
    s_pA->Send([] {
        host::SleepNs(kWorkNs);
        s_IsWanted = true;
        ++s_Done;
    });
    ounce::HoldForLoads();
    CHECK(s_Done == 2);
}

// One that works in rounds gets as many in each frame
void TestRounds() {
    const host::ThreadRef worker = host::ThreadRef::Start([](auto*) {
        t_pName = "OptimizeChangeBanc";
        for (;;) {
            ounce::WaitForRound();
            ++s_Rounds;
        }
    }, nullptr, 0, "OptimizeChangeBanc");
    while (s_Rounds == 0) ounce::HoldForLoads();   // (until it has come to its first)
    const int before = s_Rounds;
    ounce::HoldForLoads();
    const int rounds = s_Rounds - before;
    CHECK(rounds > 1);
    ounce::HoldForLoads();
    CHECK(s_Rounds == before + 2 * rounds);
}

// Many short frames: no wake is missed, and no hold ends early
void TestMany() {
    for (int i = 0; i < 3000; ++i) {
        s_Done = 0;
        s_pA->Send([] {
            s_pB->Send([] { ++s_Done; nn::os::SignalLightEvent(&s_Event); });
            nn::os::WaitLightEvent(&s_Event);
            ++s_Done;
        });
        ounce::HoldForLoads();
        CHECK(s_Done == 2);
    }
}

}  // namespace

int main(int argc, char** argv) {
    if (argc > 1 && std::strcmp(argv[1], "one-core") == 0) {
        const uint64_t all = host::GetProcessAffinity();
        CHECK(host::Thread::Current().SetAffinity(all & (~all + 1)) != 0);   // (a new thread has its starter's)
    }
    t_pName = "sead::MainThread";
    nn::os::InitializeLightEvent(&s_Event, false, nn::os::EventClearMode_AutoClear);
    ounce::HoldForLoads();   // (from here on the loads are held)
    static Loader s_A("Loader A"), s_B("Loader B");
    s_pA = &s_A;
    s_pB = &s_B;
    s_pA->Send([] { ++s_Done; });
    s_pB->Send([] { ++s_Done; });
    while (s_Done < 2) ounce::HoldForLoads();   // (until both have come to their queues)
    TestGate();
    TestWaiter();
    TestMidFrame();
    TestLooker();
    TestRounds();
    TestMany();
    std::printf("test_load_hold: all passed\n");
    std::fflush(stdout);
    std::_Exit(0);   // (the loaders run on)
}
