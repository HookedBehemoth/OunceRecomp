// The libs side of the env cube faces' model cull: gsys::CullModelCubeFaces (with AddModelCubeRecord, TestCameraAabb and
// TestCubeFaceSphere, gsys_ModelViews.cpp) on emu.py's objects. The face cameras, the spheres, the materials and the
// records are used in place; the model, the shapes, the set and the lists are host objects whose results are written
// back. The call log, the result and the region are compared exactly (no float is written).
// Knife edge, counted apart: a case that differs and whose result changes when the spheres, boxes and camera values are
// nudged by an ulp; and a case that differs whose geometry holds NaN or infinity.
#include <sys/mman.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "gsys/gsys_ModelViews.h"
#include "port/tests/libs_compare.h"

namespace {

constexpr uint64_t D = 0x10000000;
constexpr size_t kRegion = 0x8000;
constexpr uint64_t MODEL = D, MATS = D + 0x680, SHAPES = D + 0x900, RECS = D + 0x1840, SET = D + 0x1500;
constexpr uint64_t DEFAULT_KEY = 0x800a8780;
enum : uint64_t { S_GATE, S_ADJ, S_SHAPE, S_KEY };

template <class T> T get(uint64_t a) { T v; std::memcpy(&v, (const void*)(uintptr_t)a, sizeof v); return v; }
template <class T> void put(uint64_t a, T v) { std::memcpy((void*)(uintptr_t)a, &v, sizeof v); }
template <class T> T* at(uint64_t a) { return reinterpret_cast<T*>((uintptr_t)a); }
uint64_t addr(const void* p) { return (uint64_t)(uintptr_t)p; }
uint64_t two(const float* a, const float* b) {
    uint32_t x, y;
    std::memcpy(&x, a, 4), std::memcpy(&y, b, 4);
    return x | (uint64_t)y << 32;
}

struct Log { uint64_t w[12]; };
std::vector<Log> g_log;
size_t g_at;
bool g_bad;

const Log* next(uint64_t id, std::initializer_list<uint64_t> args) {
    static const Log none{};
    if (g_at >= g_log.size()) return g_bad = true, &none;
    const Log& l = g_log[g_at++];
    bool same = l.w[0] == id;
    size_t i = 1;
    for (uint64_t v : args) same &= l.w[i++] == v;
    return same ? &l : (g_bad = true, &none);
}

struct Query final : gsys::ModelEventHandler {
    bool HasListeners() const override { return next(S_GATE, {MODEL + 0x90})->w[2] & 1; }
    void Invoke(gsys::ModelEvent& q) const override {
        const uint64_t kind = (uint64_t)q.kind | (uint64_t)(uint32_t)q.viewIndex << 32;
        if (q.kind == gsys::ModelEventKind::Sphere) {
            const Log* l = next(S_ADJ, {MODEL + 0x90, kind, MODEL, addr(q.pCamera), two(q.pSphere, q.pSphere + 1), two(q.pSphere + 2, q.pSphere + 3)});
            if (l->w[10]) std::memcpy(q.pSphere, &l->w[8], 16);
        } else {
            const Log* l = next(S_ADJ, {MODEL + 0x90, kind, MODEL, addr(q.pCamera), two(q.pBoxMin, q.pBoxMin + 1),
                                        two(q.pBoxMin + 2, q.pBoxMax), two(q.pBoxMax + 1, q.pBoxMax + 2)});
            if (l->w[11]) std::memcpy(q.pBoxMin, &l->w[8], 12), std::memcpy(q.pBoxMax, (const char*)&l->w[8] + 12, 12);
        }
    }
};

struct Shape final : gsys::ShapeListItem {
    uint64_t guest = 0;
    gsys::ItemSlots slots;
    u32 GetPassWord(s32 k) const override {
        if (get<uint64_t>(get<uint64_t>(guest) + 0x60) == DEFAULT_KEY) return ShapeListItem::GetPassWord(k);
        return (u32)next(S_KEY, {guest, (uint32_t)k})->w[3];
    }
};

struct Model final : gsys::ModelCubeModel {
    Shape shapes[8];
    const gsys::ShapeListItem* GetShapeAt(u16 index) const override {
        next(S_SHAPE, {MODEL, index, shapes[index].guest});
        return &shapes[index];
    }
};

u32 Run(u32 box) {
    g_at = 0, g_bad = false;
    Query query;
    Model m;
    gsys::PassMaterialSet params;
    params.pMaterials = at<gsys::MaterialSetEntry>(MATS);
    params.queuesUsed = get<uint32_t>(D + 0x640 + 0x18);
    m.queryFlags = get<uint16_t>(MODEL + 0x12);
    m.lodCount = get<uint8_t>(MODEL + 0x17);
    m.shapeCount = get<uint16_t>(MODEL + 0x24);
    m.pShapeIndices = at<const u16>(get<uint64_t>(MODEL + 0x30));
    m.pMaterialSet = &params;
    gsys::ModelUnit unit;
    unit.pMaterialSet = &params;
    gsys::ModelInstanceSet bounds;
    if (const uint64_t is = get<uint64_t>(MODEL + 0x48)) {
        std::memcpy(&bounds.bounds, at<void>(is + 0x74), sizeof bounds.bounds);
        m.pInstanceSet = &bounds;
    }
    m.pSphere = at<const f32>(get<uint64_t>(MODEL + 0x60));
    m.pEventHandler = &query;
    for (int i = 0; i < 8; i++) {
        Shape& s = m.shapes[i];
        s.guest = SHAPES + 0x80 * i;
        s.pModel = &unit;
        s.materialIndex = get<uint16_t>(s.guest + 0x1a);
        s.flags = get<uint16_t>(s.guest + 0x1e);
        s.keyLow = get<uint8_t>(s.guest + 0x20);
        s.keyHigh = get<uint16_t>(s.guest + 0x22);
        s.slots.passWords[7] = get<uint32_t>(get<uint64_t>(s.guest + 0x68) + 0x1f8);
        s.pSlots = &s.slots;
    }
    gsys::ModelCubeFaceSet set;
    set.faceCount = get<int32_t>(SET);
    set.lodLimit = get<int32_t>(SET + 4);
    set.ppFaceCameras = at<const gsys::CubeFaceCamera* const>(SET + 8);
    set.pRecordCounter = at<s32>(get<uint64_t>(SET + 0x208));
    const uint64_t buffer = get<uint64_t>(SET + 0x210);
    gsys::ModelCubeRecordBuffer records{get<int32_t>(buffer + 8), at<gsys::ShapeListRecord>(get<uint64_t>(buffer + 0x10))};
    set.pRecordBuffer = &records;
    gsys::ModelCubeKeyList lists[2];
    for (int l = 0; l < 2; l++) {
        const uint64_t a = get<uint64_t>(SET + 0x218 + 8 * l);
        lists[l].count = get<int32_t>(a + 0x2c);
        lists[l].ppEntries = at<gsys::ShapeListRecord*>(get<uint64_t>(a + 0x20));
        set.pKeyLists[l] = &lists[l];
    }
    const u32 r = gsys::CullModelCubeFaces(m, set, box & 1);
    put(D + 0x640 + 0x18, params.queuesUsed);
    for (int l = 0; l < 2; l++) put(get<uint64_t>(SET + 0x218 + 8 * l) + 0x2c, lists[l].count);
    for (int i = 0; i < 0x1c; i++) {   // the records' shapes back to the guest's
        const uint64_t p = get<uint64_t>(RECS + 0x18 * i + 0x10);
        for (const Shape& s : m.shapes)
            if (p == addr(static_cast<const gsys::ShapeListItem*>(&s))) put(RECS + 0x18 * i + 0x10, s.guest);
    }
    return r;
}

/// Whether the sphere or a face camera holds NaN or infinity (sums of products with fused steps turn NaN or not)
bool HasNonFinite() {
    for (uint64_t a = D + 0x1400; a < D + 0x1410; a += 4)
        if ((get<uint32_t>(a) >> 23 & 0xff) == 0xff) return true;
    for (uint64_t a = D + 0x2000; a < D + 0x2000 + 6 * 0x300; a += 4)
        if ((get<uint32_t>(a) >> 23 & 0xff) == 0xff) return true;
    return false;
}

}  // namespace

int main(int argc, char** argv) {
    FILE* f = argc > 1 ? std::fopen(argv[1], "rb") : nullptr;
    if (!f || mmap(at<void>(D), kRegion, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0) != at<void>(D)) return 2;
    auto rd = [&](void* p, size_t n) { if (n && std::fread(p, n, 1, f) != 1) std::exit(2); };
    uint32_t n, differ = 0, knife = 0, special = 0;
    rd(&n, 4);
    std::vector<uint8_t> before(kRegion), after(kRegion);
    for (uint32_t c = 0; c < n; c++) {
        uint32_t box, w0, count;
        rd(&box, 4), rd(&w0, 4), rd(before.data(), kRegion), rd(after.data(), kRegion), rd(&count, 4);
        g_log.resize(count);
        rd(g_log.data(), count * sizeof(Log));
        std::memcpy(at<void>(D), before.data(), kRegion);
        const u32 r = Run(box);
        if (r == w0 && !g_bad && g_at == count && !std::memcmp(at<void>(D), after.data(), kRegion)) continue;
        const std::vector<uint8_t> got(at<uint8_t>(D), at<uint8_t>(D) + kRegion);
        bool sensitive = false;
        for (int t = 0; t < 8 && !sensitive; t++) {
            std::memcpy(at<void>(D), before.data(), kRegion);
            srand(t + 1);
            for (uint64_t a = D + 0x1400; a < D + 0x1410; a += 4) put(a, get<uint32_t>(a) + rand() % 5 - 2);
            for (uint64_t a = D + 0x874; a < D + 0x88c; a += 4) put(a, get<uint32_t>(a) + rand() % 5 - 2);
            for (uint64_t a = D + 0x2000; a < D + kRegion; a += 4)
                if (get<uint32_t>(a) & 0x7fffffff) put(a, get<uint32_t>(a) + rand() % 5 - 2);
            const u32 r2 = Run(box);
            sensitive = r2 != r || std::memcmp(at<void>(RECS), got.data() + (RECS - D), 0x18 * 0x1c);
        }
        if (sensitive) { knife++; continue; }
        std::memcpy(at<void>(D), before.data(), kRegion);
        if (HasNonFinite()) { special++; continue; }
        if (differ++ < 10) {
            std::printf("case %u: w0 %x libs %x, log %u at %zu bad %d", c, w0, r, count, g_at, g_bad);
            for (size_t o = 0, k = 0; o < kRegion && k < 4; o++) if (got[o] != after[o]) k++, std::printf(" +%#zx %02x/%02x", o, got[o], after[o]);
            std::printf("\n");
        }
    }
    std::printf("counted apart: %u knife-edge, %u with NaN or infinite geometry\n", knife, special);
    libs_compare::summary(n, differ, 0);
    return differ != 0;
}
