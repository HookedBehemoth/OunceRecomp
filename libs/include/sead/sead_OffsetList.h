#pragma once

#include "nn/types.h"

namespace sead {

struct ListNode {
    ListNode* prev;
    ListNode* next;

    bool isLinked() const { return prev != nullptr || next != nullptr; }
    void insertBefore(ListNode& other) {
        prev = other.prev;
        next = &other;
        other.prev = this;
        if (prev != nullptr) prev->next = this;
    }
    void insertAfter(ListNode& other) {
        prev = &other;
        next = other.next;
        other.next = this;
        if (next != nullptr) next->prev = this;
    }
    void unlink() {
        if (prev != nullptr) prev->next = next;
        if (next != nullptr) next->prev = prev;
        prev = nullptr;
        next = nullptr;
    }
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

    ListNode* nodeOf(T* item) { return reinterpret_cast<ListNode*>(reinterpret_cast<u8*>(item) + offset); }
    T* itemOf(ListNode* node) { return reinterpret_cast<T*>(reinterpret_cast<u8*>(node) - offset); }
    void pushBack(T* item) {
        nodeOf(item)->insertBefore(head);
        count++;
    }
    void pushFront(T* item) {
        nodeOf(item)->insertAfter(head);
        count++;
    }
    void erase(T* item) {
        nodeOf(item)->unlink();
        count--;
    }
    /// The first item taken off, null when the count is below 1
    T* popFront() {
        if (static_cast<s32>(count) < 1) return nullptr;
        ListNode* pNode = head.next;
        pNode->unlink();
        count--;
        return itemOf(pNode);
    }

    /// Every node unlinked and the list emptied (sead's ListImpl::clear, sead_list_clear)
    void clear() {
        ListNode* pNode = head.next;
        while (pNode != &head) {
            ListNode* pNext = pNode->next;
            pNode->prev = nullptr;
            pNode->next = nullptr;
            pNode = pNext;
        }
        count = 0;
        head.prev = &head;
        head.next = &head;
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
