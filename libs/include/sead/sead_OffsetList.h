#pragma once

#include "nn/types.h"

namespace sead {

struct ListNode {
    ListNode* prev;
    ListNode* next;
};
static_assert(sizeof(ListNode) == 0x10);

/// Intrusive doubly-linked list storing the byte offset of the ListNode member inside T (0x18 bytes).
template <typename T>
struct OffsetList {
    ListNode head;
    u32 count;
    s32 offset;

    struct Iterator {
        ListNode* node;
        s32 offset;

        T* operator*() const {
            return reinterpret_cast<T*>(reinterpret_cast<u8*>(node) - offset);
        }
        Iterator& operator++() {
            node = node->next;
            return *this;
        }
        bool operator!=(const Iterator& other) const { return node != other.node; }
    };

    struct ConstIterator {
        const ListNode* node;
        s32 offset;

        const T* operator*() const {
            return reinterpret_cast<const T*>(reinterpret_cast<const u8*>(node) - offset);
        }
        ConstIterator& operator++() {
            node = node->next;
            return *this;
        }
        bool operator!=(const ConstIterator& other) const { return node != other.node; }
    };

    void init(s32 nodeOffset) {
        head.prev = &head;
        head.next = &head;
        count = 0;
        offset = nodeOffset;
    }

    u32 size() const { return count; }
    bool empty() const { return head.next == &head; }

    Iterator begin() { return {head.next, offset}; }
    Iterator end() { return {&head, offset}; }
    ConstIterator begin() const { return {head.next, offset}; }
    ConstIterator end() const { return {&head, offset}; }
};

static_assert(sizeof(OffsetList<void>) == 0x18);
static_assert(NN_OFFSETOF(OffsetList<void>, count) == 0x10);
static_assert(NN_OFFSETOF(OffsetList<void>, offset) == 0x14);

}  // namespace sead
