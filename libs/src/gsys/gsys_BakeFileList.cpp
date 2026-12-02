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

}  // namespace gsys
