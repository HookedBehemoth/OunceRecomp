#pragma once

#include "nn/types.h"

namespace sead {

/// A node of sead's lists: the previous node, the next one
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
    /// Of a chain (nodes linked without a head, ended by null both ways): its first node
    ListNode* chainFirst() {
        ListNode* pNode = this;
        while (pNode->prev != nullptr) pNode = pNode->prev;
        return pNode;
    }
    /// Of a chain: its last node
    ListNode* chainLast() {
        ListNode* pNode = this;
        while (pNode->next != nullptr) pNode = pNode->next;
        return pNode;
    }
};
static_assert(sizeof(ListNode) == 0x10);

/// Intrusive doubly-linked list storing the byte offset of the ListNode member inside T (0x18 bytes). FixedOffset: the
/// node's offset as the game's code has it, for a list of the same shape whose offset field the game does not keep
/// (read as anything else, it would put the items elsewhere)
template <typename T, s32 FixedOffset = -1>
struct OffsetList {
    ListNode head;
    u32 count;
    s32 offset;

    /// The node's offset in an item: FixedOffset, else the list's
    s32 nodeOffset() const {
        if constexpr (FixedOffset >= 0) {
            return FixedOffset;
        } else {
            return offset;
        }
    }

    struct Iterator {
        ListNode* node;
        s32 offset;

        T* operator*() const { return reinterpret_cast<T*>(reinterpret_cast<u8*>(node) - offset); }
        Iterator& operator++() {
            node = node->next;
            return *this;
        }
        bool operator!=(const Iterator& other) const { return node != other.node; }
    };

    struct ConstIterator {
        const ListNode* node;
        s32 offset;

        const T* operator*() const { return reinterpret_cast<const T*>(reinterpret_cast<const u8*>(node) - offset); }
        ConstIterator& operator++() {
            node = node->next;
            return *this;
        }
        bool operator!=(const ConstIterator& other) const { return node != other.node; }
    };

    /// From the last to the first
    struct ReverseIterator {
        ListNode* node;
        s32 offset;

        T* operator*() const { return reinterpret_cast<T*>(reinterpret_cast<u8*>(node) - offset); }
        ReverseIterator& operator++() {
            node = node->prev;
            return *this;
        }
        bool operator!=(const ReverseIterator& other) const { return node != other.node; }
    };

    /// One that reads the next node before its item is used, so the item may leave the list (sead's robust iterator)
    struct RobustIterator {
        ListNode* node;
        ListNode* nextNode;
        s32 offset;

        T* operator*() const { return reinterpret_cast<T*>(reinterpret_cast<u8*>(node) - offset); }
        RobustIterator& operator++() {
            node = nextNode;
            nextNode = node->next;
            return *this;
        }
        bool operator!=(const RobustIterator& other) const { return node != other.node; }
    };
    struct RobustRange {
        OffsetList* pList;
        RobustIterator begin() const { return {pList->head.next, pList->head.next->next, pList->nodeOffset()}; }
        RobustIterator end() const { return {&pList->head, nullptr, pList->nodeOffset()}; }
    };
    struct ReverseRange {
        OffsetList* pList;
        ReverseIterator begin() const { return {pList->head.prev, pList->nodeOffset()}; }
        ReverseIterator end() const { return {&pList->head, pList->nodeOffset()}; }
    };

    void init(s32 itemNodeOffset) {
        head.prev = &head;
        head.next = &head;
        count = 0;
        offset = itemNodeOffset;
    }

    ListNode* nodeOf(T* item) const { return reinterpret_cast<ListNode*>(reinterpret_cast<u8*>(item) + nodeOffset()); }
    T* itemOf(ListNode* node) const { return reinterpret_cast<T*>(reinterpret_cast<u8*>(node) - nodeOffset()); }
    const T* itemOf(const ListNode* node) const {
        return reinterpret_cast<const T*>(reinterpret_cast<const u8*>(node) - nodeOffset());
    }
    void pushBack(T* item) {
        nodeOf(item)->insertBefore(head);
        count++;
    }
    void pushFront(T* item) {
        nodeOf(item)->insertAfter(head);
        count++;
    }
    /// A node put at the end, for a list whose offset is not kept (its owner's code knows the node's place)
    void pushBackNode(ListNode& node) {
        node.insertBefore(head);
        count++;
    }
    /// The other list's items put at the end, in one piece; it is empty then
    void append(OffsetList& other) {
        if (this == &other || other.count == 0) return;
        ListNode* const pFirst = other.head.next;
        ListNode* const pLast = other.head.prev;
        pFirst->prev = head.prev;
        head.prev->next = pFirst;
        pLast->next = &head;
        head.prev = pLast;
        count += other.count;
        other.count = 0;
        other.head.prev = &other.head;
        other.head.next = &other.head;
    }
    /// The item put before another of the list
    void insertBefore(T* item, T* next) {
        nodeOf(item)->insertBefore(*nodeOf(next));
        count++;
    }
    /// The item put after another of the list
    void insertAfter(T* item, T* previous) {
        nodeOf(item)->insertAfter(*nodeOf(previous));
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
    /// The last item taken off, null when the count is below 1
    T* popBack() {
        if (static_cast<s32>(count) < 1) return nullptr;
        T* const pItem = itemOf(head.prev);
        erase(pItem);
        return pItem;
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
        return itemOf(head.next);
    }
    /// The first node's item, the count not tested (an empty list gives the head's)
    T* firstUnchecked() const { return itemOf(head.next); }
    /// The first item, null when the count is below 1
    T* first() const { return static_cast<s32>(count) < 1 ? nullptr : itemOf(head.next); }
    /// The last item, null when the count is below 1 (sead's back)
    T* back() const { return static_cast<s32>(count) < 1 ? nullptr : itemOf(head.prev); }
    /// The item after one, null at the end (sead's next)
    T* next(T* item) const {
        ListNode* const pNext = nodeOf(item)->next;
        if (pNext == &head) return nullptr;
        return itemOf(pNext);
    }
    /// The item before one, null at the start (sead's prev)
    T* prev(T* item) const {
        ListNode* const pPrev = nodeOf(item)->prev;
        if (pPrev == &head) return nullptr;
        return itemOf(pPrev);
    }
    /// The item at a place, null past the count (sead's nth)
    T* nth(s32 index) const {
        if (index < 0 || index >= static_cast<s32>(count)) return nullptr;
        ListNode* pNode = head.next;
        for (s32 i = 0; i < index; ++i) pNode = pNode->next;
        return itemOf(pNode);
    }
    /// The item at a place, walked to from the nearer end (the index is not checked)
    T* nearest(u32 index) {
        ListNode* pNode = &head;
        if (index < (count >> 1)) {
            for (u32 i = index + 1; i != 0; --i) pNode = pNode->next;
        } else {
            const s32 remaining = static_cast<s32>(count - index) - 1;
            for (s32 i = remaining > 0 ? remaining : 0; i >= 0; --i) pNode = pNode->prev;
        }
        return itemOf(pNode);
    }

    /// Sorted in place by insertion from the second node on, an item moved behind the first earlier one not above it
    /// (less(a, b): a goes before b)
    template <typename Less>
    void sortByInsertion(Less less) {
        if (count < 2) return;
        // (the second node: walked to backwards from the head below 4 items)
        ListNode* pNode;
        if (count < 4) {
            pNode = &head;
            for (u32 i = count - 1u; i != 0; --i) pNode = pNode->prev;
        } else {
            pNode = head.next->next;
        }
        while (pNode != &head) {
            ListNode* const pNext = pNode->next;
            T* const pItem = itemOf(pNode);
            if (less(pItem, itemOf(pNode->prev))) {
                ListNode* pAfter = pNode->prev;
                do {
                    pAfter = pAfter->prev;
                    if (pAfter == &head) break;
                } while (less(pItem, itemOf(pAfter)));
                pNode->unlink();
                pNode->insertAfter(*pAfter);
            }
            pNode = pNext;
        }
    }

    Iterator begin() { return {head.next, nodeOffset()}; }
    Iterator end() { return {&head, nodeOffset()}; }
    ConstIterator begin() const { return {head.next, nodeOffset()}; }
    ConstIterator end() const { return {&head, nodeOffset()}; }
    /// The items from the last to the first
    ReverseRange reversed() { return {this}; }
    /// The items, each of which may leave the list as it is visited
    RobustRange robust() { return {this}; }
};

static_assert(sizeof(OffsetList<void>) == 0x18);
static_assert(NN_OFFSETOF(OffsetList<void>, count) == 0x10);
static_assert(NN_OFFSETOF(OffsetList<void>, offset) == 0x14);

/// sead's list of nodes (ListImpl): the head ends it, its count
struct ListImpl {
    struct NodeIterator {
        ListNode* node;

        ListNode* operator*() const { return node; }
        NodeIterator& operator++() {
            node = node->next;
            return *this;
        }
        bool operator!=(const NodeIterator& other) const { return node != other.node; }
    };
    /// One that reads the next node before the node is used, so it may leave the list
    struct RobustNodeIterator {
        ListNode* node;
        ListNode* nextNode;

        ListNode* operator*() const { return node; }
        RobustNodeIterator& operator++() {
            node = nextNode;
            nextNode = node->next;
            return *this;
        }
        bool operator!=(const RobustNodeIterator& other) const { return node != other.node; }
    };
    struct RobustNodeRange {
        ListImpl* pList;
        RobustNodeIterator begin() const { return {pList->head.next, pList->head.next->next}; }
        RobustNodeIterator end() const { return {&pList->head, nullptr}; }
    };

    ListNode head{&head, &head};
    s32 count = 0;

    void init() {
        head.prev = &head;
        head.next = &head;
        count = 0;
    }
    bool empty() const { return head.next == &head; }
    /// The first node, null when the count is not above 0
    ListNode* front() const { return count > 0 ? head.next : nullptr; }
    /// The node after one, null at the end
    ListNode* next(const ListNode* node) const { return node->next == &head ? nullptr : node->next; }
    void pushBack(ListNode& node) {
        node.insertBefore(head);
        ++count;
    }
    void erase(ListNode& node) {
        node.unlink();
        --count;
    }

    NodeIterator begin() { return {head.next}; }
    NodeIterator end() { return {&head}; }
    /// The nodes, each of which may leave the list as it is visited
    RobustNodeRange robust() { return {this}; }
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
    struct Iterator {
        ListNode* node;

        TListNode<T>* operator*() const { return static_cast<TListNode<T>*>(node); }
        Iterator& operator++() {
            node = node->next;
            return *this;
        }
        bool operator!=(const Iterator& other) const { return node != other.node; }
    };

    /// The first node, null when it is empty
    TListNode<T>* first() const { return empty() ? nullptr : static_cast<TListNode<T>*>(head.next); }

    Iterator begin() { return {head.next}; }
    Iterator end() { return {&head}; }
};

}  // namespace sead
