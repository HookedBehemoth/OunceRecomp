#pragma once

#include <cstdint>

namespace guest {

/// mem.fixed: the guest's memory at the same addresses each run, so that what the game keeps of them (its pointers, a heap's
/// order) is the same. The process's own memory is not randomized then either (host::RunWithoutAddressRandomization).
///
/// An address region comes from a window of its own for each asking thread and size: the window that the thread's name, how
/// many threads took that name before it, and the size hash to (a taken one: the next). Each window is bumped up by that
/// thread's asks of that size alone, and freed regions are not reused. So a region's address follows only its own thread's
/// asks of its size, not how the threads' asks interleave nor the other sizes' (kokiri: some 7,400 regions a run in 535
/// such windows, 5,560 of them the "Resource Memory" thread's for the loads, of the same sizes in another order each run;
/// the largest 306 MiB).
class FixedAddresses {
public:
    // Far below the executable and the libraries' mappings (0x5555... and 0x7fff... without randomization)
    static constexpr uint64_t kSystem = 0x010000000000, kHeap = 0x020000000000, kVirtualHeap = 0x030000000000;
    static constexpr uint64_t kRegions = 0x040000000000;   // (to 0x440000000000)

    /// The next region's address for the thread of that name whose id is `owner` (0: a thread of the PC's). Not its Thread*, whose
    /// memory the next thread of the name may get: it would go on in the ended one's windows, or not, as the heap has it. 0
    /// (logged once): no row or no window is free. The caller holds the memory's lock
    uint64_t Take(uint64_t owner, const char* pName, uint64_t size, uint64_t alignment);
    /// The thread has ended: its rows are free for others. Its windows stay taken: which window a later thread gets would else
    /// follow whether this one had ended yet. The caller holds the memory's lock
    void Forget(uint64_t owner);
    int GetKeyCount() const { return m_KeyCount; }

private:
    static constexpr int kWindowBits = 29;   // (512 MiB each)
    static constexpr uint32_t kWindows = 1u << 17;
    static constexpr int kKeys = 4096, kNames = 256;

    struct Key {
        uint64_t owner;
        uint64_t name, size;
        int nameIndex;   ///< the owner's among those of its name
        uint32_t window;
        uint64_t next;
    };
    struct Name {
        uint64_t name;
        int ownerCount;   ///< the threads of the name so far, the ended ones too
    };

    static constexpr uint64_t GetWindowBase(uint64_t window) { return kRegions + (window << kWindowBits); }
    bool IsTaken(uint32_t window) const { return ((m_Taken[window / 32] >> (window % 32)) & 1) != 0; }
    void SetTaken(uint32_t window) { m_Taken[window / 32] |= 1u << (window % 32); }

    Key* FindKey(uint64_t owner, const char* pName, uint64_t size);   ///< null: no row or no window is free
    int GetNameIndex(uint64_t owner, uint64_t name);
    uint32_t ClaimWindow(uint64_t hash, const char* pName, uint64_t size);   ///< kWindows: none is free
    bool MoveOn(Key& key, uint64_t size, uint64_t alignment);                ///< false: there are not that many in a row

    uint32_t m_Taken[kWindows / 32] = {};
    Key m_Keys[kKeys] = {};
    Name m_Names[kNames] = {};
    int m_KeyCount = 0, m_NameCount = 0;
    int m_LoggedProbes = 0;
    bool m_IsFullLogged = false;
};

}  // namespace guest
