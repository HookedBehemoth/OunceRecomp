#pragma once

#include "engine/engine_Waits.h"
#include "nn/os/os_Atomic.h"
#include "nn/types.h"

namespace gsys {

/// A ring of pointers that threads fill and empty without a lock. Its waits and wakes are the game's own
/// (std::atomic wait and notify_all, engine::AtomicNotifyAll): the game's threads use the same rings
template <typename T>
struct PointerRing {
    // A slot's sequence: its position + 0 free, + 1 filled; the top bit while the pointer is taken out
    struct Slot {
        T* pItem;
        u64 sequence;
    };
    static constexpr u64 Sequence_Taking = 1ull << 63;

    s32 capacity = 0;         // +0x00: a power of two (0: the first slot alone)
    u32 reserved04 = 0;
    Slot* pSlots = nullptr;   // +0x08
    u64 readPosition = 0;     // +0x10
    u64 writePosition = 0;    // +0x18
    u8 reserved20[0x8] = {};

    /// The oldest item; null when there is none, or waits for one. *pPosition: where it was
    T* TakeOldest(bool waitsForItem = false, u64* pPosition = nullptr) {
        nn::os::AtomicRef<u64> read(readPosition);
        u64 position = read.load();
        for (;;) {
            Slot& slot = GetSlot(position);
            nn::os::AtomicRef<u64> sequence(slot.sequence);
            const u64 seen = sequence.load(nn::os::MemoryOrder_Acquire);
            if (seen == position + 1) {
                if (!read.compare_exchange_strong(position, position + 1)) continue;
                while ((sequence.fetch_or(Sequence_Taking) & Sequence_Taking) != 0) {
                    const u64 taking = sequence.load();
                    if ((taking & Sequence_Taking) != 0) engine::WaitForChange(sequence, slot.sequence, taking);
                }
                T* pItem = nn::os::AtomicRef<T*>(slot.pItem).exchange(nullptr);
                sequence.store(position + static_cast<u64>(static_cast<s64>(capacity)), nn::os::MemoryOrder_Release);
                engine::WakeWaiters(sequence, slot.sequence);
                if (pItem != nullptr) {
                    if (pPosition != nullptr) *pPosition = position;
                    return pItem;
                }
                continue;
            }
            if (seen < position + 1) {
                if (!waitsForItem && nn::os::AtomicRef<u64>(writePosition).load() == position) return nullptr;
                engine::WaitForChange(sequence, slot.sequence, seen);
            } else if ((seen & Sequence_Taking) != 0) {
                engine::WaitForChange(sequence, slot.sequence, seen);
            }
            position = read.load();
        }
    }

    /// False when the item is null or the ring full
    bool Push(T* pItem) {
        if (pItem == nullptr) return false;
        nn::os::AtomicRef<u64> write(writePosition);
        u64 position = write.load();
        for (;;) {
            Slot& slot = GetSlot(position);
            nn::os::AtomicRef<u64> sequence(slot.sequence);
            const u64 seen = sequence.load(nn::os::MemoryOrder_Acquire);
            if (seen == position) {
                if (!write.compare_exchange_strong(position, position + 1)) continue;
                nn::os::AtomicRef<T*>(slot.pItem).store(pItem);
                sequence.store(position + 1, nn::os::MemoryOrder_Release);
                engine::WakeWaiters(sequence, slot.sequence);
                return true;
            }
            if (seen < position) {
                const u64 waiting = position - nn::os::AtomicRef<u64>(readPosition).load();
                if (waiting >= static_cast<u64>(static_cast<s64>(capacity))) return false;
                engine::WaitForChange(sequence, slot.sequence, seen);
            } else if ((seen & Sequence_Taking) != 0) {
                engine::WaitForChange(sequence, slot.sequence, seen);
            }
            position = write.load();
        }
    }

    s32 GetCount() const { return static_cast<s32>(writePosition) - static_cast<s32>(readPosition); }

    Slot& GetSlot(u64 position) {
        return pSlots[capacity != 0 ? static_cast<u32>(capacity - 1) & static_cast<u32>(position) : 0u];
    }
};
static_assert(NN_OFFSETOF(PointerRing<void>, pSlots) == 0x08);
static_assert(NN_OFFSETOF(PointerRing<void>, writePosition) == 0x18);
static_assert(sizeof(PointerRing<void>) == 0x28);

}  // namespace gsys
