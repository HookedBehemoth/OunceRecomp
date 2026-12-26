#include "sead/sead_TreeMap.h"

namespace sead {

namespace {

bool IsRed(const TreeNode* pNode) {
    return pNode && !pNode->IsBlack();
}

}  // namespace

void TreeBase::Replace(TreeNode* pParent, const TreeNode* pOld, TreeNode* pNew) {
    if (pParent == nullptr) {
        pRoot = pNew;
    } else if (pParent->pLess == pOld) {
        pParent->pLess = pNew;
    } else {
        pParent->pGreater = pNew;
    }
    if (pNew) pNew->SetParent(pParent);
}

void TreeBase::RotateToLess(TreeNode& node) {
    TreeNode* pUp = node.pGreater;
    node.pGreater = pUp->pLess;
    if (node.pGreater) node.pGreater->SetParent(&node);
    Replace(node.GetParent(), &node, pUp);
    pUp->pLess = &node;
    node.SetParent(pUp);
}

void TreeBase::RotateToGreater(TreeNode& node) {
    TreeNode* pUp = node.pLess;
    node.pLess = pUp->pGreater;
    if (node.pLess) node.pLess->SetParent(&node);
    Replace(node.GetParent(), &node, pUp);
    pUp->pGreater = &node;
    node.SetParent(pUp);
}

void TreeBase::RaiseChild(TreeNode& node, bool lessChild) {
    if (lessChild) {
        RotateToGreater(node);
    } else {
        RotateToLess(node);
    }
}

void TreeBase::Link(TreeNode& node, TreeNode* pParent, bool less) {
    node.pLess = nullptr;
    node.pGreater = nullptr;
    node.parentAndBlack = 0;
    node.SetParent(pParent);
    if (pParent == nullptr) {
        pRoot = &node;
    } else if (less) {
        pParent->pLess = &node;
    } else {
        pParent->pGreater = &node;
    }
    BalanceAfterLink(&node);
    pRoot->SetBlack(true);
}

void TreeBase::TakePlace(TreeNode& node, const TreeNode& old) {
    node.pLess = old.pLess;
    node.pGreater = old.pGreater;
    if (node.pLess) node.pLess->SetParent(&node);
    if (node.pGreater) node.pGreater->SetParent(&node);
    node.SetBlack(old.IsBlack());
    Replace(old.GetParent(), &old, &node);
}

void TreeBase::BalanceAfterLink(TreeNode* pNode) {
    for (;;) {
        TreeNode* pParent = pNode->GetParent();
        if (!IsRed(pParent)) return;
        TreeNode* pGrand = pParent->GetParent();
        if (pGrand == nullptr) return;
        const bool parentLess = pGrand->pLess == pParent;
        TreeNode* pUncle = parentLess ? pGrand->pGreater : pGrand->pLess;
        if (IsRed(pUncle)) {
            pParent->SetBlack(true);
            pUncle->SetBlack(true);
            pGrand->SetBlack(false);
            pNode = pGrand;
            continue;
        }
        const bool nodeLess = pParent->pLess == pNode;
        if (nodeLess != parentLess) {
            RaiseChild(*pParent, nodeLess);
            pParent = pNode;
        }
        RaiseChild(*pGrand, parentLess);
        pParent->SetBlack(true);
        pGrand->SetBlack(false);
        return;
    }
}

void TreeBase::Unlink(TreeNode& node) {
    TreeNode* pChild;    // what comes to the place of the node taken out
    TreeNode* pParent;   // and its parent
    bool black;          // the color taken out
    if (node.pLess == nullptr || node.pGreater == nullptr) {
        pChild = node.pGreater ? node.pGreater : node.pLess;
        pParent = node.GetParent();
        black = node.IsBlack();
        Replace(pParent, &node, pChild);
    } else {
        // the next greater node takes the node's place and color
        TreeNode* pNext = node.pGreater;
        while (pNext->pLess) pNext = pNext->pLess;
        pChild = pNext->pGreater;
        pParent = pNext->GetParent();
        black = pNext->IsBlack();
        pNext->SetBlack(node.IsBlack());
        if (pParent == &node) {
            pParent = pNext;
        } else {
            Replace(pParent, pNext, pChild);
            pNext->pGreater = node.pGreater;
            pNext->pGreater->SetParent(pNext);
        }
        pNext->pLess = node.pLess;
        pNext->pLess->SetParent(pNext);
        Replace(node.GetParent(), &node, pNext);
    }
    if (black) BalanceAfterUnlink(pChild, pParent);
    if (pRoot) pRoot->SetBlack(true);
}

void TreeBase::BalanceAfterUnlink(TreeNode* pChild, TreeNode* pParent) {
    while (pParent) {
        if (IsRed(pChild)) {
            pChild->SetBlack(true);
            return;
        }
        const bool less = pParent->pLess == pChild;
        TreeNode* pSibling = less ? pParent->pGreater : pParent->pLess;
        if (IsRed(pSibling)) {
            pParent->SetBlack(false);
            pSibling->SetBlack(true);
            RaiseChild(*pParent, !less);
            pSibling = less ? pParent->pGreater : pParent->pLess;
        }
        TreeNode* pNear = less ? pSibling->pLess : pSibling->pGreater;
        TreeNode* pFar = less ? pSibling->pGreater : pSibling->pLess;
        const bool parentBlack = pParent->IsBlack();
        if (IsRed(pNear)) {
            RaiseChild(*pSibling, less);
            RaiseChild(*pParent, !less);
            pNear->SetBlack(parentBlack);
            pParent->SetBlack(true);
            pSibling->SetBlack(true);
            return;
        }
        if (IsRed(pFar)) {
            RaiseChild(*pParent, !less);
            pSibling->SetBlack(parentBlack);
            pParent->SetBlack(true);
            pFar->SetBlack(true);
            return;
        }
        pSibling->SetBlack(false);
        pChild = pParent;
        pParent = pParent->GetParent();
    }
}

}  // namespace sead
