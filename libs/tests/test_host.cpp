// host's locks under load, its threads, clocks, files and modules: the locks exclude, the condition variable and the event
// lose no wake-up, timeouts end, sleeps are not rounded to milliseconds. With the argument "one-core" on one processor, where
// every contended wait sleeps.
#include <atomic>
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "host/host_Clock.h"
#include "host/host_Crash.h"
#include "host/host_Fault.h"
#include "host/host_Fiber.h"
#include "host/host_File.h"
#include "host/host_Futex.h"
#include "host/host_Memory.h"
#include "host/host_Module.h"
#include "host/host_Mutex.h"
#include "host/host_Process.h"
#include "host/host_Thread.h"

using namespace host;

#if defined(__GLIBC__)
// ---- the calling thread's allocations, counted ----
constinit thread_local int t_AllocationCount = 0;
extern "C" void* __libc_malloc(size_t size);
extern "C" void* malloc(size_t size) {
    ++t_AllocationCount;
    return __libc_malloc(size);
}
#endif

namespace {

#define CHECK(x) do { if (!(x)) { std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #x); std::exit(1); } } while (0)

constexpr int kThreads = 8;
constexpr int kRounds = 200000;
constexpr int64_t kLongNs = 60000000000;

Event s_Go{EventReset::Manual};

struct Worker {
    void (*run)(int index);
    int index;
};
void RunWorker(void* pArgument) {
    const Worker& worker = *static_cast<const Worker*>(pArgument);
    s_Go.Wait();
    worker.run(worker.index);
}
/// All at once, until each has ended
void RunAll(void (*run)(int index)) {
    Worker workers[kThreads];
    ThreadRef threads[kThreads];
    s_Go.Reinitialize(EventReset::Manual, false);
    for (int i = 0; i < kThreads; ++i) {
        workers[i] = {run, i};
        threads[i] = ThreadRef::Start(RunWorker, &workers[i], 0, "test");
        CHECK(threads[i]);
    }
    s_Go.Set();
    for (const ThreadRef& thread : threads) CHECK(thread->Join(kLongNs));
}

void TestMutex() {
    static Mutex s_Mutex;
    static uint64_t s_Count = 0;
    RunAll([](int) {
        for (int i = 0; i < kRounds; ++i) {
            const ScopedLock lock(s_Mutex);
            const ScopedLock again(s_Mutex);   // (recursive)
            ++s_Count;
        }
    });
    CHECK(s_Count == uint64_t{kThreads} * kRounds);
    s_Mutex.Lock();
    RunAll([](int) { s_Mutex.Unlock(); });   // (not theirs: nothing)
    s_Mutex.Unlock();
    s_Mutex.Unlock();
    RunAll([](int) { const ScopedLock lock(s_Mutex); });
}

void TestReaderWriterLock() {
    static ReaderWriterLock s_Lock;
    static std::atomic<int> s_Readers{0}, s_Writers{0};
    static uint64_t s_Count = 0;
    RunAll([](int index) {
        for (int i = 0; i < kRounds / 4; ++i) {
            if (index % 2 != 0) {
                const ScopedWriteLock lock(s_Lock);
                const ScopedReadLock again(s_Lock);   // (the writer may read)
                CHECK(s_Readers == 0 && s_Writers.exchange(1) == 0);
                ++s_Count;
                s_Writers = 0;
            } else {
                const ScopedReadLock lock(s_Lock);
                ++s_Readers;
                CHECK(s_Writers == 0);
                --s_Readers;
            }
        }
    });
    CHECK(s_Count == uint64_t{kThreads / 2} * (kRounds / 4));

    // Writers get in under a stream of readers whose holds overlap
    static std::atomic<bool> s_Stop{false};
    RunAll([](int index) {
        if (index != 0) {
            while (!s_Stop) {
                const ScopedReadLock lock(s_Lock);
                for (volatile int i = 0; i < 2000; i = i + 1) {}
            }
            return;
        }
        const int64_t start = NowNs();
        for (int i = 0; i < 1000; ++i) const ScopedWriteLock lock(s_Lock);
        const int64_t took = NowNs() - start;
        s_Stop = true;
        CHECK(took < 5000000000);
    });
}

void TestConditionVariable() {
    static Mutex s_Mutex;
    static ConditionVariable s_Condition;
    static int s_Queued = 0, s_Taken = 0, s_Done = 0;
    RunAll([](int index) {
        if (index < kThreads / 2) {   // (puts)
            for (int i = 0; i < kRounds / 4; ++i) {
                {
                    const ScopedLock lock(s_Mutex);
                    ++s_Queued;
                }
                s_Condition.Signal();
            }
            const ScopedLock lock(s_Mutex);
            ++s_Done;
            s_Condition.Broadcast();
            return;
        }
        const ScopedLock lock(s_Mutex);
        for (;;) {
            while (s_Queued == 0 && s_Done < kThreads / 2) s_Condition.Wait(s_Mutex);
            if (s_Queued == 0) break;
            --s_Queued;
            ++s_Taken;
        }
    });
    CHECK(s_Taken == kThreads / 2 * (kRounds / 4) && s_Queued == 0);

    const ScopedLock lock(s_Mutex);
    const int64_t start = NowNs();
    CHECK(!s_Condition.Wait(s_Mutex, 5000000) && NowNs() - start >= 5000000);
}

void TestEvent() {
    static Event s_Ping{EventReset::Auto}, s_Pong{EventReset::Auto};
    ThreadRef thread = ThreadRef::Start(
        [](void*) {
            for (int i = 0; i < kRounds / 4; ++i) {
                CHECK(s_Ping.Wait());
                s_Pong.Set();
            }
        },
        nullptr, 0, "pong");
    for (int i = 0; i < kRounds / 4; ++i) {
        s_Ping.Set();
        CHECK(s_Pong.Wait());
    }
    CHECK(thread->Join());

    Event never(EventReset::Manual);
    CHECK(!never.Wait(0));
    const int64_t start = NowNs();
    CHECK(!never.Wait(20000000));
    const int64_t took = NowNs() - start;
    CHECK(took >= 20000000 && took < 200000000);
    never.Set();
    CHECK(never.Wait(0) && never.Wait(0));   // (it stays set)
    s_Ping.Set();
    CHECK(s_Ping.Wait(0) && !s_Ping.Wait(0));   // (taken)
}

void TestOnce() {
    static Once s_Once;
    static std::atomic<int> s_Runs{0}, s_Seen{0};
    RunAll([](int) {
        s_Once.Run([] {
            SleepNs(20000000);   // (the others arrive while it runs)
            ++s_Runs;
        });
        if (s_Runs == 1) ++s_Seen;   // (returned only after it ran)
    });
    CHECK(s_Runs == 1 && s_Seen == kThreads);
}

// A listener that makes the waits of one thread: the thread sleeps there and nowhere else, its waker tells it first, and
// a time that runs out is told apart from a wake
constinit thread_local bool t_IsFollowed = false;
constinit std::atomic<uint32_t>* s_pSleptOn = nullptr;
constinit std::atomic<int> s_FollowedWaits{0};
constinit std::atomic<bool> s_IsAsleep{false};

void TestWaitListener() {
    static constexpr WaitListener kListener = {
        [](std::atomic<uint32_t>* pWord, uint32_t expected, int64_t deadlineNs, bool* pIsWoken) {
            if (!t_IsFollowed) return false;
            s_pSleptOn = pWord;
            s_IsAsleep = true;
            ++s_FollowedWaits;
            if (pWord->load() != expected) s_IsAsleep = false;
            while (s_IsAsleep && (deadlineNs < 0 || NowNs() < deadlineNs)) Yield();
            *pIsWoken = !s_IsAsleep.exchange(false);
            return true;
        },
        [](std::atomic<uint32_t>* pWord) {
            if (s_IsAsleep && s_pSleptOn == pWord) s_IsAsleep = false;
        },
        [](int64_t, uint64_t caller) { return t_IsFollowed && caller == 7; }};
    SetWaitListener(&kListener);
    static constinit Event event{EventReset::Auto};
    static constinit std::atomic<bool> isDone{false};
    const ThreadRef waiter = ThreadRef::Start([](auto*) {
        t_IsFollowed = true;
        CHECK(!event.Wait(1000000));   // (the time)
        CHECK(event.Wait());
        const int64_t start = NowNs();
        SleepForGame(int64_t{3600} * 1000000000, 7);   // (the listener's, which returns at once)
        CHECK(NowNs() - start < int64_t{60} * 1000000000);
        isDone = true;
    }, nullptr, 0, "followed");
    while (s_FollowedWaits < 2) Yield();
    CHECK(!isDone);
    event.Set();
    CHECK(waiter->Join(kLongNs) && isDone);
    SetWaitListener(nullptr);
}

void TestSleep() {   // (100 us: at least that, and the median well under a millisecond)
    int64_t took[50];
    for (int64_t& t : took) {
        const int64_t start = NowNs();
        SleepNs(100000);
        t = NowNs() - start;
        CHECK(t >= 100000);
    }
    std::sort(std::begin(took), std::end(took));
    CHECK(took[25] < 600000);
}

/// Threads that share one core wait for it, and what they used stays after their end; a sleeping one does not wait
void TestThreadUse() {
    static constexpr int64_t kWorkNs = 40000000;
    static uint64_t s_Core = 0;
    s_Core = GetProcessAffinity();
    s_Core &= ~s_Core + 1;
    ThreadRef workers[4];
    for (ThreadRef& worker : workers) {
        worker = ThreadRef::Start(
            [](void*) {
                Thread::Current().SetAffinity(s_Core);
                while (CurrentThreadCpuNs() < kWorkNs) {}
            },
            nullptr, 0, "use worker 3");
    }
    ThreadRef sleeper = ThreadRef::Start([](void*) { SleepNs(kWorkNs); }, nullptr, 0, "use sleeper");
    for (ThreadRef& worker : workers) worker->Join();
    sleeper->Join();
    struct Use {
        const char* pName;
        int64_t cpuNs = 0, readyNs = 0;
    } worked{"use worker"}, slept{"use sleeper"};
    const auto add = [](void* pContext, const ThreadUse& found) {
        Use& wanted = *static_cast<Use*>(pContext);
        if (std::strcmp(found.pName, wanted.pName) == 0) wanted.cpuNs += found.cpuNs, wanted.readyNs += found.readyNs;
    };
    VisitEndedThreads(add, &worked), VisitEndedThreads(add, &slept);
    CHECK(worked.cpuNs >= 4 * kWorkNs);
#ifndef _WIN32
    CHECK(worked.readyNs > 2 * kWorkNs && slept.readyNs < worked.readyNs);   // (each waits for the three others)
#endif
}

void TestThread() {
    Thread& self = Thread::Current();
    CHECK(&self == &Thread::Current() && self.GetId() == CurrentThreadId() && CurrentThreadId() != 0);
    char name[64];
    self.SetName("test_host_main");
    self.CopyName(name, sizeof(name));
    CHECK(std::strcmp(name, "test_host_main") == 0);
    CHECK(GetProcessAffinity() != 0 && GetProcessorCount() > 0);
    uint64_t cores[64];
    CHECK(GetCoreMasks(cores, 64) > 0);
    bool hasSelf = false;
    const auto visit = [](void* pContext, const ThreadUse& use) {
        if (use.id == CurrentThreadId()) *static_cast<bool*>(pContext) = use.pName[0] != 0 && use.cpuNs > 0;
    };
    CHECK(VisitThreads(visit, &hasSelf) >= 1 && hasSelf);
    CHECK(GetGroupNameLength("Worker_12") == 6 && GetGroupNameLength("A1b") == 3 && GetGroupNameLength("7") == 0);
    TestThreadUse();

    // One that ends itself, through a reference that outlives it
    static uint32_t s_Id = 0;
    ThreadRef thread = ThreadRef::Start(
        [](void*) {
            s_Id = Thread::Current().GetId();
            CHECK(Thread::Current().SetPriority(ThreadPriority::Lowest) && Thread::Current().GetPriority() == ThreadPriority::Lowest);
            CHECK(Thread::Current().SetAffinity(GetProcessAffinity()) != 0);
            Thread::Exit();
        },
        nullptr, 0, "ends");
    CHECK(thread->Join(kLongNs) && thread->GetId() == s_Id && s_Id != CurrentThreadId());
}

void TestFiber() {
    static Fiber* s_pThread = nullptr;
    static int s_Steps = 0;
    s_pThread = Fiber::FromThread();
    Fiber* pFiber = Fiber::Create(
        0,
        [](void* pArgument) {
            for (;;) {
                s_Steps += *static_cast<int*>(pArgument);
                s_pThread->Switch();
            }
        },
        &s_Steps);
    CHECK(pFiber && Fiber::FromThread() == s_pThread);
    s_Steps = 1;
    for (int i = 0; i < 4; ++i) pFiber->Switch();
    CHECK(s_Steps == 16);
    Fiber::Destroy(pFiber);
}

void TestMemory() {
    const Result<MachineMemory> machine = GetMachineMemory();
    CHECK(machine && GetMemoryUse().resident > 0);
    CHECK(Mapping::Reserve(0, 1).GetError() == Error::Invalid && Mapping::Reserve(1, 3).GetError() == Error::Invalid);

    constexpr size_t kSize = size_t{1} << 20;
    Result<Mapping> mapping = Mapping::Reserve(kSize, size_t{2} << 20);
    CHECK(mapping && mapping->Commit(0, kSize) == Error::None && mapping->Commit(kSize, 1) == Error::Invalid);
    const Mapping::Parts parts = mapping->Detach();
    Mapping owner = Mapping::Adopt(parts);
    volatile uint8_t* pBytes = static_cast<uint8_t*>(parts.pData);
    CHECK(reinterpret_cast<uintptr_t>(parts.pData) % (size_t{2} << 20) == 0 && parts.size == kSize && pBytes[kSize - 1] == 0);
    CHECK(Mapping::ReserveAt(reinterpret_cast<uintptr_t>(parts.pData), kSize).GetError() == Error::Failed);   // (taken)
    pBytes[5] = 7;
    CHECK(owner.GetResidentSize() >= kMemoryPageSize);
    DiscardPages(parts.pData, kSize);
    CHECK(pBytes[5] == 0);

    // A write into a page without access, and what the handler is told
    static volatile uint8_t* s_pGuarded = nullptr;
    static int s_Faults = 0;
    s_pGuarded = pBytes + 2 * kMemoryPageSize + 9;
    AddFaultHandler(
        [](const Fault& fault, uintptr_t data) {
            if (fault.kind != FaultKind::Access || fault.address != reinterpret_cast<uintptr_t>(s_pGuarded)) return FaultAnswer::Pass;
            if (fault.isWrite && data == 77 && fault.pc != 0) ++s_Faults;
            ProtectPages(reinterpret_cast<void*>(fault.address & ~uintptr_t{kMemoryPageSize - 1}), kMemoryPageSize, Protection::ReadWrite);
            return FaultAnswer::Resume;
        },
        77, FaultOrder::First);
    CHECK(ProtectPages(const_cast<uint8_t*>(pBytes) + 2 * kMemoryPageSize, kMemoryPageSize, Protection::None) == Error::None);
    *s_pGuarded = 3;
    CHECK(s_Faults == 1 && *s_pGuarded == 3);
    CHECK(ProtectMemory(const_cast<uint8_t*>(pBytes), 1, Protection::Read) == Error::None && pBytes[0] == 0);
}

void TestFile() {
    char folder[256], a[300], b[300];
    std::snprintf(folder, sizeof(folder), "/tmp/test_host_%u", CurrentThreadId());
    std::snprintf(a, sizeof(a), "%s/a.bin", folder);
    std::snprintf(b, sizeof(b), "%s/b.bin", folder);
    CHECK(MakeFolder(folder) == Error::None && MakeFolder(folder) == Error::Exists);
    CHECK(GetPathKind(folder).type == PathKind::Type::Folder && !GetPathKind(a));
    CHECK(File::Open(folder, OpenMode::Read).GetError() == Error::Access && File::Open(a, OpenMode::Read).GetError() == Error::NotFound);
    {
        Result<File> file = File::Open(a, OpenMode::Read | OpenMode::Write | OpenMode::Exclusive);
        CHECK(file && File::Open(a, OpenMode::Write | OpenMode::Exclusive).GetError() == Error::Exists);
        const char text[] = {'h', 'e', 'l', 'l', 'o'};
        CHECK(file->WriteAt(std::as_bytes(std::span(text)), 10) == 5 && file->GetSize() == 15);
        std::byte bytes[16];
        CHECK(file->ReadAt(bytes, 10) == 5 && std::memcmp(bytes, text, 5) == 0);
        CHECK(file->Resize(3) == Error::None && file->GetSize() == 3 && file->Flush() == Error::None);
    }
    CHECK(File::Open(b, OpenMode::Write | OpenMode::Create));
    CHECK(Rename(a, b, Replace::No) == Error::Exists && Rename(a, b, Replace::Yes) == Error::None && !GetPathKind(a));
    {
        Result<File> file = File::Open(b, OpenMode::Read);
        Result<File> other = File::Open(b, OpenMode::Read);
        CHECK(file && other && file->TryLock() == host::File::Lock::Taken && other->TryLock() == host::File::Lock::Held);
        CHECK(file->MapForever().size() == 3);
    }
    {
        Result<Folder> listed = Folder::Open(folder);
        FolderEntry entry;
        CHECK(listed && listed->Next(&entry) && std::strcmp(entry.name, "b.bin") == 0);
        CHECK(entry.kind.type == PathKind::Type::File && !entry.kind.isLink && entry.size == 3 && !listed->Next(&entry));
    }
    CHECK(RemoveFolder(folder) == Error::NotEmpty && RemoveFile(b) == Error::None && RemoveFolder(folder) == Error::None);
    CHECK(Folder::Open(folder).GetError() == Error::NotFound);
}

/// The game folder is the executable's, or its parent when the executable is in "bin" beside image.bin
void TestPaths() {
    char executable[kPathMax], module[kPathMax], game[kPathMax];
    CHECK(GetExecutablePath(executable, sizeof(executable)) > 0);
    CHECK(FindModule(reinterpret_cast<void*>(&TestPaths), module, sizeof(module)) == GetExecutableBase());
    CHECK(std::strcmp(executable, module) == 0);
    CHECK(GetGamePath(game, sizeof(game)) == std::strlen(game) && std::strcmp(game, executable) == 0);
    GetGameFile(game, sizeof(game), "title.txt");
    const char* pName = std::strrchr(game, '/');
    CHECK(pName && std::strcmp(pName, "/title.txt") == 0 && std::strncmp(game, executable, static_cast<size_t>(pName - game)) == 0);
}

#if defined(__GLIBC__)
/// What a crash report calls allocates nothing: the thread that crashed may hold the allocator's lock
void TestCrashReportAllocatesNothing() {
    InstallCrashReport();
    void* frames[48];
    char path[kPathMax], line[256];
    const int before = t_AllocationCount;
    const int count = CaptureBacktrace(frames, 48);
    CHECK(count > 1);
    for (int i = 0; i < count; ++i) FindModule(frames[i], path, sizeof(path));
    std::snprintf(line, sizeof(line), "%s+%#llx %.3f %d", path, 0x1234ull, 1.5, count);
    std::fputs("", stderr);
    CHECK(t_AllocationCount == before);
}
#endif

}  // namespace

int main(int argc, char** argv) {
    if (argc > 1 && std::strcmp(argv[1], "one-core") == 0) {
        const uint64_t all = GetProcessAffinity();
        CHECK(Thread::Current().SetAffinity(all & (~all + 1)) != 0);   // (a new thread has its starter's)
    }
#if defined(__GLIBC__)
    TestCrashReportAllocatesNothing();   // (first: nothing has asked for a backtrace yet)
#endif
    TestMutex();
    TestReaderWriterLock();
    TestConditionVariable();
    TestEvent();
    TestWaitListener();
    TestOnce();
    TestSleep();
    TestThread();
    TestFiber();
    TestMemory();
    TestFile();
    TestPaths();
    std::printf("test_host: all passed\n");
    return 0;
}
