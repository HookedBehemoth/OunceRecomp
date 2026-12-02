// The libs side of the bake file's choice: gsys::BakeFileList::Bind and IsBindOutdated, gsys::BakeEntry::Resolve, on emu.py's
// cases (arena.h). The result, the calls in order and every word are compared exactly. The getters without effects (a file's
// count, level, elements) read the case's objects and are not in the log.
#include "port/tests/arena.h"

#include "gsys/gsys_BakeEntry.h"

using namespace arena;

namespace {
struct Element final : gsys::BakeDataElement {
    s32 GetType() const override { return at<s32>(u(this) + 8); }
    void unkSlot08() const override {}
    void unkSlot10() const override {}
    void unkSlot18() const override {}
    void unkSlot20() const override {}
    void unkSlot28() const override {}
    void unkSlot30() const override {}
    s32 GetGroup() const override { return at<s32>(u(this) + 0xc); }
    const gsys::BakeModelEntry* FindModelByKey(const gsys::BakeKey& key) const override {
        return reinterpret_cast<const gsys::BakeModelEntry*>(next(4, {u(this), key.guid})[2]);
    }
    s32 FindModelIndex(const gsys::BakeKey& key) const override { return static_cast<s32>(next(5, {u(this), key.guid})[2]); }
    const gsys::BakeModelEntry* FindModel(s32 index) const override {
        return reinterpret_cast<const gsys::BakeModelEntry*>(next(6, {u(this), static_cast<uint32_t>(index)})[2]);
    }
    void unkSlot58() const override {}
    bool FindMaterial(gsys::BakeMaterialInfo*, const gsys::BakeModelEntry&, const char* const&) const override { return false; }
    bool GetRecordRef(gsys::BakeRecordRef* pOut, const gsys::BakeModelEntry& entry) const override {
        const uint64_t* w = next(7, {u(this), u(pOut), u(&entry)});
        pOut->firstRecord = static_cast<u32>(w[4]), pOut->hasPlace = static_cast<u8>(w[5]);
        return w[3] != 0;
    }
};
struct Data final : gsys::BakeData {
    bool IsLoaded() const override { return at<u32>(u(this) + 0x10) & 1; }
    void unkSlot08() const override {}
    void unkSlot10() const override {}
    void unkSlot18() const override {}
    s32 GetElementCount() const override { return at<s32>(u(this) + 8); }
    const gsys::BakeDataElement* GetElement(s32 i) const override {
        static const Element element;
        const uint64_t p = at<uint64_t>(u(this) + 0x18 + 8 * i);
        if (p) put_vtable(p, &element);
        return reinterpret_cast<const gsys::BakeDataElement*>(p);
    }
    s32 GetLevel() const override { return at<s32>(u(this) + 0xc); }
    void unkSlot38() const override {}
    void unkSlot40() const override {}
    void unkSlot48() const override {}
    void unkSlot50() const override {}
    void AddReference() const override { next(8, {u(this)}); }
    void RemoveReference() const override { next(9, {u(this)}); }
};
}  // namespace

namespace nn::os {
void LockMutex(MutexType* p) { next(1, {u(p)}); }
void UnlockMutex(MutexType* p) { next(2, {u(p)}); }
}  // namespace nn::os
namespace gsys {
bool CheckBakeMaterials(const BakeData& data, const BakeModelObject* pObject, const BakeModelId& id, const BakeOptionTable&) {
    return next(3, {u(&data), u(pObject), at<u32>(u(&id))})[3] != 0;
}
const BakeOption* FindEnabledBakeOption(const BakeDataElement& element, const BakeOptionTable& options) {
    const s32 type = element.GetType(), index = element.GetGroup() * BakeOptionTable::TypeCount + type;
    if (type == 0 || type > 5 || index >= options.count || !options.pOptions[index].enabled) return nullptr;
    return &options.pOptions[index];
}
}  // namespace gsys

int main(int argc, char** argv) {
    static const Data data;
    g_exact = true;
    return run(argc, argv, [](const Case& k) {
        const auto file = [](uint64_t a) { if (a) put_vtable(a, &data); };
        auto& options = at<gsys::BakeOptionTable>(k.a[3]);
        const bool flag = k.a[4] != 0;
        auto& entry = at<gsys::BakeEntry>(k.kind == 2 ? k.a[0] : k.a[1]);
        file(u(entry.pData));
        bool got;
        if (k.kind == 2) {
            file(k.a[1]);
            got = entry.Resolve(reinterpret_cast<const gsys::BakeData*>(k.a[1]), options, flag);
        } else {
            auto& list = at<gsys::BakeFileList>(k.a[0]);
            for (const gsys::BakeData* p : list.files) file(u(p));
            const auto* pObject = reinterpret_cast<const gsys::BakeModelObject*>(k.a[2]);
            got = k.kind == 0 ? list.Bind(entry, pObject, options, flag) : list.IsBindOutdated(entry, pObject, options);
        }
        if (got != (k.result & 1)) fail("the result");
    });
}
