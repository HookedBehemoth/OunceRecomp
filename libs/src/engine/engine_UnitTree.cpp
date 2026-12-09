// The resource units' trees (a table's units by path: f_836e3080 the insert, f_801bb5c0 the erase), the extensions' lookup (f_836e0860)
// and the unit table of a path's extension (f_836dc260); work/handover/asset-loading.md
#include <cstring>

#include "engine/engine_Resource.h"
#include "sead/sead_Buffer.h"
#include "sead/sead_SafeString.h"
#include "sead/sead_TreeMap.h"

namespace engine::res {

namespace {

constexpr usize kMaxStringLength = 0x400000;   // the engine's bound on a string
constexpr u32 kMaxPathSteps = 0x400001;        // the engine's bound on a path's walk
constexpr u64 kNotInExtension = 0x1000000000008001;   // ' ', '/', '\\' (bit: the character - 0x20)

/// The paths' order by their first differing byte (unsigned); equal up to the bound
s32 ComparePaths(const char* pA, const char* pB) {
    for (usize i = 0; i != kMaxStringLength; ++i) {
        const u8 a = static_cast<u8>(pA[i]);
        const u8 b = static_cast<u8>(pB[i]);
        if (a != b) return a < b ? -1 : 1;
        if (a == '\0') return 0;
    }
    return 0;
}

/// The node's child on the side brought up in its place (the tree's rotation); the root moved when the node was it
void RaiseChild(sead::TreeNode** ppRoot, sead::TreeNode* pNode, bool isGreater) {
    sead::TreeNode*& pChildLink = isGreater ? pNode->pGreater : pNode->pLess;
    sead::TreeNode* pChild = pChildLink;
    sead::TreeNode*& pInnerLink = isGreater ? pChild->pLess : pChild->pGreater;
    sead::TreeNode* pInner = pInnerLink;
    pChildLink = pInner;
    if (pInner != nullptr) pInner->SetParent(pNode);
    pInnerLink = pNode;
    sead::TreeNode* pParent = pNode->GetParent();
    pNode->SetParent(pChild);
    if (pParent == nullptr) {
        *ppRoot = pChild;
    } else if (pParent->pLess == pNode) {
        pParent->pLess = pChild;
    } else {
        pParent->pGreater = pChild;
    }
    pChild->SetParent(pParent);
}

/// The turns of the path from a node up to the root: bit i the side (1: greater) taken at the i-th node above it
struct TreeTurns {
    u64 turns;
    s32 depth;
};

/// The turns up from the child of pParent to the root
TreeTurns TraceTurns(const sead::TreeNode* pParent, const sead::TreeNode* pChild) {
    TreeTurns path = {0, 0};
    while (pParent != nullptr) {
        path.turns |= static_cast<u64>(pParent->pLess != pChild) << (path.depth & 0x3f);
        ++path.depth;
        pChild = pParent;
        pParent = pParent->GetParent();
    }
    return path;
}

/// The parent's link to pOld (the root's when it has no parent) set to pNew
void Relink(sead::TreeNode** ppRoot, sead::TreeNode* pParent, const sead::TreeNode* pOld, sead::TreeNode* pNew) {
    if (pParent == nullptr) {
        *ppRoot = pNew;
    } else if (pParent->pLess == pOld) {
        pParent->pLess = pNew;
    } else {
        pParent->pGreater = pNew;
    }
}

/// A black node less on the path's side of pParent (wasBlack): a red child there blackened, else the sibling's side
/// rotated or reddened up the turns (f_801bfff0)
void BalanceAfterErase(sead::TreeNode** ppRoot, sead::TreeNode* pParent, TreeTurns& path, bool wasBlack) {
    if (!wasBlack || path.depth <= 0) return;
    sead::TreeNode* pChild = (path.turns & 1) != 0 ? pParent->pGreater : pParent->pLess;
    if (pChild != nullptr && !pChild->IsBlack()) {
        pChild->SetBlack(true);
        return;
    }
    do {
        const bool isGreater = (path.turns & 1) != 0;   // the side short of a black node
        --path.depth;
        path.turns >>= 1;
        sead::TreeNode* pSibling = isGreater ? pParent->pLess : pParent->pGreater;
        if (!pSibling->IsBlack()) {
            pParent->SetBlack(false);
            pSibling->SetBlack(true);
            RaiseChild(ppRoot, pParent, !isGreater);
            pSibling = isGreater ? pParent->pLess : pParent->pGreater;
            path.turns = (path.turns << 1) | (isGreater ? 1 : 0);
            ++path.depth;
        }
        sead::TreeNode* pNear = isGreater ? pSibling->pGreater : pSibling->pLess;
        if (pNear != nullptr && !pNear->IsBlack()) {
            const bool isParentBlack = pParent->IsBlack();
            RaiseChild(ppRoot, pSibling, isGreater);
            RaiseChild(ppRoot, pParent, !isGreater);
            pNear->SetBlack(isParentBlack);
            pParent->SetBlack(true);
            pSibling->SetBlack(true);
            return;
        }
        sead::TreeNode* pFar = isGreater ? pSibling->pLess : pSibling->pGreater;
        if (pFar != nullptr && !pFar->IsBlack()) {
            const bool isParentBlack = pParent->IsBlack();
            RaiseChild(ppRoot, pParent, !isGreater);
            pSibling->SetBlack(isParentBlack);
            pParent->SetBlack(true);
            pFar->SetBlack(true);
            return;
        }
        pSibling->SetBlack(false);
        if (!pParent->IsBlack()) {
            pParent->SetBlack(true);
            return;
        }
        pParent = pParent->GetParent();
    } while (path.depth > 0);
}

/// The node takes an equal one's place (its children, parent and color); the old one is cut out
void ReplaceNode(sead::TreeNode** ppRoot, UnitTreeNode* pOld, UnitTreeNode* pNode, UnitTree** ppTree) {
    if (pOld == pNode) return;
    pNode->pGreater = pOld->pGreater;
    if (pNode->pGreater != nullptr) pNode->pGreater->SetParent(pNode);
    pNode->pLess = pOld->pLess;
    if (pNode->pLess != nullptr) pNode->pLess->SetParent(pNode);
    pNode->parentAndBlack = pOld->parentAndBlack;
    sead::TreeNode* pParent = pOld->GetParent();
    if (pParent == nullptr) {
        *ppRoot = pNode;
    } else if (pParent->pLess == pOld) {
        pParent->pLess = pNode;
    } else {
        pParent->pGreater = pNode;
    }
    pOld->pTree = nullptr;
    pOld->pLess = nullptr;
    pOld->pGreater = nullptr;
    --(*ppTree)->count;
}

/// The engine's strings' order (sead's, each string ended in its buffer first): the same string is not less
bool IsLess(sead::BufferedSafeString& a, sead::BufferedSafeString& b) {
    b.terminate();
    a.terminate();
    if (a.cstr() == b.cstr()) return false;
    return ComparePaths(a.cstr(), b.cstr()) < 0;
}

/// sead::Buffer's binary search by name (the item before the key: -1, after it: 1); the index, or -1
template <typename T>
s32 SearchByName(sead::Buffer<T>& buffer, T& key) {
    if (buffer.size() == 0) return -1;
    s32 low = 0;
    s32 high = buffer.size() - 1;
    while (low < high) {
        const s32 middle = (low + high) / 2;
        T& item = buffer[middle];
        if (IsLess(item.name, key.name)) {
            low = middle + 1;
        } else if (IsLess(key.name, item.name)) {
            high = middle - 1;
        } else {
            return middle;
        }
    }
    T& item = buffer[low];
    if (IsLess(item.name, key.name) || IsLess(key.name, item.name)) return -1;
    return low;
}

/// The name's index in the ordered names (sead's binary search: the same pointer, or neither name before the other);
/// -1 when none
s32 FindName(const sead::Buffer<const char*>& names, const char* pName) {
    const s32 count = names.size();
    if (count == 0) return -1;
    const char* const* ppNames = names.data();
    s32 low = 0;
    if (count >= 2) {
        s32 high = count - 1;
        do {
            const s32 middle = (high + low) / 2;
            const char* pAt = ppNames[middle];
            if (pAt == pName) return middle;
            if (ComparePaths(pAt, pName) < 0) {
                low = middle + 1;
            } else {
                if (ComparePaths(pName, pAt) >= 0) return middle;
                high = middle - 1;
            }
        } while (low < high);
    }
    const char* pAt = ppNames[low];
    if (pAt == pName) return low;
    if (ComparePaths(pAt, pName) < 0) return -1;
    return ComparePaths(pName, pAt) >= 0 ? low : -1;
}

}  // namespace

usize GetBoundedLength(const char* pString) {
    if (pString == nullptr) return 0;
    usize length = 0;
    while (pString[length] != '\0') {
        if (length == kMaxStringLength) return 0;
        ++length;
    }
    return length;
}

UnitTreeNode* UnitTree::Find(u32 hash, const char* pPath) const {
    sead::TreeNode* pNode = pRoot;
    while (pNode != nullptr) {
        UnitTreeNode* pUnitNode = static_cast<UnitTreeNode*>(pNode);
        if (hash == pUnitNode->hash) {
            if (pUnitNode->pKey == pPath) return pUnitNode;
            if (ComparePaths(pPath, pUnitNode->pKey) < 0) {
                pNode = pNode->pLess;
            } else if (ComparePaths(pUnitNode->pKey, pPath) < 0) {
                pNode = pNode->pGreater;
            } else {
                return pUnitNode;
            }
        } else {
            pNode = hash < pUnitNode->hash ? pNode->pLess : pNode->pGreater;
        }
    }
    return nullptr;
}

void InsertUnitNode(sead::TreeNode** ppRoot, UnitTreeNode* pNode, UnitTree** ppTree) {
    sead::TreeNode* pAt = *ppRoot;
    if (pAt == nullptr) {
        *ppRoot = pNode;
        return;
    }
    // down from the root: the path's turns kept (1: greater), the last one lowest
    const u32 hash = pNode->hash;
    u64 turns = 0;
    s32 depth = 0;
    for (;;) {
        UnitTreeNode* pAtUnit = static_cast<UnitTreeNode*>(pAt);
        bool isGreater;
        if (hash != pAtUnit->hash) {
            isGreater = hash > pAtUnit->hash;
        } else if (pNode->pKey == pAtUnit->pKey) {
            ReplaceNode(ppRoot, pAtUnit, pNode, ppTree);
            return;
        } else if (ComparePaths(pNode->pKey, pAtUnit->pKey) < 0) {
            isGreater = false;
        } else if (ComparePaths(pAtUnit->pKey, pNode->pKey) < 0) {
            isGreater = true;
        } else {
            ReplaceNode(ppRoot, pAtUnit, pNode, ppTree);
            return;
        }
        turns = (turns << 1) | (isGreater ? 1 : 0);
        ++depth;
        sead::TreeNode*& pNext = isGreater ? pAt->pGreater : pAt->pLess;
        if (pNext == nullptr) {
            pNext = pNode;
            break;
        }
        pAt = pNext;
    }
    pNode->pLess = nullptr;
    pNode->pGreater = nullptr;
    pNode->parentAndBlack = reinterpret_cast<uptr>(pAt);   // red
    if (depth < 2) return;

    // balanced upwards; the turns tell the sides (bit 0 the child's of its parent, bit 1 the parent's)
    sead::TreeNode* pChild = pNode;
    sead::TreeNode* pParent = pAt;
    for (;;) {
        if (pParent->IsBlack()) return;
        sead::TreeNode* pGrand = pParent->GetParent();
        const bool isParentGreater = (turns & 2) != 0;
        sead::TreeNode* pUncle = isParentGreater ? pGrand->pLess : pGrand->pGreater;
        if (pUncle == nullptr || pUncle->IsBlack()) {
            const bool isChildGreater = (turns & 1) != 0;
            if (isChildGreater != isParentGreater) {
                RaiseChild(ppRoot, pParent, isChildGreater);
                pParent = pChild;
            }
            RaiseChild(ppRoot, pGrand, isParentGreater);
            pParent->SetBlack(true);
            pGrand->SetBlack(false);
            return;
        }
        pParent->SetBlack(true);
        pUncle->SetBlack(true);
        pGrand->SetBlack(false);
        if (depth <= 3) return;
        turns >>= 2;
        depth -= 2;
        pChild = pGrand;
        pParent = pGrand->GetParent();
        if (pParent == nullptr) return;
    }
}

void EraseUnitNode(sead::TreeNode** ppRoot, UnitTreeNode* pNode, UnitTree** ppTree) {
    sead::TreeNode* pParent;   // where a black node may be missing below
    TreeTurns path;
    bool wasBlack;
    if (pNode->pGreater == nullptr || pNode->pLess == nullptr) {
        sead::TreeNode* pChild = pNode->pGreater != nullptr ? pNode->pGreater : pNode->pLess;
        pParent = pNode->GetParent();
        path = TraceTurns(pParent, pNode);
        Relink(ppRoot, pParent, pNode, pChild);
        if (pChild != nullptr) pChild->SetParent(pParent);
        wasBlack = pNode->IsBlack();
    } else {
        // the next node in order takes its place and its color
        sead::TreeNode* pNext = pNode->pGreater;
        while (pNext->pLess != nullptr) pNext = pNext->pLess;
        wasBlack = pNext->IsBlack();
        sead::TreeNode* pNextParent = pNext->GetParent();
        pNext->SetBlack(pNode->IsBlack());
        path = TraceTurns(pNextParent, pNext);
        if (pNext == pNode->pGreater) {
            sead::TreeNode* pOldParent = pNode->GetParent();
            Relink(ppRoot, pOldParent, pNode, pNext);
            pNext->SetParent(pOldParent);
            pNext->pLess = pNode->pLess;
            pNext->pLess->SetParent(pNext);
            pParent = pNext;
        } else {
            sead::TreeNode* pChild = pNext->pGreater;
            if (pChild == nullptr) {
                pNextParent->pLess = nullptr;
            } else {
                Relink(ppRoot, pNextParent, pNext, pChild);
                pChild->SetParent(pNextParent);
            }
            pNext->pGreater = pNode->pGreater;
            pNext->pLess = pNode->pLess;
            pNext->parentAndBlack = pNode->parentAndBlack;
            Relink(ppRoot, pNode->GetParent(), pNode, pNext);
            if (pNext->pLess != nullptr) pNext->pLess->SetParent(pNext);
            if (pNext->pGreater != nullptr) pNext->pGreater->SetParent(pNext);
            pParent = pNextParent;
        }
    }
    BalanceAfterErase(ppRoot, pParent, path, wasBlack);
    pNode->pTree = nullptr;
    pNode->pLess = nullptr;
    pNode->pGreater = nullptr;
    --(*ppTree)->count;
}

ExtensionEntry* FindExtension(ExtensionTable* pTable, const sead::SafeString* pPackName,
                              const sead::SafeString* pExtension) {
    ExtensionEntry key{};
    const char* pName = pExtension->cstr();
    key.name.copy(pName, static_cast<s32>(GetBoundedLength(pName)));

    // the pack's group first
    const char* pPack = pPackName->cstr();
    if (pPack != s_EmptyPath && pPack[0] != '\0') {
        ExtensionGroup groupKey{};
        groupKey.name.copy(pPack, static_cast<s32>(GetBoundedLength(pPack)));
        const s32 groupIndex = SearchByName(pTable->groups, groupKey);
        if (groupIndex >= 0) {
            ExtensionGroup& group = pTable->groups.get(groupIndex);
            const s32 index = SearchByName(group.entries, key);
            if (index >= 0) return &group.entries.get(index);
        }
    }
    ExtensionGroup* pDefault = pTable->pDefault;
    if (pDefault == nullptr) return nullptr;
    const s32 index = SearchByName(pDefault->entries, key);
    return index >= 0 ? &pDefault->entries.get(index) : nullptr;
}

s32 ResourceMgr::FindUnitTableIndex(const char* const* ppPath) const {
    const char* pScan = *ppPath;
    char c = *pScan;
    if (c == '\0') return 0;
    const ExtensionTable* pTable = pExtensions;

    // the first dot followed by an extension (no space or slash in it)
    const char* pAt;
    u32 steps = 0;
    for (;;) {
        s32 advance = 1;
        if (c == '.') {
            pAt = pScan + 1;
            u8 e = static_cast<u8>(*pAt);
            if (e == 0) return 0;
            bool isExtension = true;
            for (u32 i = 0; e != 0;) {
                const u32 bit = e - 0x20u;
                if (bit <= 0x3c && ((u64{1} << bit) & kNotInExtension) != 0) {
                    isExtension = false;
                    break;
                }
                if (i == kMaxStringLength) break;
                e = static_cast<u8>(pScan[2 + i]);
                ++i;
            }
            if (isExtension) break;
            advance = 2;
        } else if (c == '\0') {
            return 0;
        }
        if (++steps == kMaxPathSteps) return 0;
        pScan += advance;
        c = *pScan;
    }

    // that extension, else each later dot's rest
    for (u32 walked = 0;;) {
        const char at = *pAt;
        if (at == '\0') return 0;
        bool isAfterDot = walked == 0;
        if (!isAfterDot) {
            ++pAt;
            if (at == '.') {
                if (*pAt == '\0') return 0;
                isAfterDot = true;
            }
        }
        if (isAfterDot) {
            const s32 index = FindName(pTable->tableNames, pAt);
            if (index != -1) return index + 1;
            ++pAt;
        }
        if (++walked == kMaxPathSteps) return 0;
    }
}

}  // namespace engine::res
