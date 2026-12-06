#include "agl/agl_Parameter.h"

namespace agl::utl {

const ParameterNode* GetParentNode(const ParameterNode* pNode, const ParameterTypeId& type, ParameterCastFn castFn) {
    if (!pNode || !castFn) return nullptr;
    if (pNode->hasParent == 0) return nullptr;
    const ParameterNodeLink* pLink = pNode->pParentLink;
    if (!pLink) return nullptr;
    if (pLink->generation != pNode->linkGeneration) return nullptr;
    const void* pObject = pLink->pObject;
    if (!pObject) return nullptr;
    return castFn(pObject, type);
}

const f32* GetInheritedStaticOffset(const ParameterNode* pNode, const ParameterTypeId& type, ParameterCastFn castFn) {
    if (!pNode) return nullptr;
    if ((pNode->ownStaticOffset & kOwnParameterValue) != 0) return &pNode->staticOffset;
    for (;;) {
        const ParameterNode* pParent = GetParentNode(pNode, type, castFn);
        if (!pParent) break;
        pNode = pParent;
        if ((pNode->ownStaticOffset & kOwnParameterValue) != 0) break;
    }
    return &pNode->staticOffset;
}

const f32* GetInheritedFovyScale(const ParameterNode* pNode, const ParameterTypeId& type, ParameterCastFn castFn) {
    if (!pNode) return nullptr;
    if ((pNode->ownFovyScale & kOwnParameterValue) != 0) return &pNode->fovyScale;
    const ParameterNode* pParent = GetParentNode(pNode, type, castFn);
    if (!pParent) return &pNode->fovyScale;
    return GetInheritedFovyScale(pParent, type, castFn);
}

const f32* GetInheritedMaxLevelDistScale(const ParameterNode* pNode, const ParameterTypeId& type,
                                         ParameterCastFn castFn) {
    if (!pNode) return nullptr;
    if ((pNode->ownMaxLevelDistScale & kOwnParameterValue) != 0) return &pNode->maxLevelDistScale;
    for (;;) {
        const ParameterNode* pParent = GetParentNode(pNode, type, castFn);
        if (!pParent) break;
        pNode = pParent;
        if ((pNode->ownMaxLevelDistScale & kOwnParameterValue) != 0) break;
    }
    return &pNode->maxLevelDistScale;
}

}  // namespace agl::utl
