// What a model keeps of its baked lighting.
#pragma once

#include "gsys/gsys_BakeMaterials.h"
#include "nn/os/os_Mutex.h"
#include "nn/types.h"
#include "sead/sead_Buffer.h"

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
    BakeKey key;                           // +0x08
    BakeRecordRef records[ElementCount];   // +0x18
    BakeModelId ids[ElementCount];         // +0x38: by element; a negative part: not in it

    bool IsInElement(s32 element) const { return ids[element].element >= 0 && ids[element].model >= 0; }
    /// bake_entry_resolve: the file as its own, and where it is in the file; false: none of it
    bool Resolve(const BakeData* pFile, const BakeOptionTable& options, bool usesFileIndices);
    /// bake_entry_words_build. checkMaterials: only of the elements whose materials fit the object's. usesFileIndices:
    /// the engine's g_84eb1958.
    void BuildWords(BakeWords& out, const BakeModelObject* pObject, bool checkMaterials, const BakeOptionTable& options,
                    bool usesFileIndices) const;

private:
    bool TakeFile(const BakeData* pFile, const BakeOptionTable& options);
};
static_assert(sizeof(BakeEntry) == 0x40);
static_assert(NN_OFFSETOF(BakeEntry, records) == 0x18);
static_assert(NN_OFFSETOF(BakeEntry, ids) == 0x38);

/// The loaded files
struct BakeFileList {
    u8 reserved00[8] = {};
    u32 configFlags = 0;                 // +0x08: game::PreActorBakes::ConfigFlag_*
    u8 reserved0c[4] = {};
    s32 instanceRow = 0;                 // +0x10: the row of an instance its words go to
    s32 fileCount = 0;                   // +0x14
    u8 reserved18[8] = {};
    nn::os::MutexType mutex;             // +0x20
    sead::Buffer<const BakeData*> files{};   // +0x40: null: a free place

    /// bake_entry_bind: the entry's file becomes the first one that has its model, finer than the one it has
    bool Bind(BakeEntry& entry, const BakeModelObject* pObject, const BakeOptionTable& options, bool usesFileIndices);
    /// bake_entry_bind_check: whether the entry's file is gone, or a finer one has its model
    bool IsBindOutdated(const BakeEntry& entry, const BakeModelObject* pObject, const BakeOptionTable& options);
};
static_assert(NN_OFFSETOF(BakeFileList, fileCount) == 0x14);
static_assert(NN_OFFSETOF(BakeFileList, mutex) == 0x20);
static_assert(NN_OFFSETOF(BakeFileList, files) == 0x40);

}  // namespace gsys
