#include "gsys/gsys_BakeMaterials.h"

#include <cstring>

namespace gsys {

namespace {

bool HasOption(const BakeResMaterial& material, const BakeOption& option) {
    option.pName[option.nameCapacity - 1] = 0;
    if (material.pOptions == nullptr) return false;
    const u32 length = static_cast<u32>(std::strlen(option.pName));
    return material.pOptions->FindIndex(option.pName, length) != nn::util::ResDic::Npos;
}

}  // namespace

const BakeOption* FindEnabledBakeOption(const BakeDataElement& element, const BakeOptionTable& options) {
    const s32 type = element.GetType();
    const s32 group = element.GetGroup();
    if (type == 0 || type > 5) return nullptr;
    const s32 index = group * BakeOptionTable::TypeCount + type;
    if (index >= options.count) return nullptr;
    const BakeOption& option = options.pOptions[index >= 0 ? index : 0];
    return option.enabled != 0 ? &option : nullptr;
}

bool CheckBakeMaterials(const BakeData& data, const BakeModelObject* pObject, const BakeModelId& id,
                        const BakeOptionTable& options) {
    if (pObject == nullptr) return false;
    const BakeModel* pModel = pObject->AsModel();
    if (pModel == nullptr) return false;
    const BakeDataElement* pElement = data.GetElement(id.element);
    if (pElement == nullptr) return false;
    const BakeModelEntry* pEntry = pElement->FindModel(id.model);
    if (pEntry == nullptr) return false;
    const BakeOption* pOption = FindEnabledBakeOption(*pElement, options);
    if (pOption == nullptr) return false;
    if (pEntry->materialCount >= 0 && pEntry->materialCount != pModel->materialCount) return false;

    s32 found = 0;
    const s32 count = pObject->GetShapeCount();
    for (s32 i = 0; i < count; ++i) {
        const char* pShapeName = pObject->GetShapeName(i);
        BakeMaterialInfo info;
        if (!pElement->FindMaterial(&info, *pEntry, pShapeName)) continue;
        const BakeResMaterial& material = *pModel->GetMaterial(i).pRes;
        const bool hasOption = HasOption(material, *pOption);
        if (info.index >= 0 && info.index != material.index) return false;
        if (hasOption) ++found;
    }
    return found > 0;
}

}  // namespace gsys
