#pragma once

#include "nn/types.h"

namespace nn::util {

struct IntrusiveListNode {
    IntrusiveListNode* pPrev = nullptr;
    IntrusiveListNode* pNext = nullptr;

    bool IsLinked() const { return pPrev != nullptr || pNext != nullptr; }

    void LinkNext(IntrusiveListNode& node) {
        node.pPrev = this;
        node.pNext = pNext;
        if (pNext != nullptr) pNext->pPrev = &node;
        pNext = &node;
    }

    void LinkPrev(IntrusiveListNode& node) {
        node.pPrev = pPrev;
        node.pNext = this;
        if (pPrev != nullptr) pPrev->pNext = &node;
        pPrev = &node;
    }

    void Unlink() {
        if (pPrev != nullptr) pPrev->pNext = pNext;
        if (pNext != nullptr) pNext->pPrev = pPrev;
        pPrev = nullptr;
        pNext = nullptr;
    }
};
static_assert(sizeof(IntrusiveListNode) == 0x10);

template <typename T, IntrusiveListNode T::*Member>
class IntrusiveList {
public:
    class Iterator {
    public:
        explicit Iterator(IntrusiveListNode* pNode) : m_pNode(pNode) {}

        T& operator*() const { return *ToItem(m_pNode); }
        T* operator->() const { return ToItem(m_pNode); }
        Iterator& operator++() {
            m_pNode = m_pNode->pNext;
            return *this;
        }
        bool operator==(const Iterator& other) const { return m_pNode == other.m_pNode; }
        bool operator!=(const Iterator& other) const { return m_pNode != other.m_pNode; }

    private:
        IntrusiveListNode* m_pNode;
    };

    class ConstIterator {
    public:
        explicit ConstIterator(const IntrusiveListNode* pNode) : m_pNode(pNode) {}

        const T& operator*() const { return *ToItem(m_pNode); }
        const T* operator->() const { return ToItem(m_pNode); }
        ConstIterator& operator++() {
            m_pNode = m_pNode->pNext;
            return *this;
        }
        bool operator==(const ConstIterator& other) const { return m_pNode == other.m_pNode; }
        bool operator!=(const ConstIterator& other) const { return m_pNode != other.m_pNode; }

    private:
        const IntrusiveListNode* m_pNode;
    };

    void clear() {
        while (!empty()) pop_front();
    }

    bool empty() const { return m_Root.pNext == &m_Root; }

    T& front() { return *ToItem(m_Root.pNext); }
    const T& front() const { return *ToItem(m_Root.pNext); }

    T& back() { return *ToItem(m_Root.pPrev); }
    const T& back() const { return *ToItem(m_Root.pPrev); }

    void push_back(T& item) { m_Root.LinkPrev(item.*Member); }
    void push_front(T& item) { m_Root.LinkNext(item.*Member); }

    void pop_front() { m_Root.pNext->Unlink(); }
    void pop_back() { m_Root.pPrev->Unlink(); }

    void erase(T& item) { (item.*Member).Unlink(); }

    Iterator begin() { return Iterator(m_Root.pNext); }
    Iterator end() { return Iterator(&m_Root); }
    ConstIterator begin() const { return ConstIterator(m_Root.pNext); }
    ConstIterator end() const { return ConstIterator(&m_Root); }

private:
    static isize GetNodeOffset() {
        alignas(T) u8 storage[sizeof(T)];
        const T* pDummy = reinterpret_cast<const T*>(storage);
        return reinterpret_cast<const u8*>(&(pDummy->*Member)) - storage;
    }

    static T* ToItem(IntrusiveListNode* pNode) {
        return reinterpret_cast<T*>(reinterpret_cast<u8*>(pNode) - GetNodeOffset());
    }

    static const T* ToItem(const IntrusiveListNode* pNode) {
        return reinterpret_cast<const T*>(reinterpret_cast<const u8*>(pNode) - GetNodeOffset());
    }

    IntrusiveListNode m_Root;
};
static_assert(sizeof(IntrusiveListNode) == 0x10);

}  // namespace nn::util
