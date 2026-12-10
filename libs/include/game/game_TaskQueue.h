#pragma once

#include "engine/engine_Waits.h"
#include "nn/os/os_Atomic.h"
#include "nn/types.h"

namespace game {

/// A queue many threads push to and pop from
template <typename T>
struct TaskQueue {
    static constexpr u64 BusyBit = u64{1} << 63;   // in a sequence: the cell is being popped

    struct Cell {
        T* pItem;
        u64 sequence;   // the position that may be pushed (popped: one more) here
    };

    u32 capacity = 0;        // +0x00: a power of two
    Cell* pCells = nullptr;  // +0x08
    u64 head = 0;            // +0x10
    u64 tail = 0;            // +0x18

    bool IsFull() const { return capacity == static_cast<u32>(tail - head); }

    /// False when it is full; waits for a cell that is being popped.
    bool Push(T* pItem) {
        if (pItem == nullptr) return false;
        nn::os::AtomicRef<u64> position(tail);
        u64 index = position.load();
        for (;;) {
            Cell& cell = GetCell(index);
            nn::os::AtomicRef<u64> sequence(cell.sequence);
            const u64 value = sequence.load();
            if (value == index) {
                if (!position.compare_exchange_strong(index, index + 1)) continue;
                cell.pItem = pItem;
                sequence.store(index + 1);
                engine::WakeWaiters(sequence, cell.sequence);
                return true;
            }
            if (value < index) {
                if (index - nn::os::AtomicRef<u64>(head).load() >= GetLapLength()) return false;
                engine::WaitForChange(sequence, cell.sequence, value);
            }
            index = position.load();
        }
    }

    /// Null when it is empty; passes over the removed items.
    T* Pop() {
        nn::os::AtomicRef<u64> position(head);
        u64 index = position.load();
        for (;;) {
            Cell& cell = GetCell(index);
            nn::os::AtomicRef<u64> sequence(cell.sequence);
            const u64 value = sequence.load();
            if (value == index + 1) {
                if (!position.compare_exchange_strong(index, index + 1)) continue;
                for (u64 old = sequence.fetch_or(BusyBit); (old & BusyBit) != 0; old = sequence.fetch_or(BusyBit)) {
                    engine::WaitForChange(sequence, cell.sequence, old);
                }
                T* pItem = cell.pItem;
                cell.pItem = nullptr;
                sequence.store(index + GetLapLength());
                engine::WakeWaiters(sequence, cell.sequence);
                if (pItem != nullptr) return pItem;
            } else if (value < index + 1) {
                if (nn::os::AtomicRef<u64>(tail).load() == index) return nullptr;
                engine::WaitForChange(sequence, cell.sequence, value);
            } else if ((value & BusyBit) != 0) {
                engine::WaitForChange(sequence, cell.sequence, value);
            }
            index = position.load();
        }
    }

    /// Empties it; no other thread may use it.
    void Clear() {
        for (u64 index = head; index < tail; ++index) {
            Cell& cell = GetCell(index);
            cell.pItem = nullptr;
            cell.sequence = index + GetLapLength();
        }
        head = tail;
    }

    /// Takes an item out where it stands; its cell stays, empty.
    void Remove(T* pItem) {
        for (u64 index = head; index < tail; ++index) {
            T* pExpected = pItem;
            nn::os::AtomicRef<T*>(GetCell(index).pItem).compare_exchange_strong(pExpected, nullptr);
        }
    }

private:
    Cell& GetCell(u64 index) const { return pCells[capacity != 0 ? (capacity - 1) & index : 0]; }
    u64 GetLapLength() const { return static_cast<u64>(static_cast<s64>(static_cast<s32>(capacity))); }
};
static_assert(sizeof(TaskQueue<int>) == 0x20);

}  // namespace game
