#include "gsys/gsys_BakeEntry.h"

namespace gsys {

namespace {

/// Whether the file has the key's model for the object's materials
bool HasModel(const BakeData& file, const BakeKey& key, const BakeModelObject* pObject, const BakeOptionTable& options) {
    s32 found = 0;
    for (s32 i = 0; i < BakeEntry::ElementCount; ++i) {
        if (i >= file.GetElementCount()) continue;
        const BakeDataElement* pElement = file.GetElement(i);
        if (pElement == nullptr) continue;
        const s32 model = pElement->FindModelIndex(key);
        if (model < 0) continue;
        BakeModelId id = {};
        id.element = i;
        id.model = model & 0xfffff;
        if (CheckBakeMaterials(file, pObject, id, options)) ++found;
    }
    return found != 0;
}

/// Whether the file could take the place of the entry's
bool IsCandidate(const BakeEntry& entry, const BakeData& file) {
    if (!entry.key.IsValid()) return false;
    if (entry.pData == nullptr) return true;
    return entry.pData != &file && entry.pData->GetLevel() > file.GetLevel();
}

}  // namespace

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

bool BakeFileList::Bind(BakeEntry& entry, const BakeModelObject* pObject, const BakeOptionTable& options,
                        bool usesFileIndices) {
    nn::os::LockMutex(&mutex);
    bool isBound = false;
    if (fileCount > 0) {
        for (const BakeData* pFile : files) {
            if (pFile == nullptr || !IsCandidate(entry, *pFile)) continue;
            if (!HasModel(*pFile, entry.key, pObject, options)) continue;
            isBound = entry.Resolve(pFile, options, usesFileIndices);
            if (isBound) break;
        }
    }
    nn::os::UnlockMutex(&mutex);
    return isBound;
}

bool BakeFileList::IsBindOutdated(const BakeEntry& entry, const BakeModelObject* pObject,
                                  const BakeOptionTable& options) {
    nn::os::LockMutex(&mutex);
    bool isOutdated = true;
    if (fileCount > 0) {
        if (entry.pData == nullptr) {
            isOutdated = false;
        } else {
            for (const BakeData* pFile : files) {
                if (pFile == nullptr) continue;
                if (IsCandidate(entry, *pFile) && HasModel(*pFile, entry.key, pObject, options)) break;
                if (entry.pData == pFile) {
                    isOutdated = false;
                    break;
                }
            }
        }
    }
    nn::os::UnlockMutex(&mutex);
    return isOutdated;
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
