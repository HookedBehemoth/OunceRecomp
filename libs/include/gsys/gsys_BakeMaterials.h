// Whether a baked lighting entry fits a model's materials.
#pragma once

#include "nn/types.h"
#include "nn/util/util_ResDic.h"

namespace gsys {

/// A material of a model resource
struct BakeResMaterial {
    u8 reserved00[0x38] = {};
    const nn::util::ResDic* pOptions = nullptr;   // +0x38: null: none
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
    s32 unk00 = 0;
    u8 reserved04[0x20] = {};
    s32 materialCount = 0;   // +0x24: negative: any
};
static_assert(NN_OFFSETOF(BakeModelEntry, materialCount) == 0x24);

/// What the bake data says about one material
struct BakeMaterialInfo {
    u8 reserved00[0x18] = {};
    s32 index = 0;           // +0x18: negative: any
};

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
    virtual void unkSlot40() const = 0;
    virtual void unkSlot48() const = 0;
    virtual const BakeModelEntry* FindModel(s32 index) const = 0;      // +0x50
    virtual void unkSlot58() const = 0;
    /// False: the shape is not baked
    virtual bool FindMaterial(BakeMaterialInfo* pOut, const BakeModelEntry& entry, const char* const& pShapeName) const = 0;   // +0x60
};

/// The bake data
struct BakeData {
    virtual void unkSlot00() const = 0;
    virtual void unkSlot08() const = 0;
    virtual void unkSlot10() const = 0;
    virtual void unkSlot18() const = 0;
    virtual void unkSlot20() const = 0;
    virtual const BakeDataElement* GetElement(s32 index) const = 0;    // +0x28
};

/// A baked model's id: the data element and the model in it
struct BakeModelId {
    s32 element : 3;
    s32 model : 21;
    s32 unk24 : 8;
};
static_assert(sizeof(BakeModelId) == 4);

/// The material option a kind of bake data needs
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

/// Whether the baked lighting of the id fits the model: the same materials, and at least one with the option the data
/// needs (bake_entry_material_check).
bool CheckBakeMaterials(const BakeData& data, const BakeModelObject* pObject, const BakeModelId& id,
                        const BakeOptionTable& options);

}  // namespace gsys
