#include "gsys/gsys_BakeEntry.h"

namespace gsys {

bool BakeEntry::TakeFile(const BakeData* pFile, const BakeOptionTable& options) {
    if (pFile == nullptr) return false;
    if (pData == pFile) return true;
    if (!pFile->IsLoaded()) return false;
    if (pData != nullptr) return false;

    s32 found = 0;
    const s32 count = pFile->GetElementCount();
    for (s32 i = 0; i < count; ++i) {
        const BakeDataElement* pElement = pFile->GetElement(i);
        if (pElement == nullptr || pElement->FindModelByKey(key) == nullptr) continue;
        if (FindEnabledBakeOption(*pElement, options) != nullptr) ++found;
    }
    if (found == 0) return false;
    pData = pFile;
    pFile->AddReference();
    return true;
}

bool BakeEntry::Resolve(const BakeData* pFile, const BakeOptionTable& options, bool usesFileIndices) {
    if (!key.IsValid() || !TakeFile(pFile, options)) return false;

    s32 found = 0;
    const s32 count = pData->GetElementCount();
    for (s32 i = 0; i < count && i < ElementCount; ++i) {
        const BakeDataElement* pElement = pData->GetElement(i);
        if (pElement == nullptr) continue;
        const s32 model = pElement->FindModelIndex(key);
        const BakeModelEntry* pModel = pElement->FindModel(model);
        if (pModel == nullptr || !pElement->GetRecordRef(&records[i], *pModel)) continue;
        if (usesFileIndices && !(records[i].hasPlace & 1)) continue;
        ids[i].element = i;
        ids[i].model = model & 0xfffff;
        ++found;
    }
    if (found > 0) return true;
    pData->RemoveReference();
    pData = nullptr;
    return false;
}

void BakeEntry::BuildWords(BakeWords& out, const BakeModelObject* pObject, bool checkMaterials,
                           const BakeOptionTable& options, bool usesFileIndices) const {
    out.words[0] = 0;
    out.words[1] = 0;
    if (pData == nullptr) return;
    for (s32 i = 0; i < ElementCount; ++i) {
        out.words[i] = BakeWords::None;
        if (!IsInElement(i)) continue;
        if (checkMaterials && !CheckBakeMaterials(*pData, pObject, ids[i], options)) continue;
        const u32 index = records[i].firstRecord & BakeWords::IndexMask;
        if (usesFileIndices) {
            out.words[i] = BakeWords::Flag_FileIndex | index;
        } else {
            out.words[i] = BakeWords::Flag_Index | (static_cast<u32>(15 - records[i].level) & BakeWords::LevelMask) | index;
        }
    }
}

}  // namespace gsys
