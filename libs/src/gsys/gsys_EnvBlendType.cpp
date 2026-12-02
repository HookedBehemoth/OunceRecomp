#include "gsys/gsys_EnvBlendType.h"

namespace gsys {

const agl::utl::ParameterTypeId WmGlobalParamTypeId{&WmGlobalParamTypeId};

const WmParamSet* WmParamSet::s_pInstance = nullptr;

EnvBlendType EnvBlendTypeArray::Get(u32 index) const {
    const EnvBlendTypeArray* pArray = this;
    while ((pArray->GetEntry(index).isSet & 1) == 0 && pArray->pParent != nullptr) pArray = pArray->pParent;
    return pArray->GetEntry(index).type;
}

const WmGlobalParam* WmParamSet::FindGlobalParam() const {
    if (pRoot == nullptr || pRoot->pParam == nullptr || itemCount == 0) return nullptr;
    s32 low = 0;
    s32 high = itemCount - 1;
    while (low < high) {
        const s32 middle = (low + high) >> 1;
        const u32 key = ppItems[middle]->key;
        if (key == Key_WmGlobalParam) {
            low = middle;
            break;
        }
        if (key < Key_WmGlobalParam) {
            low = middle + 1;
        } else {
            high = middle - 1;
        }
    }
    const Item& item = *ppItems[low];
    if (item.key != Key_WmGlobalParam || item.pResource == nullptr) return nullptr;
    return static_cast<const WmGlobalParam*>(item.pResource->pParam);
}

const WmGlobalParam& WmParamSet::GetGlobalParam() {
    if (s_pInstance == nullptr) return GetStaticWmGlobalParam();
    if (const WmGlobalParam* pParam = s_pInstance->FindGlobalParam()) return *pParam;
    return *static_cast<const WmGlobalParam*>(FindDefaultParam("game__wm__WmGlobalParam"));
}

EnvBlendType GetEnvBlendType(s32 index) {
    const WmParamSet* pSet = WmParamSet::s_pInstance;
    if (pSet == nullptr) return EnvBlendType::Linear;
    const WmGlobalParam* pParam = pSet->FindGlobalParam();
    if (pParam == nullptr) {
        pParam = static_cast<const WmGlobalParam*>(FindDefaultParam("game__wm__WmGlobalParam"));
        if (pParam == nullptr) return EnvBlendType::Linear;
    }
    const EnvBlendTypeArray& types = agl::utl::GetInheritedValue(pParam, &WmGlobalParam::blendTypes,
                                                                 &WmGlobalParam::ownBlendTypes, WmGlobalParamTypeId);
    return types.Get(static_cast<u32>(index));
}

}  // namespace gsys
