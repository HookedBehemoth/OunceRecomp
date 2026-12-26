#include "gsys/gsys_BakeMaterials.h"

#include <cstring>

#include "gsys/gsys_ModelUnit.h"
#include "nn/util/util_ResDic.h"

namespace gsys {

namespace {

bool HasOption(const MaterialShading& material, const BakeOption& option) {
    option.pName[option.nameCapacity - 1] = 0;
    if (material.pSamplerDic == nullptr) return false;
    const u32 length = static_cast<u32>(std::strlen(option.pName));
    return material.pSamplerDic->FindIndex(option.pName, length) != nn::util::ResDic::Npos;
}

}  // namespace

const BakeOption* FindEnabledBakeOption(const BakeDataElement& element) {
    const BakeOptionTable& options = *s_pBakeOptions;
    const s32 type = element.GetType();
    const s32 group = element.GetGroup();
    if (type == 0 || type > 5) return nullptr;
    const s32 index = group * BakeOptionTable::TypeCount + type;
    if (index >= options.count) return nullptr;
    const BakeOption& option = options.pOptions[index >= 0 ? index : 0];
    return option.enabled != 0 ? &option : nullptr;
}

bool CheckBakeMaterials(const BakeData& data, const ModelUnit* pUnit, const BakeModelId& id) {
    if (pUnit == nullptr) return false;
    const ModelUnit* pModel = pUnit->AsPlacementModel();
    if (pModel == nullptr) return false;
    const BakeDataElement* pElement = data.GetElement(id.element);
    if (pElement == nullptr) return false;
    const BakeModelEntry* pEntry = pElement->FindModel(id.model);
    if (pEntry == nullptr) return false;
    const BakeOption* pOption = FindEnabledBakeOption(*pElement);
    if (pOption == nullptr) return false;
    if (pEntry->materialCount >= 0 && pEntry->materialCount != pModel->materialCount) return false;

    s32 found = 0;
    const s32 count = pUnit->GetMaterialCount();
    for (s32 i = 0; i < count; ++i) {
        const char* pName = pUnit->GetMaterialName(i);
        BakeMaterialInfo info;
        if (!pElement->FindMaterial(&info, *pEntry, pName)) continue;
        const MaterialShading& material = *pModel->GetMaterial(i)->pShading;
        const bool hasOption = HasOption(material, *pOption);
        if (info.index >= 0 && info.index != material.index) return false;
        if (hasOption) ++found;
    }
    return found > 0;
}

}  // namespace gsys
