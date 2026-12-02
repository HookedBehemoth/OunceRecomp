#include "gsys/gsys_ModelOptions.h"
#include "sead/sead_StringUtil.h"

namespace gsys {

namespace {

constexpr char SwitchOn[] = "1";
constexpr char SwitchOff[] = "0";

/// The material's own choice of the option; null without one
const char* FindMaterialChoice(const MaterialShadingData& data, const MaterialOptionName& name) {
    if (data.pInfo == nullptr || data.pInfo->pOptionDic == nullptr) return nullptr;
    const s32 option = data.pInfo->pOptionDic->FindIndex(name.pText, name.length);
    if (option == nn::util::ResDic::Npos) return nullptr;
    const u32 choice = data.pIndices ? data.pIndices[data.firstIndex + option] : static_cast<u32>(option);
    if (data.pIndices && choice == MaterialShadingData::NoChoice) return nullptr;
    if (choice >= data.switchCount) return data.ppTexts[choice - data.switchCount]->text;
    return (data.pSwitches[choice / 32] >> (choice % 32)) & 1u ? SwitchOn : SwitchOff;
}

/// The default of the first shading model with the option
const char* FindDefaultChoice(const MaterialResource& material, const MaterialOptionName& name) {
    for (u32 i = 0; i < material.shadingModelCount; ++i) {
        const ShadingModelFile& file = *material.ppShadingModels[i]->pFile;
        if (file.pOptionDic == nullptr) continue;
        const s32 index = file.pOptionDic->FindIndex(name.pText, name.length);
        if (index == nn::util::ResDic::Npos) continue;
        const ShadingOption& option = file.pOptions[index];
        // (the dictionary's first entry is its root)
        return option.pChoices ? option.pChoices->entries[option.defaultChoice + 1].pKey->text : nullptr;
    }
    return nullptr;
}

}  // namespace

const char* GetMaterialOptionString(const MaterialResource* pMaterial, const MaterialOptionName& name) {
    const MaterialShadingData* pData = pMaterial->pRenderInfos->pShadingData;
    if (pData == nullptr) return nullptr;
    if (const char* pChoice = FindMaterialChoice(*pData, name)) return pChoice;
    return FindDefaultChoice(*pMaterial, name);
}

u32 GetMaterialOptionBool(const MaterialResource* pMaterial, const MaterialOptionName& name) {
    const char* pText = GetMaterialOptionString(pMaterial, name);
    s32 value;
    return pText && sead::StringUtil::tryParseS32(&value, pText) && value != 0 ? 1 : 0;
}

}  // namespace gsys
