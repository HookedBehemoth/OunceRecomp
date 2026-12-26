#pragma once

#include <new>

#include "nn/types.h"
#include "sead/sead_FreeList.h"

namespace sead {

/// A red-black tree's links. The color is the parent pointer's lowest bit.
struct TreeNode {
    TreeNode* pLess = nullptr;      // +0x00
    TreeNode* pGreater = nullptr;   // +0x08
    uptr parentAndBlack = 0;        // +0x10

    TreeNode* GetParent() const { return reinterpret_cast<TreeNode*>(parentAndBlack & ~BlackBit); }
    void SetParent(TreeNode* pParent) { parentAndBlack = reinterpret_cast<uptr>(pParent) | (parentAndBlack & BlackBit); }
    bool IsBlack() const { return parentAndBlack & BlackBit; }
    void SetBlack(bool black) { parentAndBlack = (parentAndBlack & ~BlackBit) | (black ? BlackBit : 0); }

private:
    static constexpr uptr BlackBit = 1;
};
static_assert(sizeof(TreeNode) == 0x18);

/// The tree without its keys (sead_TreeMap.cpp)
struct TreeBase {
    TreeNode* pRoot = nullptr;

    /// The least node, null when the tree is empty
    TreeNode* First() const {
        TreeNode* pNode = pRoot;
        while (pNode != nullptr && pNode->pLess != nullptr) pNode = pNode->pLess;
        return pNode;
    }
    /// The node after one in the tree's order, null after the last (the iterator's step, f_835375d0)
    static TreeNode* Next(const TreeNode* pNode) {
        if (pNode->pGreater != nullptr) {
            TreeNode* pNext = pNode->pGreater;
            while (pNext->pLess != nullptr) pNext = pNext->pLess;
            return pNext;
        }
        for (TreeNode* pParent = pNode->GetParent(); pParent != nullptr; pNode = pParent, pParent = pParent->GetParent())
            if (pParent->pLess == pNode) return pParent;
        return nullptr;
    }

    /// Puts a new node below a parent (null for the root)
    void Link(TreeNode& node, TreeNode* pParent, bool less);
    void Unlink(TreeNode& node);
    /// Puts a new node where another is, with its children and its color
    void TakePlace(TreeNode& node, const TreeNode& old);

private:
    void Replace(TreeNode* pParent, const TreeNode* pOld, TreeNode* pNew);
    void RotateToLess(TreeNode& node);
    void RotateToGreater(TreeNode& node);
    /// Brings the node's child up over it
    void RaiseChild(TreeNode& node, bool lessChild);
    void BalanceAfterLink(TreeNode* pNode);
    void BalanceAfterUnlink(TreeNode* pChild, TreeNode* pParent);
};

template <typename Key, typename Value>
struct TreeMapNode : TreeNode {
    Key key;         // +0x18
    Value value{};
};

/// A map ordered by its keys' Compare, its nodes from a fixed pool
template <typename Key, typename Value>
struct TreeMap : TreeBase {
    using Node = TreeMapNode<Key, Value>;

    FreeList freeNodes{};   // +0x08
    s32 count = 0;          // +0x18
    s32 capacity = 0;       // +0x1c

    Node* Find(const Key& key) const {
        TreeNode* pNode = pRoot;
        while (pNode) {
            Node* pFound = static_cast<Node*>(pNode);
            const s32 order = key.Compare(pFound->key);
            if (order == 0) return pFound;
            pNode = order < 0 ? pNode->pLess : pNode->pGreater;
        }
        return nullptr;
    }

    /// A new node of the key, in the place of the one that has it already, which is freed. A full map gives the node it has,
    /// or null.
    Node* Insert(const Key& key) {
        if (count >= capacity) return Find(key);
        Node* pNode = new (freeNodes.get()) Node;
        pNode->key = key;
        ++count;
        TreeNode* pParent = nullptr;
        bool less = false;
        for (TreeNode* pNext = pRoot; pNext; pNext = less ? pNext->pLess : pNext->pGreater) {
            const s32 order = key.Compare(static_cast<Node*>(pNext)->key);
            if (order == 0) {
                TakePlace(*pNode, *pNext);
                Free(*static_cast<Node*>(pNext));
                return pNode;
            }
            pParent = pNext;
            less = order < 0;
        }
        Link(*pNode, pParent, less);
        return pNode;
    }

    void Erase(Node& node) {
        Unlink(node);
        Free(node);
    }

private:
    void Free(Node& node) {
        node.~Node();
        freeNodes.put(&node);
        --count;
    }
};

}  // namespace sead
