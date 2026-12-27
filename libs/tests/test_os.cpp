// nn::os' multi-waits, timers, queues and events, over real threads
#include <algorithm>
#include <atomic>
#include <cstring>
#include <limits>
#include <memory>
#include <thread>

#include "nn/gs/gs_VideoFences.h"
#include "child_process.h"
#include "nn/os/os_ConditionVariable.h"
#include "nn/os/os_LightEvent.h"
#include "nn/os/os_MultiWait.h"
#include "nn/os/os_Random.h"
#include "nn/os/os_ReaderWriterLock.h"
#include "nn/os/os_Semaphore.h"
#include "nn/os/os_Thread.h"
#include "nn/os/os_Tick.h"
#include "nn/syncpt/syncpt_SyncPoint.h"
#include "src/os/os_ObjectState.h"
#include "test_harness.h"

using namespace nn::os;

namespace {

constexpr s64 kMillisecond = 1000000, kLong = 20000 * kMillisecond;

/// The holders and the objects of a multi-wait of one of each kind
struct Fixture {
    enum Index { Normal, System, Timer, Thread, Sema, NotEmpty, NotFull, Native, Count };

    EventType event;
    SystemEventType systemEvent;
    TimerEventType timer;
    SemaphoreType semaphore;
    MessageQueueType emptyQueue, fullQueue;
    MultiWaitType multiWait;
    MultiWaitHolderType holders[Count];

    explicit Fixture(EventClearMode clearMode) {
        InitializeEvent(&event, false, clearMode);
        CreateSystemEvent(&systemEvent, clearMode, false);
        InitializeTimerEvent(&timer, clearMode);
        InitializeSemaphore(&semaphore, 0, 4);
        InitializeMessageQueue(&emptyQueue, nullptr, 2);
        InitializeMessageQueue(&fullQueue, nullptr, 1);
        SendMessageQueue(&fullQueue, 7);
        InitializeMultiWait(&multiWait);
        InitializeMultiWaitHolder(&holders[Normal], &event);
        InitializeMultiWaitHolder(&holders[System], &systemEvent);
        InitializeMultiWaitHolder(&holders[Timer], &timer);
        InitializeMultiWaitHolder(&holders[Thread], reinterpret_cast<ThreadType*>(this));
        InitializeMultiWaitHolder(&holders[Sema], &semaphore);
        InitializeMultiWaitHolder(&holders[NotEmpty], &emptyQueue, MessageQueueWaitType_ForNotEmpty);
        InitializeMultiWaitHolder(&holders[NotFull], &fullQueue, MessageQueueWaitType_ForNotFull);
        InitializeMultiWaitHolder(&holders[Native], 5u);
        for (int i = 0; i < Count; ++i) {
            SetMultiWaitHolderUserData(&holders[i], static_cast<u64>(i) + 100);
            LinkMultiWaitHolder(&multiWait, &holders[i]);
        }
    }
    ~Fixture() {
        UnlinkAllMultiWaitHolder(&multiWait);
        FinalizeMultiWait(&multiWait);
        FinalizeMessageQueue(&emptyQueue);
        FinalizeMessageQueue(&fullQueue);
    }
    /// The change that makes the holder ready, and the one that takes it back
    void Set(int index) {
        u64 value;
        switch (index) {
        case Normal: return SignalEvent(&event);
        case System: return SignalSystemEvent(&systemEvent);
        case Timer: return StartOneShotTimerEvent(&timer, 2 * kMillisecond);
        case Sema: return ReleaseSemaphore(&semaphore);
        case NotEmpty: return SendMessageQueue(&emptyQueue, 1);
        case NotFull: return ReceiveMessageQueue(&value, &fullQueue);
        default: return;
        }
    }
    void Reset(int index) {
        u64 value;
        switch (index) {
        case Normal: return ClearEvent(&event);
        case System: return ClearSystemEvent(&systemEvent);
        case Timer: return StopTimerEvent(&timer), ClearTimerEvent(&timer);
        case Sema: NN_TEST_CHECK(TryAcquireSemaphore(&semaphore)); return;
        case NotEmpty: NN_TEST_CHECK(TryReceiveMessageQueue(&value, &emptyQueue) && value == 1); return;
        case NotFull: NN_TEST_CHECK(TrySendMessageQueue(&fullQueue, 7)); return;
        default: return;
        }
    }
};

/// Every kind of holder, set before the wait and while a thread sleeps in it
void TestHolders(EventClearMode clearMode) {
    auto pFixture = std::make_unique<Fixture>(clearMode);
    Fixture& f = *pFixture;
    NN_TEST_CHECK(TryWaitAny(&f.multiWait) == nullptr);
    const Tick start = GetSystemTick();
    NN_TEST_CHECK(TimedWaitAny(&f.multiWait, 3 * kMillisecond) == nullptr && ConvertToTimeSpan(GetSystemTick() - start) >= 3 * kMillisecond - 1000);
    for (const int index : {Fixture::Normal, Fixture::System, Fixture::Timer, Fixture::Sema, Fixture::NotEmpty, Fixture::NotFull}) {
        const bool isEvent = index == Fixture::Normal || index == Fixture::System;
        for (const bool isAsleep : {false, true}) {
            std::thread other;
            if (isAsleep) {
                other = std::thread([&] {
                    SleepThread(5 * kMillisecond);
                    f.Set(index);
                });
            } else {
                f.Set(index);
            }
            MultiWaitHolderType* pReady = isAsleep ? WaitAny(&f.multiWait) : TimedWaitAny(&f.multiWait, kLong);
            if (other.joinable()) other.join();
            NN_TEST_CHECK(pReady == &f.holders[index] && GetMultiWaitHolderUserData(pReady) == static_cast<u64>(index) + 100);
            // (the wait takes nothing, not even from an event that clears itself)
            NN_TEST_CHECK(TryWaitAny(&f.multiWait) == &f.holders[index]);
            if (index == Fixture::Normal) NN_TEST_CHECK(TryWaitEvent(&f.event));
            if (index == Fixture::System) NN_TEST_CHECK(TryWaitSystemEvent(&f.systemEvent));
            if (isEvent) NN_TEST_CHECK((TryWaitAny(&f.multiWait) == nullptr) == (clearMode == EventClearMode_AutoClear));
            f.Reset(index);
            NN_TEST_CHECK(TryWaitAny(&f.multiWait) == nullptr);
        }
    }
}

void TestLinks() {
    EventType events[12];
    MultiWaitHolderType holders[12];
    MultiWaitType a, b;
    InitializeMultiWait(&a), InitializeMultiWait(&b);
    for (int i = 0; i < 12; ++i) {
        InitializeEvent(&events[i], false, EventClearMode_ManualClear);
        InitializeMultiWaitHolder(&holders[i], &events[i]);
        LinkMultiWaitHolder(&a, &holders[i]);
    }
    SignalEvent(&events[11]), SignalEvent(&events[4]);
    NN_TEST_CHECK(WaitAny(&a) == &holders[4]);   // (the first in the order they were linked)
    UnlinkMultiWaitHolder(&holders[4]);
    UnlinkMultiWaitHolder(&holders[4]);
    NN_TEST_CHECK(WaitAny(&a) == &holders[11]);
    SignalEvent(&events[10]);
    NN_TEST_CHECK(WaitAny(&a) == &holders[10]);   // (the order stays)
    ClearEvent(&events[10]);
    MoveAllMultiWaitHolder(&b, &a);
    NN_TEST_CHECK(TryWaitAny(&a) == nullptr && WaitAny(&b) == &holders[11]);
    UnlinkAllMultiWaitHolder(&a);
    NN_TEST_CHECK(TryWaitAny(&b) == &holders[11]);
    InitializeEvent(&events[11], false, EventClearMode_ManualClear);   // (made again under its holder: watched by its address)
    std::thread other([&] {
        SleepThread(5 * kMillisecond);
        SignalEvent(&events[11]);
    });
    NN_TEST_CHECK(WaitAny(&b) == &holders[11]);
    other.join();
    UnlinkAllMultiWaitHolder(&b);
    std::thread linker([&] {   // (a ready holder linked while a thread waits)
        SleepThread(5 * kMillisecond);
        LinkMultiWaitHolder(&b, &holders[4]);
    });
    NN_TEST_CHECK(WaitAny(&b) == &holders[4]);
    linker.join();
    UnlinkMultiWaitHolder(&holders[4]);
    FinalizeMultiWaitHolder(&holders[4]);
    FinalizeMultiWait(&a), FinalizeMultiWait(&b);
}

/// A wake that finds nothing ready: the wait goes on, and to its time and no further
void TestIdleWakes() {
    EventType event;
    MultiWaitHolderType holder;
    MultiWaitType multiWait;
    InitializeEvent(&event, false, EventClearMode_ManualClear);
    InitializeMultiWait(&multiWait);
    InitializeMultiWaitHolder(&holder, &event);
    LinkMultiWaitHolder(&multiWait, &holder);
    const auto wakeIdly = [&] {
        for (int i = 0; i < 50; ++i) {
            detail::WakeHolders(reinterpret_cast<u64>(&event));
            SleepThread(kMillisecond / 5);
        }
    };

    std::atomic<MultiWaitHolderType*> pReturned{nullptr};
    std::atomic<bool> isBack{false};
    std::thread waiter([&] {
        pReturned = WaitAny(&multiWait);
        isBack = true;
    });
    while (detail::GetWaiterCount() == 0) YieldThread();
    wakeIdly();
    NN_TEST_CHECK(!isBack);
    SignalEvent(&event);
    waiter.join();
    NN_TEST_CHECK(pReturned == &holder);

    ClearEvent(&event);
    const Tick start = GetSystemTick();
    std::thread waker(wakeIdly);
    NN_TEST_CHECK(TimedWaitAny(&multiWait, 5 * kMillisecond) == nullptr && ConvertToTimeSpan(GetSystemTick() - start) >= 5 * kMillisecond - 1000);
    waker.join();
    UnlinkMultiWaitHolder(&holder);
    FinalizeMultiWait(&multiWait);
}

/// A thread that waits takes the holder of what was signalled first, though the signal is gone before the thread runs
void TestShortSignals() {
    EventType events[2];
    MultiWaitHolderType holders[3];
    MultiWaitType multiWait;
    InitializeMultiWait(&multiWait);
    for (int i = 0; i < 2; ++i) {
        InitializeEvent(&events[i], false, EventClearMode_ManualClear);
        InitializeMultiWaitHolder(&holders[i], &events[i]);
        LinkMultiWaitHolder(&multiWait, &holders[i]);
    }
    ThreadType* pThread = reinterpret_cast<ThreadType*>(&multiWait);   // (an address: no thread is there)
    InitializeMultiWaitHolder(&holders[2], pThread);
    LinkMultiWaitHolder(&multiWait, &holders[2]);
    const auto expect = [&](MultiWaitHolderType* pExpected, auto&& signal) {
        std::atomic<MultiWaitHolderType*> pReturned{nullptr};
        std::thread waiter([&] { pReturned = WaitAny(&multiWait); });
        while (detail::GetWaiterCount() == 0) YieldThread();
        signal();
        waiter.join();
        NN_TEST_CHECK(pReturned == pExpected && TryWaitAny(&multiWait) == nullptr);
    };
    expect(&holders[1], [&] {
        SignalEvent(&events[1]), ClearEvent(&events[1]);
        SignalEvent(&events[0]), ClearEvent(&events[0]);
    });
    // (as a thread's end does)
    expect(&holders[2], [&] { detail::NotifyHolders(reinterpret_cast<u64>(pThread), MultiWaitHolderType::Kind::Thread); });
    UnlinkAllMultiWaitHolder(&multiWait);
    FinalizeMultiWait(&multiWait);
}

void TestThreadLocal() {
    static std::atomic<u64> s_Sum, s_Calls;
    static TlsSlot other;
    TlsSlot last, sdk;
    const auto call = [](void (*pDestructor)(u64), u64 value) { pDestructor(value); };
    const auto add = [](u64 value) { s_Sum += value, ++s_Calls; };
    NN_TEST_CHECK(AllocateTlsSlot(&other, add) == 0 && SdkAllocateTlsSlot(&sdk, nullptr) == 0 && other.innerValue < 16 && sdk.innerValue == 31);
    // (a value that a destructor sets in a slot already done has a round of its own)
    NN_TEST_CHECK(AllocateTlsSlot(&last, [](u64 value) {
                      if (value != 0) SetTlsValue(other, value + 10);
                  }) == 0);
    std::thread([&] {
        SetTlsValue(last, 3), SetTlsValue(other, 5);
        detail::InvokeTlsDestructors(call);
        NN_TEST_CHECK(s_Sum == 5 + 13 && s_Calls == 2 && GetTlsValue(last) == 0 && GetTlsValue(other) == 0);
        detail::InvokeTlsDestructors(call);   // (a value of 0 too)
        NN_TEST_CHECK(s_Sum == 18 && s_Calls == 3);
    }).join();

    // A slot given out again is 0 in every thread that lives; those that ended are no matter
    SetTlsValue(other, 7);
    const u32 slot = other.innerValue;
    std::thread([&] {
        FreeTlsSlot(other);
        NN_TEST_CHECK(AllocateTlsSlot(&other, nullptr) == 0 && other.innerValue == slot);
    }).join();
    NN_TEST_CHECK(GetTlsValue(other) == 0);

    // The game's are 16, and the SDK keeps its own
    TlsSlot slots[17];
    int count = 0;
    while (count < 17 && AllocateTlsSlot(&slots[count], nullptr) == 0) ++count;
    TlsSlot another;
    NN_TEST_CHECK(count == 14 && SdkAllocateTlsSlot(&another, nullptr) == 0 && another.innerValue != sdk.innerValue);
    NN_TEST_CHECK(GetUsedTlsSlotCount() == 16);
    for (int i = 0; i < count; ++i) FreeTlsSlot(slots[i]);
    NN_TEST_CHECK(GetUsedTlsSlotCount() == 2);
    TlsSlot sdkSlots[13];   // (15 with the two above, from the last down: 16 is nobody's)
    u32 least = 32;
    for (TlsSlot& slot : sdkSlots) {
        NN_TEST_CHECK(SdkAllocateTlsSlot(&slot, nullptr) == 0);
        least = std::min(least, slot.innerValue);
    }
    NN_TEST_CHECK(least == 17);
    const ChildEnd end = RunInChild([] {
        TlsSlot slot;
        SdkAllocateTlsSlot(&slot, nullptr);
    });
    NN_TEST_CHECK(!end.HasExited(0) && end.HasSaid("all of the SDK's slots are taken"));
    for (const TlsSlot slot : sdkSlots) FreeTlsSlot(slot);
    for (const TlsSlot used : {another, sdk, other, last}) FreeTlsSlot(used);
}

/// The SDK's own code reads a holder's user data at its place, and the objects are no larger than the SDK's
void TestLayouts() {
    struct {
        MultiWaitType multiWait;
        MultiWaitHolderType holder;
        u64 after = 0x55;
    } objects;
    EventType event;
    InitializeMultiWait(&objects.multiWait);
    InitializeMultiWaitHolder(&objects.holder, &event);
    SetMultiWaitHolderUserData(&objects.holder, 0x1234);
    LinkMultiWaitHolder(&objects.multiWait, &objects.holder);
    u64 words[8];
    std::memcpy(words, &objects.holder, sizeof(words));
    NN_TEST_CHECK(words[6] == reinterpret_cast<u64>(&event) && words[7] == 0x1234 && GetMultiWaitHolderUserData(&objects.holder) == 0x1234 && objects.after == 0x55);
    UnlinkMultiWaitHolder(&objects.holder);
    FinalizeMultiWait(&objects.multiWait);
}

/// A wait of the longest time span waits: its end does not wrap round to the past
void TestLongestTimeouts() {
    constexpr s64 kLongest = std::numeric_limits<s64>::max();
    EventType event;
    InitializeEvent(&event, false, EventClearMode_ManualClear);
    MultiWaitType multiWait;
    MultiWaitHolderType holder;
    InitializeMultiWait(&multiWait);
    InitializeMultiWaitHolder(&holder, &event);
    LinkMultiWaitHolder(&multiWait, &holder);
    MutexType mutex;
    ConditionVariableType condition;
    InitializeMutex(&mutex, false, 0);
    InitializeConditionVariable(&condition);
    LightMessageQueueType queue;
    InitializeLightMessageQueue(&queue, nullptr, 1);
    std::atomic<int> back{0};
    std::thread waiters[] = {
        std::thread([&] { NN_TEST_CHECK(TimedWaitEvent(&event, kLongest)), ++back; }),
        std::thread([&] { NN_TEST_CHECK(TimedWaitAny(&multiWait, kLongest) == &holder), ++back; }),
        std::thread([&] {
            LockMutex(&mutex);
            NN_TEST_CHECK(TimedWaitConditionVariable(&condition, &mutex, kLongest) == ConditionVariableStatus_NoTimeout), ++back;
            UnlockMutex(&mutex);
        }),
        std::thread([&] {
            u64 value = 0;
            NN_TEST_CHECK(TimedPeekLightMessageQueue(&value, &queue, kLongest) && value == 9), ++back;
        }),
    };
    SleepThread(50 * kMillisecond);
    NN_TEST_CHECK(back == 0);
    SignalEvent(&event);
    SendLightMessageQueue(&queue, 9);
    while (back != 4) {   // (the condition: until its waiter was there)
        BroadcastConditionVariable(&condition);
        YieldThread();
    }
    for (std::thread& waiter : waiters) waiter.join();
    UnlinkMultiWaitHolder(&holder);
    FinalizeMultiWait(&multiWait);
    FinalizeLightMessageQueue(&queue);
}

/// A signal that is cleared at once ends the waits that were there, on an event that keeps its signal
void TestClearedSignals() {
    constexpr int kThreads = 3, kRounds = 300;
    EventType event;
    InitializeEvent(&event, false, EventClearMode_ManualClear);
    for (int round = 0; round < kRounds; ++round) {
        std::atomic<int> back{0};
        std::thread waiters[kThreads];
        for (int i = 0; i < kThreads; ++i) {
            waiters[i] = std::thread([&, i] {
                if (i == 0) NN_TEST_CHECK(TimedWaitEvent(&event, kLong));
                else WaitEvent(&event);
                ++back;
            });
        }
        // (they may not wait yet: a signal before a wait is not for it)
        while (back != kThreads) {
            SignalEvent(&event), ClearEvent(&event);
            SleepThread(kMillisecond / 20);
        }
        for (std::thread& waiter : waiters) waiter.join();
        NN_TEST_CHECK(!TryWaitEvent(&event));
    }

    // One signal for three that sleep
    std::atomic<int> back{0};
    std::thread waiters[kThreads];
    for (std::thread& waiter : waiters) waiter = std::thread([&] { NN_TEST_CHECK(TimedWaitEvent(&event, 2000 * kMillisecond)), ++back; });
    while (detail::GetSleeperCount(event) != kThreads) YieldThread();
    SignalEvent(&event), ClearEvent(&event);
    for (std::thread& waiter : waiters) waiter.join();
    NN_TEST_CHECK(back == kThreads);
}

template <typename T>
void TestSemaphore(void (*initialize)(T*, s32, s32), void (*release)(T*), bool (*tryAcquire)(T*), bool (*timedAcquire)(T*, s64), s32 (*getCount)(const T*)) {
    T semaphore;
    initialize(&semaphore, 1, 2);
    NN_TEST_CHECK(getCount(&semaphore) == 1 && timedAcquire(&semaphore, 0) && getCount(&semaphore) == 0);
    NN_TEST_CHECK(!tryAcquire(&semaphore) && !timedAcquire(&semaphore, 0) && !timedAcquire(&semaphore, -5) && !timedAcquire(&semaphore, kMillisecond));
    std::thread other([&] { NN_TEST_CHECK(timedAcquire(&semaphore, std::numeric_limits<s64>::max())); });
    SleepThread(kMillisecond);
    release(&semaphore);
    other.join();
    NN_TEST_CHECK(getCount(&semaphore) == 0);
}
void TestSemaphores() {
    TestSemaphore<SemaphoreType>(InitializeSemaphore, ReleaseSemaphore, TryAcquireSemaphore, TimedAcquireSemaphore, GetCurrentSemaphoreCount);
    TestSemaphore<LightSemaphoreType>(InitializeLightSemaphore, ReleaseLightSemaphore, TryAcquireLightSemaphore, TimedAcquireLightSemaphore,
                                      GetCurrentLightSemaphoreCount);
}

/// The two queues' functions under one name
#define QUEUE_NAMES(kind)                                                                                                                     \
    bool TimedSend(kind##Type* pQueue, u64 data, s64 timeout) { return TimedSend##kind(pQueue, data, timeout); }                              \
    bool TimedJam(kind##Type* pQueue, u64 data, s64 timeout) { return TimedJam##kind(pQueue, data, timeout); }                                \
    bool TimedReceive(u64* pOut, kind##Type* pQueue, s64 timeout) { return TimedReceive##kind(pOut, pQueue, timeout); }                       \
    bool TimedPeek(u64* pOut, const kind##Type* pQueue, s64 timeout) { return TimedPeek##kind(pOut, pQueue, timeout); }                       \
    void Peek(u64* pOut, const kind##Type* pQueue) { Peek##kind(pOut, pQueue); }
QUEUE_NAMES(MessageQueue)
QUEUE_NAMES(LightMessageQueue)
#undef QUEUE_NAMES
template <typename T>
void TestTimedQueue(T* pQueue) {
    u64 value = 0;
    NN_TEST_CHECK(!TimedReceive(&value, pQueue, kMillisecond) && !TimedPeek(&value, pQueue, 0));
    NN_TEST_CHECK(TimedSend(pQueue, 1, 0) && TimedJam(pQueue, 2, kMillisecond));
    NN_TEST_CHECK(!TimedSend(pQueue, 3, kMillisecond) && !TimedJam(pQueue, 3, -1));   // (full)
    Peek(&value, pQueue);
    NN_TEST_CHECK(value == 2 && TimedPeek(&value, pQueue, kLong) && value == 2);
    std::thread other([&] { NN_TEST_CHECK(TimedSend(pQueue, 4, std::numeric_limits<s64>::max())); });
    for (const u64 expected : {2, 1, 4}) NN_TEST_CHECK(TimedReceive(&value, pQueue, kLong) && value == expected);
    other.join();
}
void TestTimedQueues() {
    MessageQueueType queue;
    InitializeMessageQueue(&queue, nullptr, 2);
    TestTimedQueue(&queue);
    FinalizeMessageQueue(&queue);
    LightMessageQueueType light;
    InitializeLightMessageQueue(&light, nullptr, 2);
    TestTimedQueue(&light);
    FinalizeLightMessageQueue(&light);
}

void TestReadLockHeld() {
    ReaderWriterLockType lock;
    InitializeReaderWriterLock(&lock);
    NN_TEST_CHECK(!IsReadLockHeld(&lock));
    AcquireReadLock(&lock);
    std::thread([&] { NN_TEST_CHECK(IsReadLockHeld(&lock) && !IsReaderWriterLockOwnerThread(&lock)); }).join();
    ReleaseReadLock(&lock);
    AcquireWriteLock(&lock);
    NN_TEST_CHECK(!IsReadLockHeld(&lock) && IsReaderWriterLockOwnerThread(&lock));
    AcquireReadLock(&lock);   // (the writer may)
    NN_TEST_CHECK(IsReadLockHeld(&lock));
    ReleaseReadLock(&lock);
    ReleaseWriteLock(&lock);
    ThreadType* pOwner = nullptr;
    NN_TEST_CHECK(!IsReadLockHeld(&lock) && GetReaderWriterLockOwnerThread(&pOwner, &lock) == detail::kResultNotOwned);
}

/// Signals from many threads against one that waits: none is lost
void TestManySignals() {
    constexpr int kThreads = 4, kEach = 5000;
    SemaphoreType semaphores[kThreads];
    MultiWaitHolderType holders[kThreads];
    MultiWaitType multiWait;
    InitializeMultiWait(&multiWait);
    std::thread threads[kThreads];
    for (int i = 0; i < kThreads; ++i) {
        InitializeSemaphore(&semaphores[i], 0, 1 << 30);
        InitializeMultiWaitHolder(&holders[i], &semaphores[i]);
        LinkMultiWaitHolder(&multiWait, &holders[i]);
    }
    for (int i = 0; i < kThreads; ++i) {
        threads[i] = std::thread([&, i] {
            for (int k = 0; k < kEach; ++k) ReleaseSemaphore(&semaphores[i]);
        });
    }
    int taken = 0;
    while (taken < kThreads * kEach) {
        MultiWaitHolderType* pReady = TimedWaitAny(&multiWait, kLong);
        if (!pReady) break;
        while (TryAcquireSemaphore(&semaphores[pReady - holders])) ++taken;
    }
    NN_TEST_CHECK(taken == kThreads * kEach);
    for (std::thread& thread : threads) thread.join();
    UnlinkAllMultiWaitHolder(&multiWait);
    FinalizeMultiWait(&multiWait);
}

void TestMutex() {
    // (threads count under shared mutexes, which half of the time they lock twice)
    constexpr int kThreads = 8, kRounds = 50000, kMutexes = 4;
    MutexType mutexes[kMutexes];
    s64 counters[kMutexes] = {};
    for (MutexType& mutex : mutexes) InitializeMutex(&mutex, true, 0);
    std::thread threads[kThreads];
    for (int t = 0; t < kThreads; ++t) {
        threads[t] = std::thread([&, t] {
            u32 random = static_cast<u32>(t + 1) * 2654435761u;
            for (int i = 0; i < kRounds; ++i) {
                random = random * 1103515245u + 12345u;
                const u32 k = (random >> 8) % kMutexes;
                const bool isTwice = (random & 0x10000) != 0;
                LockMutex(&mutexes[k]);
                if (isTwice) LockMutex(&mutexes[k]);
                ++counters[k];
                if (isTwice) UnlockMutex(&mutexes[k]);
                UnlockMutex(&mutexes[k]);
            }
        });
    }
    for (std::thread& thread : threads) thread.join();
    s64 total = 0;
    for (const s64 counter : counters) total += counter;
    NN_TEST_CHECK(total == s64{kThreads} * kRounds);
    for (const MutexType& mutex : mutexes) NN_TEST_CHECK(detail::GetState(mutex).state == 0 && detail::GetState(mutex).owner == 0);

    // (sleepers: the word says so, and one unlock after the other lets each in)
    MutexType& mutex = mutexes[0];
    LockMutex(&mutex);
    int slept = 0;
    std::thread sleepers[4];
    for (std::thread& sleeper : sleepers) {
        sleeper = std::thread([&] {
            LockMutex(&mutex);
            ++slept;
            UnlockMutex(&mutex);
        });
    }
    while (detail::GetState(mutex).state != 2) SleepThread(kMillisecond);
    UnlockMutex(&mutex);
    for (std::thread& sleeper : sleepers) sleeper.join();
    NN_TEST_CHECK(slept == 4 && detail::GetState(mutex).state == 0);

    // (a count past 11 bits; another thread can neither take it nor give it up)
    const auto tryFromAnother = [&] {
        bool isTaken = false;
        std::thread([&] {
            isTaken = TryLockMutex(&mutex);
            if (isTaken) UnlockMutex(&mutex);
            UnlockMutex(&mutex);
        }).join();
        return isTaken;
    };
    for (int i = 0; i < 3000; ++i) LockMutex(&mutex);
    for (int i = 0; i < 2999; ++i) UnlockMutex(&mutex);
    NN_TEST_CHECK(detail::GetState(mutex).count == 1 && !tryFromAnother() && IsMutexLockedByCurrentThread(&mutex));
    UnlockMutex(&mutex);
    NN_TEST_CHECK(detail::GetState(mutex).state == 0 && tryFromAnother());

    for (int i = 0; i < 3; ++i) LockMutex(&mutex);
    const u32 count = detail::ReleaseAll(&mutex);
    NN_TEST_CHECK(count == 3 && tryFromAnother());
    detail::Relock(&mutex, count);
    for (int i = 0; i < 2; ++i) UnlockMutex(&mutex);
    NN_TEST_CHECK(IsMutexLockedByCurrentThread(&mutex));
    UnlockMutex(&mutex);
    NN_TEST_CHECK(detail::GetState(mutex).state == 0);
}

void TestTimers() {
    TimerEventType timer;
    InitializeTimerEvent(&timer, EventClearMode_AutoClear);
    NN_TEST_CHECK(!TryWaitTimerEvent(&timer));
    StartOneShotTimerEvent(&timer, kLong);
    NN_TEST_CHECK(!TryWaitTimerEvent(&timer));
    SignalTimerEvent(&timer);
    NN_TEST_CHECK(TryWaitTimerEvent(&timer) && !TryWaitTimerEvent(&timer));
    const Tick start = GetSystemTick();
    StartPeriodicTimerEvent(&timer, 2 * kMillisecond, 2 * kMillisecond);
    WaitTimerEvent(&timer), WaitTimerEvent(&timer);
    NN_TEST_CHECK(ConvertToTimeSpan(GetSystemTick() - start) >= 4 * kMillisecond - 1000);
    // (a clear and a signal are the signal's: the timer goes on)
    ClearTimerEvent(&timer);
    WaitTimerEvent(&timer);
    SignalTimerEvent(&timer);
    WaitTimerEvent(&timer), WaitTimerEvent(&timer);
    NN_TEST_CHECK(ConvertToTimeSpan(GetSystemTick() - start) >= 8 * kMillisecond - 1000);
    StopTimerEvent(&timer), ClearTimerEvent(&timer);
    SleepThread(3 * kMillisecond);
    NN_TEST_CHECK(!TryWaitTimerEvent(&timer));

    // (one that keeps its signal: until it is cleared, then again a period later)
    InitializeTimerEvent(&timer, EventClearMode_ManualClear);
    StartPeriodicTimerEvent(&timer, kMillisecond, 100 * kMillisecond);
    WaitTimerEvent(&timer), WaitTimerEvent(&timer);
    NN_TEST_CHECK(TryWaitTimerEvent(&timer) && TryWaitTimerEvent(&timer));
    ClearTimerEvent(&timer);
    WaitTimerEvent(&timer);
    NN_TEST_CHECK(TryWaitTimerEvent(&timer));

    // (started while a thread waits on it)
    InitializeTimerEvent(&timer, EventClearMode_AutoClear);
    std::thread starter([&] {
        SleepThread(2 * kMillisecond);
        StartOneShotTimerEvent(&timer, 2 * kMillisecond);
    });
    WaitTimerEvent(&timer);
    starter.join();
    NN_TEST_CHECK(!TryWaitTimerEvent(&timer));
    FinalizeTimerEvent(&timer);
}

void TestWaits() {
    EventType event;
    InitializeEvent(&event, false, EventClearMode_AutoClear);
    NN_TEST_CHECK(!TimedWaitEvent(&event, 0) && !TimedWaitEvent(&event, -5) && !TimedWaitEvent(&event, kMillisecond));
    SignalEvent(&event);
    NN_TEST_CHECK(TimedWaitEvent(&event, 0) && !TryWaitEvent(&event));
    LightEventType light;
    InitializeLightEvent(&light, true, EventClearMode_ManualClear);
    WaitLightEvent(&light);
    NN_TEST_CHECK(TimedWaitLightEvent(&light, kMillisecond) && TryWaitLightEvent(&light));

    MessageQueueType queue;
    InitializeMessageQueue(&queue, nullptr, 2);
    SendMessageQueue(&queue, 1), JamMessageQueue(&queue, 2);
    NN_TEST_CHECK(!TryJamMessageQueue(&queue, 3) && !TrySendMessageQueue(&queue, 3));
    u64 first = 0, second = 0, third = 9;
    ReceiveMessageQueue(&first, &queue);
    NN_TEST_CHECK(TryReceiveMessageQueue(&second, &queue) && !TryReceiveMessageQueue(&third, &queue) && first == 2 && second == 1 && third == 9);
    FinalizeMessageQueue(&queue);

    MutexType mutex;
    ConditionVariableType condition;
    InitializeMutex(&mutex, true, 0);
    InitializeConditionVariable(&condition);
    LockMutex(&mutex), LockMutex(&mutex);
    NN_TEST_CHECK(TimedWaitConditionVariable(&condition, &mutex, kMillisecond) == ConditionVariableStatus_Timeout);
    std::thread other([&] {   // (the wait gives up a mutex that is locked twice)
        LockMutex(&mutex);
        SignalConditionVariable(&condition);
        UnlockMutex(&mutex);
    });
    NN_TEST_CHECK(TimedWaitConditionVariable(&condition, &mutex, kLong) == ConditionVariableStatus_NoTimeout);
    other.join();
    UnlockMutex(&mutex);
    NN_TEST_CHECK(IsMutexLockedByCurrentThread(&mutex));
    UnlockMutex(&mutex);
    NN_TEST_CHECK(!IsMutexLockedByCurrentThread(&mutex));

    ReaderWriterLockType lock;
    InitializeReaderWriterLock(&lock);
    NN_TEST_CHECK(TryAcquireReadLock(&lock) && TryAcquireReadLock(&lock) && !TryAcquireWriteLock(&lock));
    ReleaseReadLock(&lock), ReleaseReadLock(&lock);
    NN_TEST_CHECK(TryAcquireWriteLock(&lock));
    ReleaseWriteLock(&lock);

    u8 bytes[2][16] = {};
    GenerateRandomBytes(bytes[0], 16), GenerateRandomBytes(bytes[1], 16);
    NN_TEST_CHECK(std::memcmp(bytes[0], bytes[1], 16) != 0);
}

/// A signalled thread has the mutex before any that asks for it after the signaller's unlock, as in the SDK's kernel
void TestHandOver() {
    MutexType mutex;
    ConditionVariableType condition;
    InitializeMutex(&mutex, true, 0);
    InitializeConditionVariable(&condition);
    constexpr int kRounds = 2000;
    int waits = 0, turns = 0, early = 0;
    std::thread waiter([&] {
        LockMutex(&mutex), LockMutex(&mutex);
        while (turns < kRounds) {
            ++waits;
            WaitConditionVariable(&condition, &mutex);
            ++turns;
        }
        UnlockMutex(&mutex), UnlockMutex(&mutex);
    });
    for (int round = 0; round < kRounds; ++round) {
        for (;;) {   // (until it waits)
            LockMutex(&mutex);
            if (waits == round + 1) break;
            UnlockMutex(&mutex);
        }
        SignalConditionVariable(&condition);
        UnlockMutex(&mutex);
        LockMutex(&mutex);
        early += turns != round + 1;
        while (turns != round + 1) UnlockMutex(&mutex), SleepThread(0), LockMutex(&mutex);
        UnlockMutex(&mutex);
    }
    waiter.join();
    NN_TEST_CHECK(early == 0 && detail::GetState(mutex).state == 0);

    // (all of them, and one that asks for the mutex meanwhile; then a wait whose time is up)
    constexpr int kWaiters = 4;
    std::thread waiters[kWaiters];
    int waiting = 0, back = 0;
    for (std::thread& thread : waiters) {
        thread = std::thread([&] {
            LockMutex(&mutex);
            ++waiting;
            NN_TEST_CHECK(TimedWaitConditionVariable(&condition, &mutex, kLong) == ConditionVariableStatus_NoTimeout);
            ++back;
            UnlockMutex(&mutex);
        });
    }
    for (bool isWaiting = false; !isWaiting;) {
        LockMutex(&mutex);
        isWaiting = waiting == kWaiters;
        if (isWaiting) BroadcastConditionVariable(&condition);
        UnlockMutex(&mutex);
    }
    LockMutex(&mutex);
    NN_TEST_CHECK(back == kWaiters);
    NN_TEST_CHECK(TimedWaitConditionVariable(&condition, &mutex, kMillisecond) == ConditionVariableStatus_Timeout);
    NN_TEST_CHECK(IsMutexLockedByCurrentThread(&mutex));
    UnlockMutex(&mutex);
    for (std::thread& thread : waiters) thread.join();
    NN_TEST_CHECK(detail::GetState(mutex).state == 0);
}

/// movie::detail::VideoDecoderEventManager's thread and its last calls: a flush (Pause, Resume), then Stop, which keeps the
/// mutex while the thread is joined
void TestMovieStop() {
    for (int round = 0; round < 500; ++round) {
        MutexType mutex;
        ConditionVariableType condition;
        SemaphoreType pause;
        EventType stop;
        MultiWaitType multiWait;
        MultiWaitHolderType stopHolder, pauseHolder;
        InitializeMutex(&mutex, true, 0);
        InitializeConditionVariable(&condition);
        InitializeSemaphore(&pause, 0, 0x100);
        InitializeEvent(&stop, false, EventClearMode_ManualClear);
        InitializeMultiWait(&multiWait);
        InitializeMultiWaitHolder(&stopHolder, &stop);
        InitializeMultiWaitHolder(&pauseHolder, &pause);
        LinkMultiWaitHolder(&multiWait, &stopHolder);
        LinkMultiWaitHolder(&multiWait, &pauseHolder);
        std::atomic<bool> isRunning{false};
        std::thread loop([&] {
            LockMutex(&mutex);
            isRunning = true;
            while (WaitAny(&multiWait) != &stopHolder) WaitConditionVariable(&condition, &mutex);
            UnlockMutex(&mutex);
        });
        while (!isRunning) SleepThread(0);
        for (int i = 0; i < 2; ++i) {
            ReleaseSemaphore(&pause);
            LockMutex(&mutex);
            AcquireSemaphore(&pause);
            SignalConditionVariable(&condition);
            UnlockMutex(&mutex);
        }
        SignalEvent(&stop);
        LockMutex(&mutex);
        loop.join();
        UnlockMutex(&mutex);
        UnlinkAllMultiWaitHolder(&multiWait);
        FinalizeMultiWait(&multiWait);
    }
}

/// The video decoders' fences, as native syncs and as sync point events
void TestVideoFences() {
    namespace sdk = nn::syncpt::sdk;
    nn::gs::VideoFences& fences = nn::gs::GetVideoFences();
    const nn::gs::NativeSyncHandle none{}, first = fences.Give(), second = fences.Give(), third = fences.Give();
    NN_TEST_CHECK(nn::gs::TryWaitNativeSync(none) && !nn::gs::TryWaitNativeSync(first) && !nn::gs::TimedWaitNativeSync(first, kMillisecond));
    NN_TEST_CHECK(sdk::TryWaitSyncPoint(none) && !sdk::TryWaitSyncPoint(first) && !sdk::TimedWaitSyncPoint(first, kMillisecond));
    const nn::gs::NativeSyncHandle awaited = fences.Give();
    std::thread waiter([&] { NN_TEST_CHECK(nn::gs::TimedWaitNativeSync(awaited, std::numeric_limits<s64>::max())); });
    SleepThread(5 * kMillisecond);
    fences.Reach(awaited);
    waiter.join();
    // (a handle is two words: nothing before or after it is written, and a conversion keeps both)
    const nn::gs::NativeSyncHandle converted = sdk::MakeNativeSyncHandleFromSyncPointHandle({first.value, 7});
    NN_TEST_CHECK(converted.value == first.value && converted.reserved == 7 && nn::gs::TryWaitNativeSync(sdk::MakeSyncPointHandleFromNvRmFence(1, 2)));
    sdk::SyncPointEventType events[3];
    for (sdk::SyncPointEventType& event : events) sdk::CreateSyncPointEvent(&event);
    MultiWaitType multiWait;
    MultiWaitHolderType holder;
    InitializeMultiWait(&multiWait);
    sdk::InitializeMultiWaitHolder(&holder, &events[1]);
    LinkMultiWaitHolder(&multiWait, &holder);
    sdk::RequestSyncPointEvent(&events[0], none);
    sdk::RequestSyncPointEvent(&events[1], second);
    sdk::RequestSyncPointEvent(&events[2], third);
    NN_TEST_CHECK(TryWaitSystemEvent(&events[0].event) && sdk::TryWaitSyncPointEvent(&events[0]));
    NN_TEST_CHECK(!sdk::TryWaitSyncPointEvent(&events[1]) && TryWaitAny(&multiWait) == nullptr);
    fences.Reach(second);   // (another decoder's: the first stays)
    NN_TEST_CHECK(!nn::gs::TryWaitNativeSync(first) && nn::gs::TryWaitNativeSync(second) && !nn::gs::TryWaitNativeSync(third));
    NN_TEST_CHECK(WaitAny(&multiWait) == &holder && sdk::TryWaitSyncPointEvent(&events[1]) && !TryWaitSystemEvent(&events[2].event));
    sdk::CancelSyncPointEvent(&events[2]);
    fences.Reach(third), fences.Reach(first);
    NN_TEST_CHECK(sdk::TryWaitSyncPointEvent(&events[2]) && !TryWaitSystemEvent(&events[2].event));
    sdk::RequestSyncPointEvent(&events[2], third);
    NN_TEST_CHECK(TryWaitSystemEvent(&events[2].event));

    // An event that was cancelled or destroyed stays as it is, also when its fence is reached meanwhile
    std::atomic<u64> given{0};
    std::atomic<bool> isDone{false};
    std::thread decoder([&] {
        while (!isDone) {
            if (const u64 fence = given.exchange(0)) fences.Reach({fence, 0});
        }
    });
    int late = 0;
    for (int i = 0; i < 20000; ++i) {
        const nn::gs::NativeSyncHandle fence = fences.Give();
        sdk::RequestSyncPointEvent(&events[2], fence);
        if (const u64 old = given.exchange(fence.value)) fences.Reach({old, 0});   // (the other thread did not get to it)
        for (int spin = 0; spin < i % 200; ++spin) fences.IsWaiting(&events[0].event);
        sdk::CancelSyncPointEvent(&events[2]);
        for (int spin = 0; spin < 50; ++spin) late += TryWaitSystemEvent(&events[2].event);
    }
    isDone = true;
    decoder.join();
    const nn::gs::NativeSyncHandle last = fences.Give();
    sdk::RequestSyncPointEvent(&events[2], last);
    sdk::DestroySyncPointEvent(&events[2]);
    std::memset(&events[2], 0, sizeof(events[2]));
    fences.Reach(last);
    const sdk::SyncPointEventType gone{};
    NN_TEST_CHECK(late == 0 && std::memcmp(&events[2], &gone, sizeof(gone)) == 0);
    UnlinkAllMultiWaitHolder(&multiWait);
    FinalizeMultiWait(&multiWait);
}

}  // namespace

int main() {
    TestHolders(EventClearMode_ManualClear);
    TestHolders(EventClearMode_AutoClear);
    TestLinks();
    TestIdleWakes();
    TestShortSignals();
    TestThreadLocal();
    TestLayouts();
    TestLongestTimeouts();
    TestClearedSignals();
    TestSemaphores();
    TestTimedQueues();
    TestReadLockHeld();
    TestManySignals();
    TestMutex();
    TestTimers();
    TestWaits();
    TestHandOver();
    TestMovieStop();
    TestVideoFences();
    return nn::test::g_Failures == 0 ? 0 : 1;
}
