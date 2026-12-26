// Whether a baked lighting entry fits a model's materials.
#pragma once

#include "engine/engine_Boundary.h"
#include "nn/gfx/gfx_CommandEnum.h"
#include "nn/types.h"

namespace gsys {

struct ModelUnit;       // gsys_ModelUnit.h

/// A model's entry in the bake data
struct BakeModelEntry {
    s32 reserved00 = 0;
    u8 reserved04[0x20] = {};
    s32 materialCount = 0;   // +0x24: negative: any
};
static_assert(NN_OFFSETOF(BakeModelEntry, materialCount) == 0x24);

/// What the bake data says about one material
struct BakeMaterialInfo {
    u8 reserved00[0x18] = {};
    s32 index = 0;           // +0x18: negative: any
};

struct BakeRecordRef;   // gsys_BakeEntry.h

/// What a model is found by in the bake data
struct BakeKey {
    u64 guid = 0;    // 0: none
    u32 check = 0;   // 0: none

    BakeKey() = default;
    BakeKey(u64 guid, u32 check) : guid(guid), check(check) {}
    // (the game's class is not trivially copyable: MakeBakeKey's result is in memory)
    BakeKey(const BakeKey& other) : guid(other.guid), check(other.check) {}
    BakeKey& operator=(const BakeKey&) = default;

    bool IsValid() const { return guid != 0 && check != 0; }
};
static_assert(sizeof(BakeKey) == 0x10);

/// One kind of bake data: a file's (BakeFileElement), or a slot's records, which answer with their file's
/// (BakeRecordRange)
struct GUEST_CLASS(vt_bake_data_element, vt_bake_record_range) BakeDataElement {
    GUEST_VIRTUAL(0x0) s32 GetType() const;   // 1 to 5
    GUEST_VIRTUAL(0x10) s32 GetTextureCount() const;
    /// A texture's name, the empty one out of range
    GUEST_VIRTUAL(0x18) const char* GetTextureName(s32 index) const;
    GUEST_VIRTUAL(0x38) s32 GetGroup() const;
    /// Null without one
    GUEST_VIRTUAL(0x40) const BakeModelEntry* FindModelByKey(const BakeKey& key) const;
    /// Negative without one
    GUEST_VIRTUAL(0x48) s32 FindModelIndex(const BakeKey& key) const;
    GUEST_VIRTUAL(0x50) const BakeModelEntry* FindModel(s32 index) const;
    /// False: the material is not baked
    GUEST_VIRTUAL(0x60) bool FindMaterial(BakeMaterialInfo* pOut, const BakeModelEntry& entry,
                                          const char* const& pMaterialName) const;
    /// False: the model has no records
    GUEST_VIRTUAL(0x68) bool GetRecordRef(BakeRecordRef* pOut, const BakeModelEntry& entry) const;
    GUEST_VIRTUAL(0x70) s32 GetRecordCount() const;
    /// Its records written at *ppCursor, which it moves past them, with the textures' handles; whether it could
    GUEST_VIRTUAL(0x88) bool FillRecords(u8** ppCursor, const nn::gfx::DescriptorHandle* pHandles, s32 handleCount) const;
};

/// A loaded bake file with its records (BakeRecordSlot)
struct GUEST_CLASS(vt_bake_record_slot) BakeData {
    GUEST_VIRTUAL(0x0) bool IsLoaded() const;
    GUEST_VIRTUAL(0x20) s32 GetElementCount() const;
    GUEST_VIRTUAL(0x28) const BakeDataElement* GetElement(s32 index) const;
    GUEST_VIRTUAL(0x30) s32 GetLevel() const;   // lower: finer
    GUEST_VIRTUAL(0x58) void AddReference() const;
    GUEST_VIRTUAL(0x60) void RemoveReference() const;
};

/// A baked model's id: the data element and the model in it
struct BakeModelId {
    s32 element : 3 = -1;   // negative: none
    s32 model : 21 = -1;
    s32 unk24 : 8 = 0;
};
static_assert(sizeof(BakeModelId) == 4);

/// The material option (a sampler of that name) a kind of bake data needs
struct BakeOption {
    char* pName = nullptr;   // +0x0: ends at nameCapacity at the latest
    s32 nameCapacity = 0;    // +0x8
    u8 reserved0c[0x54] = {};
    u32 enabled = 0;         // +0x60
    u8 pad64[4] = {};
};
static_assert(NN_OFFSETOF(BakeOption, enabled) == 0x60);
static_assert(sizeof(BakeOption) == 0x68);

/// The options, TypeCount per group
struct BakeOptionTable {
    static constexpr s32 TypeCount = 6;

    s32 count = 0;                   // +0x0
    u8 pad4[4] = {};
    BakeOption* pOptions = nullptr;  // +0x8
};
extern const BakeOptionTable* const s_pBakeOptions;

/// The option the element's kind needs, null: none, or it is off
const BakeOption* FindEnabledBakeOption(const BakeDataElement& element);

/// Whether the baked lighting of the id fits the model: the same materials, and at least one with the option the data
/// needs
GUEST_REPLACE() bool CheckBakeMaterials(const BakeData& data, const ModelUnit* pUnit, const BakeModelId& id);

}  // namespace gsys
