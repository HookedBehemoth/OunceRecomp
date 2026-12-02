// gsys::BuildModelMaterialSet (gsys_ModelMaterialSet.cpp: InitMaterialSet, SetupMaterialFlags, SetupMaterialStateClass,
// ModelInitHeap) with SetModelViewAlpha and SetModelVariantFlag on the cases of emu.py. The set, the LOD blocks, the
// lists, the materials and the unit are used in place and every word is compared exactly, the calls in order with their
// arguments. Apart: the bytes the engine never writes and libs makes zero (the padding in a view cache and its queues, in a
// material's record +0x13 and view entry +0x06, in the set +0x33), and the LOD block's +0x90 (the engine's class pointer
// of an object libs does not have).
// Build and run: LIBS=1 hr/port/tests/run.sh material_set_build [seed]
#include <vector>

#include "gsys/gsys_DrawList.h"
#include "gsys/gsys_ModelInit.h"
#include "port/tests/arena.h"

using namespace arena;
using namespace gsys;

namespace {
bool g_own[5];   // the unit's class has its own getter
uint64_t g_unit;

struct HostPass final : PassUnit {
    bool SetViewParam(s32 m, s32 v, f32 x) override {
        if (!g_own[0]) return SetUnitViewParamDefault(at<ModelUnit>(g_unit), m, v, x);
        return next(1, {u32(m), u32(v), fb(x)})[3] & 1;
    }
    u32 GetMaterialStateOption(s32 m, u32 bit) const override {
        return g_own[1] ? u32(next(2, {u32(m), bit})[2]) : PassUnit::GetMaterialStateOption(m, bit);
    }
    u32 GetMaterialViewFlag(s32 m, u32 flag, s32 v) const override {
        return g_own[2] ? u32(next(3, {u32(m), flag, u32(v)})[3]) : PassUnit::GetMaterialViewFlag(m, flag, v);
    }
    void SetupMaterial(s32 m, void* a) override {
        if (g_own[4]) next(5, {u32(m), u(a)});
        else SetupMaterialStateClass(*this, m);
    }
};
struct HostSetup final : SetupUnit {
    s32 GetShapeMaterialIndex(s32 k) const override {
        return g_own[3] ? s32(next(4, {u32(k)})[1]) : SetupUnit::GetShapeMaterialIndex(k);
    }
};
struct HostItem final : SetupShapeItem {
    bool IsVisible() const override { return next(6, {u(this)})[1] & 1; }
    void InitBindings(SetupAllocContext* p) override { next(7, {u(this), at<uint64_t>(kData + 0x50)}), (void)p; }
};
SceneList g_scene;
uint64_t g_instance_listener, g_material_listener;
struct InstanceListener final : ModelInstanceListener {
    void OnInstanceSetCreated(SetupUnit&, ModelInstanceSet&, SetupAllocContext*) override { fail("listener"); }
    void OnMaterialSetUp(SetupUnit&, s32 m, void* a) override { next(8, {g_instance_listener, g_unit, u32(m), u(a)}); }
} g_instances;
struct MaterialListener final : ModelMaterialListener {
    void OnMaterialChanged(PassUnit&, s32 m) override { next(9, {g_material_listener, g_unit, u32(m)}); }
} g_materials;
/// Places libs makes zero and the engine does not write: address, bytes in the word that count
struct Pad { uint64_t a; uint32_t mask; };
std::vector<Pad> g_pads;
std::vector<uint64_t> g_classes;
}  // namespace
namespace gsys {
SceneList& GetSceneList() { return g_scene; }
void SetupShapeItem::Init(SetupUnit&, s32, void*) {}
bool SetupShapeItem::IsVisible() const { return false; }
void SetupShapeItem::InitBindings(SetupAllocContext*) {}
SetupShapeItem::SetupShapeItem() {}
SetupShapeItem* CreateModelShapeItem(SetupUnit&, s32, void*) { return nullptr; }
ModelInstanceSet* CreateModelInstancing(SetupUnit&, const ModelInstancing&, SetupAllocContext*) { return nullptr; }
SubmeshRun* AllocModelViewRunBuffer(SetupUnit&, void*) { return nullptr; }
}  // namespace gsys

int main(int argc, char** argv) {
    g_exact = true;
    return run(argc, argv, [](const Case& k) {
        g_unit = k.a[0];
        const uint64_t scene = at<uint64_t>(kData + 0x40), heap = at<uint64_t>(kData + 0x48), ctx = at<uint64_t>(kData + 0x50);
        for (int i = 0; i < 5; i++) g_own[i] = at<uint8_t>(kData + 0x58 + i);
        g_material_listener = at<uint64_t>(scene + 0x40), g_instance_listener = at<uint64_t>(scene + 0x50);
        g_scene.pMaterialListener = g_material_listener ? &g_materials : nullptr;
        g_scene.pInstanceListener = g_instance_listener ? &g_instances : nullptr;

        HostPass pass;
        HostSetup setup;
        pass.shapeCount = setup.shapeCount = at<uint16_t>(g_unit + 0xf4);
        setup.materialCount = at<uint16_t>(g_unit + 0xf6);
        setup.viewCount = at<uint8_t>(g_unit + 0xf0);
        setup.baseItemCount = at<int32_t>(g_unit + 0x1c);
        pass.pMaterials = setup.pMaterials = at<const Material*>(g_unit + 0x108);
        pass.ppMaterials = setup.ppMaterials = at<const Material* const*>(g_unit + 0x110);
        setup.pInstanceSet = at<ModelInstanceSet*>(g_unit + 0x48);
        setup.ppItems = at<SetupShapeItem**>(g_unit + 0x158);
        std::vector<ShapeFile> files(setup.shapeCount);
        std::vector<SetupShapeEntry> entries(setup.shapeCount);
        static const HostItem item;
        for (int i = 0; i < setup.shapeCount; i++) {
            files[i].materialIndex = at<uint16_t>(at<uint64_t>(at<uint64_t>(g_unit + 0x100) + 0x70 * i) + 0x52);
            entries[i].pShape = &files[i];
            if (setup.ppItems[i]) put_vtable(u(setup.ppItems[i]), &item);
        }
        setup.pShapeEntries = entries.data();
        SetupAllocContext context;
        context.pAllocator = at<void*>(ctx + 8);
        static const ModelInitHeap heapClass;
        put_vtable(heap, &heapClass);
        ModelSetupUnit unit{pass, setup, at<ModelUnit>(g_unit)};
        BuildModelMaterialSet(unit, at<ModelInitHeap>(heap), &context);

        at<int32_t>(g_unit + 0x20) = setup.drawItemCount;
        at<uint16_t>(g_unit + 0x24) = setup.visibleCount;
        at<uint16_t*>(g_unit + 0x30) = setup.pVisibleShapes;
        if (pass.pMaterialSet != setup.pMaterialSet || setup.pMaterialSet != unit.model.pMaterialSet || setup.pLodBlocks != unit.model.pLodBlocks) fail("the unit's views differ");

        // what the engine leaves as it was
        g_pads.clear(), g_classes.clear();
        const PassMaterialSet& set = *setup.pMaterialSet;
        for (int v = 0; v < set.viewCount; v++) {
            g_classes.push_back(u(&setup.pLodBlocks[v]) + 0x90);
            g_pads.push_back({u(&set.pViewCaches[v]) + 0x74, 0xff});
            for (const ShapeListQueue& queue : set.pViewCaches[v].queues) g_pads.push_back({u(&queue) + 0x0c, 0});   // (some of its bytes are written)
        }
        for (int m = 0; m < set.materialCount; m++) g_pads.push_back({u(&set.pMaterials[m]) + 0x10, 0xffffff});
        for (int i = 0; set.pViews && i < set.materialCount * set.viewCount; i++) g_pads.push_back({u(&set.pViews[i]) + 0x04, 0xffff});
        g_pads.push_back({u(&set) + 0x30, 0xffffff}), g_pads.push_back({u(&set) + 0x34, 0});
    }, [](const Case&, uint32_t off) {
        for (uint64_t a : g_classes)
            if (kData + off == a || kData + off == a + 4) return true;
        for (const Pad& p : g_pads)
            if (p.a == kData + off) return (at<uint32_t>(p.a) & p.mask) == (g_want_word & p.mask) && (at<uint32_t>(p.a) & ~p.mask) == 0;
        return false;
    });
}
