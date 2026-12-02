#include "gsys/gsys_BakeEntry.h"

namespace gsys {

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
