// Whether a baked lighting entry fits a model's materials.
#pragma once

#include "nn/types.h"
#include "nn/util/util_ResDic.h"

namespace gsys {

/// A material of a model resource
struct BakeResMaterial {
    u8 reserved00[0x38] = {};
    const nn::util::ResDic* pOptions = nullptr;   // +0x38: its samplers by name; null: none
    u8 reserved40[0x60] = {};
    u16 index = 0;                                // +0xa0
};
static_assert(NN_OFFSETOF(BakeResMaterial, pOptions) == 0x38);
static_assert(NN_OFFSETOF(BakeResMaterial, index) == 0xa0);

/// A material of a model
struct BakeModelMaterial {
    const BakeResMaterial* pRes = nullptr;   // +0x0
    u8 reserved08[0x78] = {};
};
static_assert(sizeof(BakeModelMaterial) == 0x80);

/// A model's materials
struct BakeModel {
    u8 reserved000[0xf6] = {};
    u16 materialCount = 0;                                    // +0xf6
    u8 reserved0f8[0x10] = {};
    const BakeModelMaterial* pMaterials = nullptr;            // +0x108: used when there is no list
    const BakeModelMaterial* const* ppMaterials = nullptr;    // +0x110: the list, null: none

    const BakeModelMaterial& GetMaterial(s32 index) const {
        return ppMaterials != nullptr ? *ppMaterials[index] : pMaterials[index];
    }
};
static_assert(NN_OFFSETOF(BakeModel, materialCount) == 0xf6);
static_assert(NN_OFFSETOF(BakeModel, ppMaterials) == 0x110);

/// A drawable object (the slots without a name are not used here).
struct BakeModelObject {
    virtual const BakeModel* AsModel() const = 0;   // the cast; null: another class
    virtual void unkSlot08() const = 0;
    virtual void unkSlot10() const = 0;
    virtual void unkSlot18() const = 0;
    virtual void unkSlot20() const = 0;
    virtual void unkSlot28() const = 0;
    virtual void unkSlot30() const = 0;
    virtual void unkSlot38() const = 0;
    virtual void unkSlot40() const = 0;
    virtual void unkSlot48() const = 0;
    virtual void unkSlot50() const = 0;
    virtual void unkSlot58() const = 0;
    virtual void unkSlot60() const = 0;
    virtual void unkSlot68() const = 0;
    virtual void unkSlot70() const = 0;
    virtual void unkSlot78() const = 0;
    virtual void unkSlot80() const = 0;
    virtual void unkSlot88() const = 0;
    virtual void unkSlot90() const = 0;
    virtual void unkSlot98() const = 0;
    virtual void unkSlota0() const = 0;
    virtual void unkSlota8() const = 0;
    virtual void unkSlotb0() const = 0;
    virtual void unkSlotb8() const = 0;
    virtual void unkSlotc0() const = 0;
    virtual s32 GetShapeCount() const = 0;                 // +0xc8
    virtual void unkSlotd0() const = 0;
    virtual const char* GetShapeName(s32 index) const = 0;   // +0xd8
};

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

    bool IsValid() const { return guid != 0 && check != 0; }
};
static_assert(sizeof(BakeKey) == 0x10);

/// The key of a model's id ("<number>_<number>")
BakeKey MakeBakeKey(const char* pId);

/// One kind of bake data
struct BakeDataElement {
    virtual s32 GetType() const = 0;   // 1 to 5
    virtual void unkSlot08() const = 0;
    virtual void unkSlot10() const = 0;
    virtual void unkSlot18() const = 0;
    virtual void unkSlot20() const = 0;
    virtual void unkSlot28() const = 0;
    virtual void unkSlot30() const = 0;
    virtual s32 GetGroup() const = 0;                                  // +0x38
    virtual const BakeModelEntry* FindModelByKey(const BakeKey& key) const = 0;   // +0x40
    virtual s32 FindModelIndex(const BakeKey& key) const = 0;          // +0x48: negative: none
    virtual const BakeModelEntry* FindModel(s32 index) const = 0;      // +0x50
    virtual void unkSlot58() const = 0;
    /// False: the shape is not baked
    virtual bool FindMaterial(BakeMaterialInfo* pOut, const BakeModelEntry& entry, const char* const& pShapeName) const = 0;   // +0x60
    /// False: the model has no records
    virtual bool GetRecordRef(BakeRecordRef* pOut, const BakeModelEntry& entry) const = 0;   // +0x68
};

/// The bake data
struct BakeData {
    virtual bool IsLoaded() const = 0;
    virtual void unkSlot08() const = 0;
    virtual void unkSlot10() const = 0;
    virtual void unkSlot18() const = 0;
    virtual s32 GetElementCount() const = 0;                           // +0x20
    virtual const BakeDataElement* GetElement(s32 index) const = 0;    // +0x28
    virtual s32 GetLevel() const = 0;                                  // +0x30: lower: finer
    virtual void unkSlot38() const = 0;
    virtual void unkSlot40() const = 0;
    virtual void unkSlot48() const = 0;
    virtual void unkSlot50() const = 0;
    virtual void AddReference() const = 0;                             // +0x58
    virtual void RemoveReference() const = 0;                          // +0x60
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

/// The options, TypeCount per group (*[g_84cd9270])
struct BakeOptionTable {
    static constexpr s32 TypeCount = 6;

    s32 count = 0;                   // +0x0
    u8 pad4[4] = {};
    BakeOption* pOptions = nullptr;  // +0x8
};

/// The option the element's kind needs, null: none, or it is off
const BakeOption* FindEnabledBakeOption(const BakeDataElement& element, const BakeOptionTable& options);

/// Whether the baked lighting of the id fits the model: the same materials, and at least one with the option the data
/// needs (bake_entry_material_check).
bool CheckBakeMaterials(const BakeData& data, const BakeModelObject* pObject, const BakeModelId& id,
                        const BakeOptionTable& options);

}  // namespace gsys
