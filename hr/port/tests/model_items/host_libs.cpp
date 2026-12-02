// The shape items and instance sets of libs/src/gsys/gsys_ModelItems.cpp (CreateModelShapeItem, CreateModelInstancing,
// SetupShapeItem::Init / IsVisible / GetSubmeshCount) and gsys_ModelSetup.cpp's FinishModelUnitItems and
// InitModelUnitFlags against the engine's functions (emu.py): the unit, its items, the view caches, the copy masks, the
// instance set, and the engine calls in order with their arguments. All exact; an item's address hash is checked on
// the engine's address, and the new item's on its own.
// Build and run: LIBS=1 hr/port/tests/run.sh model_items [seed]
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <new>
#include <string>
#include <vector>

#include "gsys/gsys_DrawList.h"
#include "gsys/gsys_ModelItems.h"

namespace {
constexpr int kN = 5, kV = 4, kM = 4;
constexpr uint64_t kRuns = 0x7000000;
FILE* f;
void rd(void* p, size_t n) { if (n && std::fread(p, n, 1, f) != 1) std::exit(2); }
template <class T> T get() { T v; rd(&v, sizeof v); return v; }

struct Call { uint8_t kind; int64_t a, b, c; };
std::vector<Call> g_want;
size_t g_at;
bool g_ok;
int g_verbose = 5;
/// The next engine call: its arguments compared, its answer returned
int64_t call(uint8_t kind, int64_t a = 0, int64_t b = 0, int64_t c = -1) {
    if (g_at >= g_want.size()) { g_ok = false; g_at++; return 0; }
    const Call& w = g_want[g_at++];
    if (w.kind != kind || w.a != a || w.b != b || (c != -1 && w.c != c)) {
        if (g_ok && g_verbose-- > 0) std::printf("case: call %zu: kind %u %lld %lld %lld, engine %u %lld %lld %lld\n", g_at - 1, kind, (long long)a, (long long)b, (long long)c, w.kind, (long long)w.a, (long long)w.b, (long long)w.c);
        g_ok = false;
    }
    return w.c;
}

struct HostUnit final : gsys::SetupUnit {
    bool isModelUnit = true;
    gsys::SetupUnit* AsModelUnit() override { return isModelUnit ? this : nullptr; }
    const char* GetHeapName() const override { return reinterpret_cast<const char*>(0x1234567); }
    gsys::SubmeshRun* AllocViewRunBuffer(void*) override {
        call(17);
        return reinterpret_cast<gsys::SubmeshRun*>(kRuns + 0x10000 * static_cast<uint64_t>(runBuffers++));
    }
    int runBuffers = 0;
};
HostUnit* g_unit;
int slot_of(const gsys::SetupShapeItem& item) {
    for (int k = 0; k < kN; k++)
        if (g_unit->ppItems[k] == &item) return k;
    return -2;
}
struct OldItem final : gsys::SetupShapeItem {
    int index = 0, submeshes = 0, visible = 0;
    ~OldItem() override { if (logged) call(7, index); }
    void Init(gsys::SetupUnit&, s32, void*) override { g_ok = false; }
    bool IsVisible() const override { return visible & 1; }
    s32 GetSubmeshCount(s32) const override { return submeshes; }
    bool logged = true;
};
gsys::MaterialResource g_res[kM];
gsys::ItemSubmeshRuns g_lists[kN][kV];
alignas(8) uint8_t g_instances[0x98 * 4 + 64];
}  // namespace

namespace gsys {
void* AllocSetupMemory(void*, u64 size, s32 alignment) {
    if (!call(1, (int64_t)size, alignment)) return nullptr;
    void* p = ::operator new(size);
    std::memset(p, 0xa5, size);
    return p;
}
void InitModelInstanceHeap(ModelInstanceHeap& heap, void*, s64 size, s32 alignment) {
    call(8, size, alignment, (int64_t)reinterpret_cast<uintptr_t>(heap.pName));
    heap.pBase = g_instances;
}
void* AllocFromModelInstanceHeap(ModelInstanceHeap&, u64 size, s32 alignment) {
    return call(9, (int64_t)size, alignment) ? g_instances : nullptr;
}
void FinishModelInstanceHeap(ModelInstanceHeap&) { call(10); }
void ConstructModelInstance(ModelInstance* p) { call(11, (reinterpret_cast<uint8_t*>(p) - g_instances) / 0x98); }
void InitModelInstances(ModelInstance*, s32 count, const ModelInstanceParams& p, SetupAllocContext*) {
    call(12, count, (int64_t)((uint32_t)p.viewCount | p.copyCount << 8), p.unk08 | p.unk0a << 8);
}
void NotifyModelInstancesChanged(SetupUnit&) { call(13); }
void RegisterModelInstanceSet(SetupUnit&, ModelInstanceSet&, SetupAllocContext*) {
    // (without a manager the engine makes no call)
    if (g_at < g_want.size() && g_want[g_at].kind == 14) call(14);
}
ShapeOcclusionQuery::~ShapeOcclusionQuery() {}
// (the engine's constructor call and its init)
void ShapeOcclusionQuery::Init(void*, const SetupShapeItem& item, s32 views) { call(3), call(4, slot_of(item), views); }
void SetupShapeItem::InitBindings(SetupAllocContext*) { call(6, slot_of(*this)); }
u32 GetMaterialOptionBool(const MaterialResource* p, const MaterialOptionName& name) {
    if (std::string(name.pText, name.length) != "gsys_geometry_culling") g_ok = false;
    return (u32)call(5, p - g_res);
}
void AllocShapeItemViewLists(SetupShapeItem& item, void*) {
    const int k = slot_of(item);
    item.pViewLists = call(16, k) ? g_lists[k < 0 ? 0 : k] : nullptr;
}
// (not called)
}  // namespace gsys

int main(int argc, char** argv) {
    if (argc < 2 || !(f = std::fopen(argv[1], "rb"))) return 2;
    const uint32_t n = get<uint32_t>();
    uint32_t bad = 0, created = 0, instanced = 0;
    for (uint32_t c = 0; c < n; c++) {
        const uint8_t op = get<uint8_t>();
        const int32_t shapes = get<int32_t>(), views = get<int32_t>(), k0 = get<int32_t>();
        HostUnit unit, other;
        g_unit = &unit;
        unit.ring = get<uint16_t>(), unit.queryFlags = get<uint16_t>(), unit.unitFlags = get<uint16_t>();
        unit.lodCount = get<uint8_t>();
        const bool ptrs = get<uint8_t>();
        unit.isModelUnit = get<uint8_t>();
        const bool nullCtx = get<uint8_t>();
        (void)get<uint8_t>();   // (a manager)
        const bool otherSet = get<uint8_t>();
        gsys::PassMaterialSet sets[2];
        uint8_t caches[2][kV][0x78];
        for (int i = 0; i < 2; i++) {
            sets[i].viewCount = get<uint8_t>();
            sets[i].pViewCaches = reinterpret_cast<gsys::ShapeViewCache*>(caches[i][0]);
            for (int v = 0; v < kV; v++) caches[i][v][0x74] = 0x10;
        }
        uint32_t bits[4];
        rd(bits, sizeof bits);
        unit.pBoneVisibility = bits, unit.pMaterialVisibility = bits + 2;
        unit.pMaterialSet = &sets[0];
        other.pMaterialSet = otherSet ? &sets[1] : nullptr;
        unit.viewCount = (uint8_t)views, unit.shapeCount = (uint16_t)shapes;
        uint16_t visible[kN];
        for (auto& v : visible) v = 0xdddd;
        unit.visibleCount = 0xeeee, unit.pVisibleShapes = visible;
        gsys::SetupShapeEntry entries[kN];
        gsys::ShapeFile files[kN];
        gsys::ShapeResource res[kN];
        gsys::ShapeLodMesh lods[kN][3];
        gsys::ShapeCopyRecord copy[kN];
        for (int k = 0; k < kN; k++) {
            files[k].index = get<uint16_t>(), files[k].lodCount = get<uint8_t>();
            files[k].materialIndex = get<uint16_t>(), files[k].boneIndex = get<uint16_t>();
            files[k].flags = get<uint8_t>(), entries[k].unk0d = get<uint8_t>(), res[k].lodLimit = get<uint8_t>();
            res[k].unk6a8 = get<uint32_t>();
            for (auto& l : lods[k]) l.primitive = get<uint32_t>(), l.submeshCount = get<uint16_t>();
            files[k].pLods = lods[k], files[k].pResource = &res[k], res[k].pFile = &files[k], entries[k].pShape = &files[k];
            copy[k].copyMask = 0xaa;
        }
        unit.pShapeEntries = entries, unit.pCopyRecords = copy;
        gsys::MaterialShading holders[kM];
        gsys::Material mats[kM];
        const gsys::Material* matPtrs[kM];
        for (int m = 0; m < kM; m++) {
            holders[m].pParams = &g_res[m];
            mats[ptrs ? kM - 1 - m : m].pShading = &holders[m];
            matPtrs[m] = &mats[ptrs ? kM - 1 - m : m];
        }
        unit.pMaterials = mats, unit.ppMaterials = ptrs ? matPtrs : nullptr;
        OldItem* olds[kN];
        gsys::SetupShapeItem* items[kN];
        for (auto& o : olds) {
            o = new OldItem;
            o->index = (int)(&o - olds);
            o->submeshes = get<int32_t>(), o->visible = get<int32_t>();
        }
        static gsys::ShapeOcclusionQuery query;
        for (int k = 0; k < kN; k++) {
            const bool has = get<uint8_t>();
            const uint8_t owner = get<uint8_t>();
            olds[k]->pModel = owner == 0 ? &unit : owner == 1 ? &other : nullptr;
            olds[k]->lodLimitBits = get<uint16_t>(), olds[k]->kindFlags = get<uint16_t>(), olds[k]->pathFlags = get<uint32_t>();
            olds[k]->pOcclusionQuery = get<uint8_t>() ? &query : nullptr;
            rd(olds[k]->passSlots, 15);
            items[k] = has ? olds[k] : nullptr;
        }
        unit.ppItems = items;
        gsys::ModelInitRecord record;
        gsys::ModelFileSettings settings;
        gsys::ModelInstancing block;
        record.pSettings = &settings;
        record.copyCount = get<int32_t>(), record.viewLists = get<uint8_t>(), record.unk1b = get<uint8_t>();
        settings.flags2ac = get<uint8_t>();
        record.pInstancing = get<uint8_t>() ? &block : nullptr;
        block.count = get<int32_t>(), block.flags = get<uint8_t>(), block.unk06 = get<uint8_t>();
        std::memset(static_cast<void*>(g_lists), 0, sizeof g_lists);
        g_want.resize(get<uint32_t>());
        for (Call& w : g_want) w.kind = get<uint8_t>(), w.a = get<int64_t>(), w.b = get<int64_t>(), w.c = get<int64_t>();
        g_at = 0, g_ok = true;

        int allocator = 0;
        gsys::SetupAllocContext ctx;
        ctx.pAllocator = nullCtx ? nullptr : &allocator;
        gsys::SetupShapeItem* ret = nullptr;
        if (op == 0) gsys::FinishModelUnitItems(unit, record, &ctx);
        else if (op == 1) unit.CreateInstancing(block, &ctx);
        else if (op == 2) ret = gsys::CreateModelShapeItem(unit, k0, ctx.pAllocator);
        else gsys::InitModelUnitFlags(unit, record);

        bool calls = g_ok && g_at == g_want.size(), ok = true;
        const char* what = "";
        auto check = [&](bool b, const char* w) { if (!b && ok) ok = false, what = w; };
        check(unit.queryFlags == get<uint16_t>(), "query flags");
        check(unit.ring == get<uint16_t>(), "ring");
        check(unit.lodCount == get<uint8_t>(), "LOD count");
        check(unit.visibleCount == get<uint16_t>(), "visible count");
        check(unit.unitFlags == get<uint16_t>(), "unit flags");
        for (auto v : visible) check(v == get<uint16_t>(), "visible shapes");
        for (int i = 0; i < 2; i++)
            for (int v = 0; v < kV; v++) check(caches[i][v][0x74] == get<uint8_t>(), "view caches");
        for (auto& r : copy) check(r.copyMask == get<uint8_t>(), "copy masks");
        for (int k = 0; k < kN; k++) {
            const uint8_t cls = get<uint8_t>();
            gsys::SetupShapeItem* it = items[k];
            check((it != nullptr) == (cls != 0), "item present");
            if (cls == 0) continue;
            gsys::SetupShapeItem dummy;
            if (!it) it = &dummy;
            check((it == olds[k]) == (cls == 1), "item class (old)");
            check((dynamic_cast<gsys::SetupInstancedShapeItem*>(it) != nullptr) == (cls == 3), "item class (instanced)");
            check(it->lodLimitBits == get<uint16_t>(), "LOD limit");
            check(it->kindFlags == get<uint16_t>(), "kind");
            check(it->pathFlags == get<uint32_t>(), "path flags");
            check((it->pOcclusionQuery != nullptr) == (get<uint8_t>() != 0), "query");
            if (get<uint8_t>()) {
                created++;
                const uint64_t address = get<uint64_t>();
                const uint8_t hash = get<uint8_t>();
                check(gsys::HashShapeItemAddress(address) == hash, "address hash");
                check(it->addressHash == gsys::HashShapeItemAddress(reinterpret_cast<uint64_t>(it)), "own address hash");
                check(it->unk10 == get<uint32_t>(), "+0x10");
                check(it->viewParamMask == get<uint16_t>() && it->viewParamMaskAny == get<uint16_t>(), "view param masks");
                check(it->shapeIndex == get<uint16_t>() && it->materialIndex == get<uint16_t>(), "indices");
                check(it->unk1c == get<uint16_t>(), "+0x1c");
                check(it->unk24 == get<uint32_t>() && it->unk28 == get<uint32_t>(), "+0x24");
                uint8_t slots[15];
                rd(slots, 15);
                bool replaced = false;
                for (const Call& w : g_want) replaced |= w.kind == 7 && w.a == k;
                if (replaced) check(std::memcmp(slots, it->passSlots, 15) == 0, "pass slots");
                uint8_t zero[3];
                rd(zero, 3);
                check(!zero[0] && !zero[1] && !zero[2], "+0x58");
                check(it->instanceCount == get<uint16_t>(), "instance count");
                check(it->entryCount == get<uint8_t>() && it->entryStride == get<uint8_t>(), "+0x5e");
                check((get<int8_t>() == -1) == (it->pEntries == nullptr), "entries");
                check((it->pModel == &unit) == (get<int8_t>() != 0), "model");
                check(it->pShape - res == get<int8_t>(), "resource");
                check(it->pMaterialResource - g_res == get<int8_t>(), "material resource");
            }
            const bool lists = get<uint8_t>();
            check((it->pViewLists != nullptr) == lists, "view lists");
            if (lists)
                for (int v = 0; v < kV; v++) {
                    const uint64_t runs = get<uint64_t>();
                    check(it->pViewLists && reinterpret_cast<uint64_t>(it->pViewLists[v].pRuns) == runs, "runs");
                }
        }
        const bool hasSet = get<uint8_t>();
        gsys::ModelInstanceSet* x = unit.pInstanceSet;
        check((x != nullptr) == hasSet, "instance set");
        if (hasSet) {
            instanced++;
            gsys::ModelInstanceSet dummy;
            if (!x) x = &dummy;
            check((x->pModel == &unit) == (get<uint8_t>() != 0), "set model");
            check(x->capacity == get<uint16_t>() && x->count == get<uint16_t>() && x->liveEnd == get<uint16_t>() &&
                  x->liveEndNext == get<uint16_t>() && x->liveCount == get<uint16_t>(), "set counts");
            const uint32_t vn = get<uint32_t>();
            check(x->viewCount == vn, "set views");
            struct { float rows[12]; uint8_t flags, pad[3]; float lo[3], hi[3], sphere[4]; } b;
            static_assert(sizeof b == 0x5c);
            rd(&b, sizeof b);
            check(!std::memcmp(b.rows, x->rows, sizeof b.rows) && b.flags == x->flags && !std::memcmp(b.lo, &x->bounds.min, 12) &&
                  !std::memcmp(b.hi, &x->bounds.max, 12) && !std::memcmp(b.sphere, x->sphere, 16), "set body");
            check((x->pVisibleLists != nullptr) == (get<uint8_t>() != 0), "visible lists");
            for (uint32_t v = 0; v < vn; v++) {
                const int32_t count = get<int32_t>();
                const uint64_t entries_ = get<uint64_t>();
                check(x->pVisibleLists && x->pVisibleLists[v].count == count && !entries_ && !x->pVisibleLists[v].pEntries, "visible list");
            }
            const bool storage = get<uint8_t>(), pointers = get<uint8_t>();
            check((x->pStorage != nullptr) == storage && (x->ppInstances != nullptr) == pointers, "instances");
            if (pointers)
                for (int i = 0; i < block.count; i++) {
                    const int64_t p = get<int64_t>();
                    const auto* at = x->ppInstances ? reinterpret_cast<uint8_t*>(x->ppInstances[i]) : nullptr;
                    check(storage ? (at - g_instances) == 0x98 * p : (int64_t)reinterpret_cast<uintptr_t>(at) == p, "instance pointers");
                }
        }
        const int8_t wantRet = get<int8_t>();
        if (wantRet >= 0) check((ret != nullptr) == (wantRet != 0), "result");
        if (!calls && ok) what = "calls";
        if (!(ok && calls)) {
            if (bad < 10) std::printf("case %u: op %u differs: %s (call %zu of %zu)\n", c, op, what, g_at, g_want.size());
            bad++;
        }
        for (int k = 0; k < kN; k++) {   // (a replaced old item is gone; its slot holds another one or none)
            bool deleted = false;
            for (const Call& w : g_want) deleted |= w.kind == 7 && w.a == k;
            if (!deleted) olds[k]->logged = false, delete olds[k];
        }
    }
    std::printf("%u cases, %u differ\n", n, bad);
    std::printf("items created %u, instance sets %u\n", created, instanced);
    return bad != 0;
}
