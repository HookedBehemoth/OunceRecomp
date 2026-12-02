// What a model keeps of its baked lighting.
#pragma once

#include "gsys/gsys_BakeMaterials.h"
#include "nn/types.h"

namespace gsys {

/// The words the shaders find a model's baked records with, by data element
struct BakeWords {
    static constexpr u32 None = 0x2000000;
    static constexpr u32 Flag_Index = 1u << 30;
    static constexpr u32 Flag_FileIndex = 1u << 31;   // the index counts the files' places too
    static constexpr u32 IndexMask = 0xfffff;
    static constexpr u32 LevelMask = 0x3c000000;

    u32 words[2] = {None, None};
};
static_assert(sizeof(BakeWords) == 8);

/// A model's first record in one data element
struct BakeRecordRef {
    u8 reserved0[8] = {};
    u32 firstRecord = 0;   // +0x8
    s8 level = 15;         // +0xc
    u8 hasPlace = 0;       // +0xd: bit 0: firstRecord counts the file's place
    u8 reserved0e[2] = {};
};
static_assert(sizeof(BakeRecordRef) == 0x10);

/// A model's baked lighting: the file that has it (null: none) and where in the file
struct BakeEntry {
    static constexpr s32 ElementCount = 2;

    const BakeData* pData = nullptr;       // +0x00
    u64 guid = 0;                          // +0x08: the key
    u32 keyIndex = 0;                      // +0x10: the key
    u8 reserved14[4] = {};
    BakeRecordRef records[ElementCount];   // +0x18
    BakeModelId ids[ElementCount];         // +0x38: by element; a negative part: not in it

    bool IsInElement(s32 element) const { return ids[element].element >= 0 && ids[element].model >= 0; }
    /// bake_entry_words_build. checkMaterials: only of the elements whose materials fit the object's. usesFileIndices:
    /// the engine's g_84eb1958.
    void BuildWords(BakeWords& out, const BakeModelObject* pObject, bool checkMaterials, const BakeOptionTable& options,
                    bool usesFileIndices) const;
};
static_assert(sizeof(BakeEntry) == 0x40);
static_assert(NN_OFFSETOF(BakeEntry, records) == 0x18);
static_assert(NN_OFFSETOF(BakeEntry, ids) == 0x38);

}  // namespace gsys
