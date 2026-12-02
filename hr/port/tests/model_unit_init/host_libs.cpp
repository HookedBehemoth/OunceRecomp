// gsys::InitModelUnit (gsys_ModelInit.cpp) with InitModelUnitFlags and FinishModelUnitItems, nn::g3d::ModelObj's making
// and WriteShapeBlockDefaults on the cases of emu.py. The unit, its memory, the model file, the material set, the LOD
// blocks and the buffers are used in place and every word is compared exactly, the calls in order with their arguments
// (the order in which the file's, the scene's and the unit's parts are called). Apart: the unit's +0x170 (the engine's
// class pointer of an object libs does not have) and the bytes of a new skeleton that the engine does not write.
// Not run here: the blocks' GPU memory (a stub gives the buffers handles), the items' view lists (test model_items).
// Build and run: LIBS=1 hr/port/tests/run.sh model_unit_init [seed]
#include <memory>
#include <vector>

#include "gsys/gsys_ModelInit.h"
#include "port/tests/arena.h"

using namespace arena;
using namespace gsys;

namespace {
uint64_t g_unit, g_record, g_ctx, g_mgr, g_block;
bool g_own;   // the record heap is of a class of its own
uint64_t g_listener;

struct HostPass final : PassUnit {
    bool SetViewParam(s32, s32, f32) override { return false; }
};
struct HostItem final : SetupShapeItem {
    s32 GetSubmeshCount(s32 lod) const override { return s32(next(8, {u(this), u32(lod)})[2]); }
};
struct HostSetup final : SetupUnit {
    void OnModelObjMade() override;
    void CreateInstancing(const ModelInstancing& i, SetupAllocContext*) override { next(6, {g_unit, u(&i), g_ctx}); }
    SetupShapeItem* CreateShapeItem(s32 k, void* a) override {
        auto* pItem = reinterpret_cast<SetupShapeItem*>(next(7, {g_unit, u32(k), u(a)})[3]);
        static const HostItem item;
        if (pItem) put_vtable(u(pItem), &item);
        return pItem;
    }
    void SetLodLimit(u32 limit) override { next(9, {g_unit, limit}); }
    void SetWorldMatrix(const f32 (&m)[3][4], const f32 (&s)[3]) override {
        const auto* w = next(16, {g_unit});
        for (int i = 0; i < 12; i++)
            if (w[1 + i] != fb(m[i / 4][i % 4])) fail("matrix");
        for (int i = 0; i < 3; i++)
            if (w[13 + i] != fb(s[i])) fail("scale");
    }
};
struct HostCull final : CullModelUnit {
    void UpdateShapeSpheres() override { next(17, {g_unit}); }
};
struct HostRecords final : TextureRecordHeap {
    bool Contains(const agl::BoundTexture* p) const override {
        return g_own ? next(11, {at<uint64_t>(g_mgr + 0x38), u(p)})[2] & 1 : TextureRecordHeap::Contains(p);
    }
};
struct HostTextures final : ModelTextureManager {
    void Acquire(const agl::BoundTexture& t, const agl::TexNameKey& key, MaterialTextureRef& ref) override {
        next(12, {g_mgr, u(&t), key.hash, u(key.pName), u(&ref)});
    }
};
struct HostEnv final : ModelInitEnv {
    void MakeBlocks(ModelSetupUnit&, nn::g3d::ModelObj& obj, SetupAllocContext*) override {
        const auto* w = next(3, {u(&obj)});
        for (uint64_t i = 0; i < w[1]; i++) at<uint64_t>(w[2 + 2 * i]) = w[3 + 2 * i];
    }
    bool HasAutoAnims() const override { return at<uint32_t>(at<uint64_t>(at<uint64_t>(g_record) + 0x60) + 0x3c8) != 0; }
    AnimController* MakeAutoAnims(ModelSetupUnit&, SetupAllocContext* p) override {
        const uint64_t a = next(14, {0x48, u(p->pAllocator), 8})[3];
        next(15, {a, at<uint64_t>(at<uint64_t>(g_record) + 0x60) + 0x38, g_unit, u(p->pAllocator)});
        return reinterpret_cast<AnimController*>(a);
    }
};
SceneList g_scene;
struct Listener final : ModelInstanceListener {
    void OnInstanceSetCreated(SetupUnit&, ModelInstanceSet&, SetupAllocContext*) override { fail("listener"); }
    void OnUnitMade(SetupUnit&, SetupAllocContext*) override { next(18, {g_listener, g_unit, g_ctx}); }
} g_scene_listener;

/// One case's views of the unit
struct Views {
    HostPass pass;
    HostSetup setup;
    HostCull cull;
    std::vector<ShapeFile> files;
    std::vector<ShapeResource> resources;
    std::vector<SetupShapeEntry> entries;
};
Views* g_views;
void HostSetup::OnModelObjMade() {
    const uint64_t skeleton = at<uint64_t>(g_unit + 0xf8);
    at<uint16_t>(skeleton + 0x4a) = uint16_t(next(2, {g_unit})[1]), at<uint64_t>(skeleton + 0x50) = 7;
    const ModelUnit& m = at<ModelUnit>(g_unit);
    Views& v = *g_views;
    v.pass.shapeCount = shapeCount = m.shapeCount;
    materialCount = m.materialCount;
    viewCount = at<uint8_t>(g_unit + 0xf0);
    v.pass.pMaterials = pMaterials = m.pMaterials;
    v.pass.ppMaterials = ppMaterials = m.ppMaterials;
    v.files.resize(shapeCount), v.resources.resize(shapeCount), v.entries.resize(shapeCount);
    for (int k = 0; k < shapeCount; k++) {
        const auto& shape = *m.pShapeEntries[k].GetResource();
        v.resources[k].lodLimit = at<uint8_t>(u(shape.pUserPtr) + 0x69c);
        v.files[k].lodCount = shape.meshCount;
        v.files[k].pResource = &v.resources[k];
        v.entries[k].pShape = &v.files[k];
    }
    pShapeEntries = v.entries.data();
}
}  // namespace

namespace nn::gfx::detail {
void* MapBufferHandle(void* h) { return next(4, {u(h)}), h; }
void FlushBufferHandle(void* h, isize offset, usize size) { next(5, {u(h), u64(offset), size}); }
void InvalidateBufferHandle(void*, isize, usize) { fail("invalidate"); }
}  // namespace nn::gfx::detail
namespace nn::os {
void LockMutex(MutexType* m) { next(19, {u(m)}); }
void UnlockMutex(MutexType* m) { next(20, {u(m)}); }
}  // namespace nn::os
namespace gsys {
SceneList& GetSceneList() { return g_scene; }
const agl::UniformBlock& GetShapeBlock() { return at<agl::UniformBlock>(g_block); }
void* AllocSetupMemory(void* a, u64 size, s32 align) { return reinterpret_cast<void*>(next(1, {u(a), size, u32(align)})[3]); }
void* ModelInitHeap::Alloc(u64 n, s32 align) {
    if (used != 0 || align != 0x10) fail("heap");   // (one piece, at the start: the memory's alignment is 0x40)
    used = n;
    return pBase;
}
void BuildModelMaterialSet(ModelSetupUnit&, ModelInitHeap& heap, SetupAllocContext*) {
    next(10, {g_unit, u(heap.pBase), heap.used, heap.size, g_ctx});
}
void StepModelAnim(CullModelUnit& m, ShapeCullContext& ctx) { next(13, {u(m.pAnim), g_unit, fb(ctx.timeStep)}); }
void UpdateModelShapeSpheres(CullModelUnit&) { fail("spheres"); }
void SetupShapeItem::Init(SetupUnit&, s32, void*) {}
bool SetupShapeItem::IsVisible() const { return false; }
void SetupShapeItem::InitBindings(SetupAllocContext*) {}
SetupShapeItem::SetupShapeItem() {}
// (the cull's functions: not called)
void UpdateModelUnits(CullModelUnit&, const BlocksGlobals&) { std::abort(); }
void UpdateModelBlocks(CullModelUnit&, const ModelView*, s32, const BlocksGlobals&, ModelEvent&) { std::abort(); }
u32 CullModelCubeFaces(ModelUnit&, ModelCubeFaceSet&, bool) { std::abort(); }
u32 CallModelInstancesView(u32, const ModelInstanceCullArgs&, const LodGlobals&, const ModelInstanceCullGlobals&, const QueryGlobals&) { std::abort(); }
u32 CallModelViews(u32, CullModelUnit&, ModelView*, s32, ModelViewRecord*, CullCalc*, u32, u64, s32, const ViewsGlobals&) { std::abort(); }
void AllocShapeItemViewLists(SetupShapeItem&, void*) { fail("view lists"); }
SetupShapeItem* CreateModelShapeItem(SetupUnit&, s32, void*) { return nullptr; }
ModelInstanceSet* CreateModelInstancing(SetupUnit&, const ModelInstancing&, SetupAllocContext*) { return nullptr; }
SubmeshRun* AllocModelViewRunBuffer(SetupUnit&, void*) { return nullptr; }
}  // namespace gsys

int main(int argc, char** argv) {
    g_exact = true;
    return run(argc, argv, [](const Case& k) {
        g_unit = k.a[0], g_record = k.a[1], g_ctx = k.a[2];
        g_mgr = at<uint64_t>(kData + 0x40), g_block = at<uint64_t>(kData + 0x48), g_own = at<uint8_t>(kData + 0x58);
        const uint64_t scene = at<uint64_t>(kData + 0x50), res = at<uint64_t>(g_record), file = at<uint64_t>(res + 0x60);
        g_listener = at<uint64_t>(scene + 0x50);
        g_scene.pInstanceListener = g_listener ? &g_scene_listener : nullptr;
        block(&GetShapeBlock());

        Views views;
        g_views = &views;
        HostSetup& setup = views.setup;
        ModelUnit& model = at<ModelUnit>(g_unit);
        setup.queryFlags = model.cullFlags, setup.ring = model.ring, setup.unitFlags = model.placementFlags, setup.lodCount = model.lodCount;
        setup.pMaterialSet = model.pMaterialSet, setup.pLodBlocks = model.pLodBlocks;
        views.cull.state = model.state;
        views.cull.pSphere = model.HasInlineSphere() ? views.cull.inlineSphere : nullptr;

        ModelFileSettings settings;
        settings.flags2ac = at<uint8_t>(at<uint64_t>(file + 8) + 0x2ac);
        ModelInitRecord record;
        record.pSettings = &settings;
        record.pRes = reinterpret_cast<const nn::g3d::ResModel*>(res);
        record.viewCount = at<int32_t>(g_record + 8), record.copyCount = at<int32_t>(g_record + 0xc);
        record.pAnim = at<AnimController*>(g_record + 0x10);
        record.autoAnims = at<uint8_t>(g_record + 0x18), record.viewLists = at<uint8_t>(g_record + 0x1a), record.unk1b = at<uint8_t>(g_record + 0x1b);
        record.pInstancing = at<const ModelInstancing*>(g_record + 0x20);

        HostRecords records;
        HostTextures textures;
        HostEnv env;
        if (g_mgr) {
            const uint64_t r = at<uint64_t>(g_mgr + 0x38);
            records.pRecords = at<const u8*>(r + 0x28), records.size = at<uint64_t>(r + 0x30), records.spare = at<int32_t>(r + 0x80);
            textures.pRecords = &records;
            env.pTextures = &textures;
        }
        env.pTextureTarget = reinterpret_cast<const void*>(scene + 0x1a8);
        env.pFile = &at<ModelFileUnits>(file + 0x3f8);
        SetupAllocContext ctx;
        ctx.pAllocator = at<void*>(g_ctx + 8);
        ModelInitUnit unit{{views.pass, setup, model}, at<nn::g3d::ModelObj>(g_unit + 0xd8), views.cull};
        InitModelUnit(unit, record, env, &ctx);

        model.cullFlags = setup.queryFlags, model.ring = setup.ring, model.placementFlags = setup.unitFlags;
        at<SetupShapeItem**>(g_unit + 0x158) = setup.ppItems;
        model.pShapeRecords = setup.pCopyRecords;
        if (views.cull.pAnim) model.pAnim = views.cull.pAnim;
    }, [](const Case& k, uint32_t off) {
        const uint64_t a = kData + off;
        if (a == k.a[0] + 0x170 || a == k.a[0] + 0x174) return true;
        const uint64_t place = a - at<uint64_t>(k.a[0] + 0xf8);   // in the skeleton
        if (place == 0x0c || place == 0x4c) return at<uint32_t>(a) == 0;
        return place == 0x08 && at<uint32_t>(a) == (g_want_word & 0xffffff);
    });
}
