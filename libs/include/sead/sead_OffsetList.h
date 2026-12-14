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

    /// The first item, null when the count is below 1 or the first node is null (sead's front)
    T* front() const {
        if (static_cast<s32>(count) < 1 || head.next == nullptr) return nullptr;
        return const_cast<OffsetList*>(this)->itemOf(head.next);
    }
    /// The item after one, null at the end (sead's next)
    T* next(T* item) const {
        ListNode* const pNext = const_cast<OffsetList*>(this)->nodeOf(item)->next;
        if (pNext == &head) return nullptr;
        return const_cast<OffsetList*>(this)->itemOf(pNext);
    }

    Iterator begin() { return {head.next, offset}; }
    Iterator end() { return {&head, offset}; }
    ConstIterator begin() const { return {head.next, offset}; }
    ConstIterator end() const { return {&head, offset}; }
};

static_assert(sizeof(OffsetList<void>) == 0x18);
static_assert(NN_OFFSETOF(OffsetList<void>, count) == 0x10);
static_assert(NN_OFFSETOF(OffsetList<void>, offset) == 0x14);

/// sead's list of nodes (ListImpl): the head ends it, its count
struct ListImpl {
    ListNode head{&head, &head};
    s32 count = 0;

    bool empty() const { return head.next == &head; }
    /// The first node, null when the count is not above 0
    ListNode* front() const { return count > 0 ? head.next : nullptr; }
    /// The node after one, null at the end
    ListNode* next(const ListNode* node) const { return node->next == &head ? nullptr : node->next; }
};
static_assert(NN_OFFSETOF(ListImpl, count) == 0x10);

/// A node of a TList: the node, its datum and its list (sead's TListNode)
template <typename T>
struct TListNode : ListNode {
    T data;
    ListImpl* pList;
};

/// A list of TListNode<T> (sead's TList)
template <typename T>
struct TList : ListImpl {
    /// The first node, null when it is empty
    TListNode<T>* first() const { return empty() ? nullptr : static_cast<TListNode<T>*>(head.next); }
};

}  // namespace sead
