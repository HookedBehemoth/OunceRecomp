// Compares gsys::CheckBakeMaterials (libs/src/gsys/gsys_BakeMaterials.cpp) with the engine's 0x80431090 from emu.py: the
// result, the calls in order and every word, exactly.
// Build and run: LIBS=1 hr/port/tests/run.sh bake_materials [seed]
#include "port/tests/arena.h"

#include "gsys/gsys_BakeMaterials.h"

using namespace arena;

namespace {
struct Object final : gsys::BakeModelObject {
    const gsys::BakeModel* AsModel() const override { return reinterpret_cast<const gsys::BakeModel*>(next(1, {u(this)})[1]); }
    void unkSlot08() const override {}
    void unkSlot10() const override {}
    void unkSlot18() const override {}
    void unkSlot20() const override {}
    void unkSlot28() const override {}
    void unkSlot30() const override {}
    void unkSlot38() const override {}
    void unkSlot40() const override {}
    void unkSlot48() const override {}
    void unkSlot50() const override {}
    void unkSlot58() const override {}
    void unkSlot60() const override {}
    void unkSlot68() const override {}
    void unkSlot70() const override {}
    void unkSlot78() const override {}
    void unkSlot80() const override {}
    void unkSlot88() const override {}
    void unkSlot90() const override {}
    void unkSlot98() const override {}
    void unkSlota0() const override {}
    void unkSlota8() const override {}
    void unkSlotb0() const override {}
    void unkSlotb8() const override {}
    void unkSlotc0() const override {}
    s32 GetShapeCount() const override { return static_cast<s32>(next(6, {u(this)})[1]); }
    void unkSlotd0() const override {}
    const char* GetShapeName(s32 i) const override { return reinterpret_cast<const char*>(next(7, {u(this), static_cast<uint32_t>(i)})[2]); }
};
struct Element final : gsys::BakeDataElement {
    s32 GetType() const override { return static_cast<s32>(next(4, {u(this)})[1]); }
    void unkSlot08() const override {}
    void unkSlot10() const override {}
    void unkSlot18() const override {}
    void unkSlot20() const override {}
    void unkSlot28() const override {}
    void unkSlot30() const override {}
    s32 GetGroup() const override { return static_cast<s32>(next(5, {u(this)})[1]); }
    const gsys::BakeModelEntry* FindModelByKey(const gsys::BakeKey&) const override { return nullptr; }
    s32 FindModelIndex(const gsys::BakeKey&) const override { return -1; }
    const gsys::BakeModelEntry* FindModel(s32 i) const override {
        return reinterpret_cast<const gsys::BakeModelEntry*>(next(3, {u(this), static_cast<uint32_t>(i)})[2]);
    }
    void unkSlot58() const override {}
    bool FindMaterial(gsys::BakeMaterialInfo* pOut, const gsys::BakeModelEntry& entry, const char* const& pName) const override {
        const uint64_t* w = next(8, {u(this), u(&entry), u(pName)});
        pOut->index = static_cast<s32>(w[4]);
        return w[3] != 0;
    }
    bool GetRecordRef(gsys::BakeRecordRef*, const gsys::BakeModelEntry&) const override { return false; }
};
struct Data final : gsys::BakeData {
    bool IsLoaded() const override { return true; }
    void unkSlot08() const override {}
    void unkSlot10() const override {}
    void unkSlot18() const override {}
    s32 GetElementCount() const override { return 0; }
    const gsys::BakeDataElement* GetElement(s32 i) const override {
        const uint64_t* w = next(2, {u(this), static_cast<uint32_t>(i)});
        static const Element element;
        if (w[2] && (g_saved.empty() || g_saved.back().first != w[2])) put_vtable(w[2], &element);
        return reinterpret_cast<const gsys::BakeDataElement*>(w[2]);
    }
    s32 GetLevel() const override { return 0; }
    void unkSlot38() const override {}
    void unkSlot40() const override {}
    void unkSlot48() const override {}
    void unkSlot50() const override {}
    void AddReference() const override {}
    void RemoveReference() const override {}
};
}  // namespace

int main(int argc, char** argv) {
    static const Object object;
    static const Data data;
    return run(argc, argv, [](const Case& k) {
        put_vtable(k.a[0], &data);
        if (k.a[1]) put_vtable(k.a[1], &object);
        const bool got = gsys::CheckBakeMaterials(at<gsys::BakeData>(k.a[0]), &at<gsys::BakeModelObject>(k.a[1]),
                                                  at<gsys::BakeModelId>(k.a[2]), *at<gsys::BakeOptionTable*>(kData + 0x10));
        if (got != (k.result & 1)) fail("the result");
    });
}
