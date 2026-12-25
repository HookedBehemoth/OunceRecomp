#include "guest/guest_Kernel.h"

#include <algorithm>
#include <atomic>
#include <cstring>
#include <immintrin.h>

#include "host/host_Clock.h"
#include "host/host_Log.h"
#include "host/host_Mutex.h"
#include "ounce/ounce_SettingKeys.h"

namespace guest {

namespace {

constexpr uint32_t kHasWaiters = 0x40000000;

/// A word of the guest's, which lifted code changes at any time with exclusives (compare-and-swap here): one the kernel
/// changes too needs a compare-and-swap here as well
template <typename T>
std::atomic_ref<T> Word(void* pWord) {
    return std::atomic_ref<T>(*static_cast<T*>(pWord));
}
uint32_t Read(uint32_t* pWord) { return Word<uint32_t>(pWord).load(); }
bool Exchange(uint32_t* pWord, uint32_t expected, uint32_t value) { return Word<uint32_t>(pWord).compare_exchange_strong(expected, value); }

enum class WaitKind : uint8_t { Mutex, Key, Address };

struct Waiter {
    Thread* pThread;
    WaitKind kind;
    void* pWaitedOn;     ///< the mutex, the key or the address
    uint32_t* pMutex;    ///< (Mutex, Key) the mutex it wants
    uint32_t tag;        ///< (Mutex, Key) what the mutex word becomes when it gets it
};

/// The waiting threads, oldest first. Under its lock
class WaiterTable {
public:
    host::Mutex mutex;

    int GetCount() const { return m_Count; }
    Waiter& operator[](int i) { return m_Waiters[i]; }

    void Add(const Waiter& waiter) {
        if (m_Count == kCapacity) host::Fatal("kernel: too many waiters");
        m_Waiters[m_Count++] = waiter;
    }
    Waiter Take(int i) {
        const Waiter waiter = m_Waiters[i];
        std::memmove(&m_Waiters[i], &m_Waiters[i + 1], static_cast<size_t>(m_Count - i - 1) * sizeof(Waiter));
        --m_Count;
        return waiter;
    }
    /// The waiter to wake next, -1 none: the lowest priority value, then the oldest
    int FindBest(WaitKind kind, const void* pWaitedOn) const {
        int best = -1;
        for (int i = 0; i < m_Count; ++i) {
            if (!IsOn(i, kind, pWaitedOn)) continue;
            if (best < 0 || m_Waiters[i].pThread->GetPriority() < m_Waiters[best].pThread->GetPriority()) best = i;
        }
        return best;
    }
    int CountOn(WaitKind kind, const void* pWaitedOn) const {
        int count = 0;
        for (int i = 0; i < m_Count; ++i) count += IsOn(i, kind, pWaitedOn);
        return count;
    }
    int Find(const Thread* pThread) const {
        for (int i = 0; i < m_Count; ++i) {
            if (m_Waiters[i].pThread == pThread) return i;
        }
        return -1;
    }

private:
    static constexpr int kCapacity = 1024;

    bool IsOn(int i, WaitKind kind, const void* pWaitedOn) const { return m_Waiters[i].kind == kind && m_Waiters[i].pWaitedOn == pWaitedOn; }

    Waiter m_Waiters[kCapacity] = {};
    int m_Count = 0;
};
constinit WaiterTable s_Table;

/// Hands a held mutex to its next waiter, or frees it. Under the table's lock
void ReleaseMutex(uint32_t* pMutex) {
    const int best = s_Table.FindBest(WaitKind::Mutex, pMutex);
    if (best < 0) {
        Word<uint32_t>(pMutex).store(0);
        return;
    }
    const Waiter waiter = s_Table.Take(best);
    const bool hasMore = s_Table.CountOn(WaitKind::Mutex, pMutex) != 0;
    Word<uint32_t>(pMutex).store(waiter.tag | (hasMore ? kHasWaiters : 0));
    waiter.pThread->Wake();
}

/// Spins before the thread sleeps, as long as threads.spin_us says: true once the mutex is no longer `held`. A mutex whose
/// last four spins were for nothing is spun on once in 32 asks
bool SpinForRelease(uint32_t* pMutex, uint32_t held) {
    static const int64_t s_LimitNs = host::GetSettings().Get(ounce::setting::SPIN_US) * 1000;
    static constinit std::atomic<int> s_Misses[256]{}, s_Tries[256]{};
    const uint64_t address = reinterpret_cast<uint64_t>(pMutex);
    const size_t slot = (address >> 3 ^ address >> 11) & 255;
    const int misses = s_Misses[slot].load(std::memory_order_relaxed);
    if (s_LimitNs <= 0 || (misses >= 4 && ((s_Tries[slot].fetch_add(1, std::memory_order_relaxed) + 1) & 31) != 0)) return false;
    const int64_t end = host::NowNs() + s_LimitNs;
    for (;;) {
        for (int i = 0; i < 16; ++i) {
            if (Read(pMutex) != held) {
                s_Misses[slot].store(0, std::memory_order_relaxed);
                return true;
            }
            _mm_pause();
        }
        if (host::NowNs() < end) continue;
        if (misses < 4) s_Misses[slot].store(misses + 1, std::memory_order_relaxed);
        return false;
    }
}

/// A timed wait that is on the table: true once woken. False: the time was up, and it is off the table. A signal that came
/// between the two has taken it off, and its wake-up is on the way
bool WaitOnTable(Thread* pSelf, WaitKind kind, int64_t timeoutNs) {
    if (pSelf->WaitForWake(timeoutNs)) return true;
    {
        const host::ScopedLock lock(s_Table.mutex);
        const int i = s_Table.Find(pSelf);
        if (i >= 0 && s_Table[i].kind == kind) {
            s_Table.Take(i);
            return false;
        }
    }
    pSelf->WaitForWake(host::kForever);
    return true;
}

}  // namespace

KernelResult ArbitrateLock(ThreadHandle holder, uint32_t* pMutex, ThreadHandle self) {
    Thread* pSelf = Thread::Current();
    const uint32_t held = static_cast<uint32_t>(holder) | kHasWaiters;
    if (SpinForRelease(pMutex, held)) return KernelResult::Success;
    {
        const host::ScopedLock lock(s_Table.mutex);
        if (Read(pMutex) != held) return KernelResult::Success;   // (released meanwhile: user mode tries again)
        s_Table.Add({pSelf, WaitKind::Mutex, pMutex, pMutex, static_cast<uint32_t>(self)});
    }
    pSelf->WaitForWake(host::kForever);   // (ReleaseMutex has made this thread the holder)
    return KernelResult::Success;
}

KernelResult ArbitrateUnlock(uint32_t* pMutex) {
    const host::ScopedLock lock(s_Table.mutex);
    ReleaseMutex(pMutex);
    return KernelResult::Success;
}

KernelResult WaitProcessWideKey(uint32_t* pMutex, uint32_t* pKey, ThreadHandle self, int64_t timeoutNs) {
    Thread* pSelf = Thread::Current();
    {
        const host::ScopedLock lock(s_Table.mutex);
        // The key says "a waiter" before the mutex is released, as in Horizon's kernel. User mode signals only when it reads
        // a key that is not 0: a signaller that took the mutex the moment it was free saw 0, skipped the signal, and this
        // thread slept forever (the rare stall while loading: a thread on a key of 1 with its mutex free)
        Word<uint32_t>(pKey).store(1);
        s_Table.Add({pSelf, WaitKind::Key, pKey, pMutex, static_cast<uint32_t>(self)});
        ReleaseMutex(pMutex);
    }
    // (signaled at the last moment: it waits for the mutex now, or has it already. Either ends with one wake-up)
    return WaitOnTable(pSelf, WaitKind::Key, timeoutNs) ? KernelResult::Success : KernelResult::TimedOut;
}

void SignalProcessWideKey(uint32_t* pKey, int32_t count) {
    const host::ScopedLock lock(s_Table.mutex);
    for (int n = 0; count <= 0 || n < count; ++n) {
        const int best = s_Table.FindBest(WaitKind::Key, pKey);
        if (best < 0) break;
        Waiter& waiter = s_Table[best];
        // The holder may unlock and other threads lock in user mode meanwhile. A plain store here once left the word naming a
        // thread that had unlocked it (its next lock aborted: "locked by the current thread"), or gave a free mutex to two
        for (;;) {
            const uint32_t word = Read(waiter.pMutex);
            if (word == 0) {   // (free: the waiter's)
                if (!Exchange(waiter.pMutex, 0, waiter.tag)) continue;
                s_Table.Take(best).pThread->Wake();
            } else {   // (it waits for the mutex now)
                if ((word & kHasWaiters) == 0 && !Exchange(waiter.pMutex, word, word | kHasWaiters)) continue;
                waiter.kind = WaitKind::Mutex;
                waiter.pWaitedOn = waiter.pMutex;
            }
            break;
        }
    }
    if (s_Table.FindBest(WaitKind::Key, pKey) < 0) Word<uint32_t>(pKey).store(0);
}

KernelResult WaitForAddress(void* pAddress, ArbitrationType type, int64_t value, int64_t timeoutNs) {
    Thread* pSelf = Thread::Current();
    {
        const host::ScopedLock lock(s_Table.mutex);
        const auto word = Word<int32_t>(pAddress);
        const int32_t wanted = static_cast<int32_t>(value);
        bool isToWait = false;
        switch (type) {
            case ArbitrationType::WaitIfLessThan: isToWait = word.load() < wanted; break;
            case ArbitrationType::DecrementAndWaitIfLessThan: {
                int32_t current = word.load();
                do {
                    isToWait = current < wanted;
                } while (isToWait && !word.compare_exchange_strong(current, static_cast<int32_t>(static_cast<uint32_t>(current) - 1)));
                break;
            }
            case ArbitrationType::WaitIfEqual: isToWait = word.load() == wanted; break;
            case ArbitrationType::WaitIfEqual64: isToWait = Word<int64_t>(pAddress).load() == value; break;
            default: host::Log("svcWaitForAddress: arbitration type %u", static_cast<uint32_t>(type)); return KernelResult::InvalidEnum;
        }
        if (!isToWait) return KernelResult::InvalidState;
        if (timeoutNs == 0) return KernelResult::TimedOut;
        s_Table.Add({pSelf, WaitKind::Address, pAddress, nullptr, 0});
    }
    return WaitOnTable(pSelf, WaitKind::Address, timeoutNs) ? KernelResult::Success : KernelResult::TimedOut;
}

namespace {

constexpr int32_t Next(int32_t value) { return static_cast<int32_t>(static_cast<uint32_t>(value) + 1); }

/// The new value by the number of waiters, as mesosphere's KAddressArbiter computes it
int32_t ToValueByWaiters(int32_t value, int waiters, int32_t count) {
    if (waiters == 0) return Next(value);
    if (count <= 0) return value - 2;
    const int more = std::min(waiters - 1, count + 1);   // (the waiters after the first, capped)
    return more == 0 ? Next(value) : more <= count ? value - 1 : value;
}

}  // namespace

KernelResult SignalToAddress(uint32_t* pAddress, SignalType type, int32_t value, int32_t count) {
    const host::ScopedLock lock(s_Table.mutex);
    int32_t newValue = value;
    switch (type) {
        case SignalType::Signal: break;
        case SignalType::SignalAndIncrementIfEqual: newValue = Next(value); break;
        case SignalType::SignalAndModifyByWaitingCountIfEqual:
            newValue = ToValueByWaiters(value, s_Table.CountOn(WaitKind::Address, pAddress), count);
            break;
        default: host::Log("svcSignalToAddress: signal type %u", static_cast<uint32_t>(type)); return KernelResult::InvalidEnum;
    }
    if (type != SignalType::Signal && !Exchange(pAddress, static_cast<uint32_t>(value), static_cast<uint32_t>(newValue))) return KernelResult::InvalidState;
    for (int n = 0; count <= 0 || n < count; ++n) {
        const int best = s_Table.FindBest(WaitKind::Address, pAddress);
        if (best < 0) break;
        s_Table.Take(best).pThread->Wake();
    }
    return KernelResult::Success;
}

void LogKernelWaiters() {
    {
        const host::ScopedLock lock(s_Table.mutex);
        host::Log("kernel: %d threads waiting", s_Table.GetCount());
        for (int i = 0; i < s_Table.GetCount(); ++i) {
            const Waiter& waiter = s_Table[i];
            static constexpr const char* kKinds[] = {"mutex", "key", "address"};
            host::Log("kernel:   %s (tag %#x) on %s %p = %#x; mutex %p = %#x", waiter.pThread->GetName(), waiter.tag, kKinds[static_cast<int>(waiter.kind)],
                      waiter.pWaitedOn, Read(static_cast<uint32_t*>(waiter.pWaitedOn)), static_cast<void*>(waiter.pMutex),
                      waiter.pMutex ? Read(waiter.pMutex) : 0);
        }
    }
    Thread::LogHandles();
}

}  // namespace guest
