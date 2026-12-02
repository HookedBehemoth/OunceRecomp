#pragma once

#include <atomic>

#include "nn/types.h"

namespace gsys {

/// A ring of pointers that threads fill and empty without a lock
template <typename T>
struct PointerRing {
    // A slot's sequence: its position + 0 free, + 1 filled; the top bit while the pointer is taken out
    struct Slot {
        T* pItem;
        u64 sequence;
    };
    static constexpr u64 Sequence_Taking = 1ull << 63;

    s32 capacity = 0;         // +0x00: a power of two (0: the first slot alone)
    u32 unk04 = 0;
    Slot* pSlots = nullptr;   // +0x08
    u64 readPosition = 0;     // +0x10
    u64 writePosition = 0;    // +0x18
    u8 unk20[0x8] = {};

    /// The oldest item; null when there is none, or waits for one
    T* TakeOldest(bool waitsForItem = false) {
        std::atomic_ref<u64> read(readPosition);
        u64 position = read.load();
        for (;;) {
            Slot& slot = GetSlot(position);
            std::atomic_ref<u64> sequence(slot.sequence);
            const u64 seen = sequence.load(std::memory_order_acquire);
            if (seen == position + 1) {
                if (!read.compare_exchange_strong(position, position + 1)) continue;
                while ((sequence.fetch_or(Sequence_Taking) & Sequence_Taking) != 0) {
                    sequence.wait(sequence.load());
                }
                T* pItem = std::atomic_ref<T*>(slot.pItem).exchange(nullptr);
                sequence.store(position + static_cast<u64>(static_cast<s64>(capacity)), std::memory_order_release);
                sequence.notify_all();
                if (pItem != nullptr) return pItem;
                continue;
            }
            if (seen < position + 1) {
                if (!waitsForItem && std::atomic_ref<u64>(writePosition).load() == position) return nullptr;
                sequence.wait(seen);
            } else if ((seen & Sequence_Taking) != 0) {
                sequence.wait(seen);
            }
            position = read.load();
        }
    }

    /// False when the item is null or the ring full
    bool Push(T* pItem) {
        if (pItem == nullptr) return false;
        std::atomic_ref<u64> write(writePosition);
        u64 position = write.load();
        for (;;) {
            Slot& slot = GetSlot(position);
            std::atomic_ref<u64> sequence(slot.sequence);
            const u64 seen = sequence.load(std::memory_order_acquire);
            if (seen == position) {
                if (!write.compare_exchange_strong(position, position + 1)) continue;
                std::atomic_ref<T*>(slot.pItem).store(pItem);
                sequence.store(position + 1, std::memory_order_release);
                sequence.notify_all();
                return true;
            }
            if (seen < position) {
                const u64 waiting = position - std::atomic_ref<u64>(readPosition).load();
                if (waiting >= static_cast<u64>(static_cast<s64>(capacity))) return false;
                sequence.wait(seen);
            } else if ((seen & Sequence_Taking) != 0) {
                sequence.wait(seen);
            }
            position = write.load();
        }
    }

    Slot& GetSlot(u64 position) {
        return pSlots[capacity != 0 ? static_cast<u32>(capacity - 1) & static_cast<u32>(position) : 0u];
    }
};
static_assert(NN_OFFSETOF(PointerRing<void>, pSlots) == 0x08);
static_assert(NN_OFFSETOF(PointerRing<void>, writePosition) == 0x18);
static_assert(sizeof(PointerRing<void>) == 0x28);

}  // namespace gsys
