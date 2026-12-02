// tera::GroundSelect (libs/src/tera/tera_GroundSelect.cpp) with GroundWorkCreate / GroundWorkDestroy, the height
// samplers and SeamListSort against the engine's tera_ground_select (emu.py). The case's objects are mapped at the
// emulation's addresses, so the results are compared object by object: the records, seams, lists, the stage's fields,
// the resources' flags, the work state's counts, the extra descriptors exactly (floats within tolerance), and the heap
// and NVN calls in order.
// Knife-edge: a surface distance of mode 3D where two sub-patches are equally near is counted apart (distances()).
// Build and run: LIBS=1 hr/port/tests/run.sh ground_select [seed]
#include <sys/mman.h>

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#include "port/tests/libs_compare.h"
#include "tera/tera_GroundSelect.h"
#include "tera/tera_Height.h"

namespace {
constexpr uint64_t kData = 0x10000000, kDataSize = 0x200000, kHeap = 0x18000000, kHeapSize = 0x200000;
constexpr uint64_t kGots = 0x1c001000, kHeapA = kGots + 0x800, kHeapB = kGots + 0x810, kHeapC = kGots + 0x820;
uint64_t g_heap, g_align;
struct Block final : agl::UniformBlock {
    u32 GetAlignment() const override { return static_cast<u32>(g_align); }
};
bool g_mgr, g_ovr, g_tls;
std::vector<uint64_t> g_log;
tera::HeapManager g_manager;
tera::ThreadHeapState g_thread;
uint64_t bump(uint64_t size) {
    g_heap = (g_heap + 15) & ~15ull;
    const uint64_t a = g_heap;
    g_heap += size;
    if (g_heap > kHeap + kHeapSize) std::abort();
    return a;
}
void log(uint64_t tag, uint64_t a, uint64_t b, uint64_t c) { g_log.insert(g_log.end(), {tag, a, b, c}); }
template <class T> T* at(uint64_t a) { return reinterpret_cast<T*>(a); }

FILE* f;
void rd(void* p, size_t n) { if (n && std::fread(p, n, 1, f) != 1) std::exit(2); }
template <class T> T get() { T v; rd(&v, sizeof v); return v; }
}  // namespace

namespace tera {
void InvalidateMappedRange(agl::detail::MemoryPool* pool, s64 offset, s64 size) { log(5, reinterpret_cast<u64>(pool), offset, size); }
u64 Thread::GetTlsValue(u32) { return g_tls ? reinterpret_cast<u64>(&g_thread) : 0; }
void* Heap::Alloc(u64 size, u64 align) { log(1, reinterpret_cast<u64>(this), size, align); return at<void>(bump(size)); }
Heap* Heap::GetOverride() { return g_ovr ? at<Heap>(kHeapA) : nullptr; }
void* Heap::AlignedAlloc(u64 align, u64 size) { log(2, 0, size, align); return at<void>(bump(size)); }
void Heap::FreeObject(Heap* heap, void* p) { log(3, reinterpret_cast<u64>(heap), reinterpret_cast<u64>(p), 0); }
void Heap::Free(void* p, Heap* heap) { log(4, reinterpret_cast<u64>(heap), reinterpret_cast<u64>(p), 0); }
HeapManager* HeapManager::GetInstance() { return g_mgr ? &g_manager : nullptr; }
u32 HeapManager::GetTlsSlot() { return 7; }
}  // namespace tera

namespace {
/// Compares two images of the data region word by word where it holds the case's objects: `words` that are pointers or
/// integers exactly, floats within tolerance.
struct Compare {
    const uint8_t *got, *want;
    int worst = 0;             // 0 equal, 1 within tolerance, 2 differs
    std::string first;
    void note(int r, const char* what, uint64_t a) {
        if (r > worst) {
            worst = r;
            char b[160];
            uint32_t g, w;
            std::memcpy(&g, got + (a - kData), 4), std::memcpy(&w, want + (a - kData), 4);
            float gf, wf;
            std::memcpy(&gf, &g, 4), std::memcpy(&wf, &w, 4);
            std::snprintf(b, sizeof b, "%s at %llx: %08x / %08x (%g / %g)", what, (unsigned long long)a, g, w, gf, wf);
            if (r == 2) first = b;
        }
    }
    void exact(const char* what, uint64_t a, size_t n) {
        for (size_t i = 0; i < n; i++)
            if (got[a - kData + i] != want[a - kData + i]) return note(2, what, (a + i) & ~3ull);
    }
    void floats(const char* what, uint64_t a, int n, float scale = 0) {
        for (int i = 0; i < n; i++, a += 4) {
            uint32_t g, w;
            std::memcpy(&g, got + (a - kData), 4), std::memcpy(&w, want + (a - kData), 4);
            if (g == w) continue;
            float gf, wf;
            std::memcpy(&gf, &g, 4), std::memcpy(&wf, &w, 4);
            const bool ok = libs_compare::near(g, w) || std::fabs(gf - wf) <= 2e-6f * scale;
            note(ok ? 1 : 2, what, a);
        }
    }
    /// A record's near and far distance. In mode 3D the near one is the distance to the patch's bilinear surface, found
    /// by halving toward the sub-patch nearest the eye: where two are equally near, the rounding picks, and the point
    /// moves by less than the last sub-patch (kEdge of the distance): counted apart.
    bool edge = false;
    void distances(uint64_t a, int n, bool surface) {
        constexpr float kEdge = 1e-3f;
        for (int i = 0; i < n; i++, a += 4) {
            float g, w;
            std::memcpy(&g, got + (a - kData), 4), std::memcpy(&w, want + (a - kData), 4);
            if (surface && std::fabs(g - w) > 1e-4f * w && std::fabs(g - w) <= kEdge * w) edge = true;
            else floats("record distances", a, 1, 4096);
        }
    }
};

}  // namespace

int main(int argc, char** argv) {
    if (argc < 2 || !(f = std::fopen(argv[1], "rb"))) return 2;
    for (auto [a, n] : {std::pair{kData, kDataSize}, {kHeap, kHeapSize}})
        if (mmap(at<void>(a), n, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0) != at<void>(a)) return 2;
    const uint32_t n = get<uint32_t>();
    uint32_t bad = 0, inexact = 0, edges = 0, records = 0, seams = 0, modes[2] = {};
    std::vector<uint8_t> want(kDataSize);
    for (uint32_t c = 0; c < n; c++) {
        std::memset(at<void>(kData), 0, kDataSize);
        std::memset(at<void>(kHeap), 0, kHeapSize);
        for (uint32_t k = get<uint32_t>(); k; k--) {
            const uint64_t a = get<uint64_t>();
            const uint32_t len = get<uint32_t>();
            rd(at<void>(a), len);
        }
        std::memcpy(want.data(), at<void>(kData), kDataSize);
        const auto stage_a = get<uint64_t>(), scene_a = get<uint64_t>(), ctx_a = get<uint64_t>(), index = get<uint64_t>(), parity = get<uint64_t>();
        alignas(8) uint8_t def[0x40];
        rd(def, sizeof def);
        g_mgr = get<uint8_t>(), g_ovr = get<uint8_t>(), g_tls = get<uint8_t>();
        const uint8_t mode = get<uint8_t>();
        g_align = get<uint32_t>();
        g_heap = get<uint64_t>();
        get<uint32_t>(), get<uint32_t>();
        const uint32_t ret = get<uint32_t>();
        std::vector<uint64_t> log(get<uint32_t>());
        rd(log.data(), log.size() * 8);
        const uint64_t pool_a = get<uint64_t>(), pool_n = get<uint64_t>(), seam_a = get<uint64_t>(), seam_n = get<uint64_t>();
        for (uint32_t k = get<uint32_t>(); k; k--) {
            const uint32_t o = get<uint32_t>();
            rd(want.data() + o, 256);
        }
        g_manager.root_heap = at<tera::Heap>(kHeapC);
        g_thread.current_heap = at<tera::Heap>(kHeapB);
        g_log.clear();
        auto* stage = at<tera::GroundStage>(stage_a);
        tera::Descriptor::SetDefault(reinterpret_cast<tera::Descriptor*>(def));
        // (the blocks: the host's class for the call)
        static const Block block;
        uint64_t vtables[2];
        for (int i = 0; i < 2; i++) {
            void* b = &stage->buffers[i];
            std::memcpy(&vtables[i], b, 8), std::memcpy(b, static_cast<const void*>(&block), 8);
        }
        const uint8_t r = tera::GroundSelect(stage, at<tera::Scene>(scene_a), at<tera::ViewContext>(ctx_a), (u32)index, (u32)parity);

        for (int i = 0; i < 2; i++) std::memcpy(static_cast<void*>(&stage->buffers[i]), &vtables[i], 8);

        Compare k{at<uint8_t>(kData), want.data()};
        if (r != ret) k.note(2, "return", stage_a + 0x468);
        // (the default descriptor lies elsewhere: its address is put back)
        for (uint64_t a = stage_a + 0x428; a == stage_a + 0x428;) {
            if (stage->descriptor == reinterpret_cast<tera::Descriptor*>(def)) stage->descriptor = at<tera::Descriptor>(0x1c000000);
            for (auto*& d : stage->extra_descriptors) if (d == reinterpret_cast<tera::Descriptor*>(def)) d = at<tera::Descriptor>(0x1c000000);
            break;
        }
        // the stage
        k.exact("stage head", stage_a, 0x18);
        k.exact("stage lists", stage_a + 0xa0, 0x230 - 0xa0);
        k.floats("stage rows", stage_a + 0x230, 64);
        for (int i = 0; i < 3; i++) k.exact("class reserved", stage_a + 0x330 + 16 * i, 8), k.floats("class", stage_a + 0x338 + 16 * i, 2);
        k.floats("stage tile", stage_a + 0x360, 5);
        k.exact("stage index", stage_a + 0x374, 4);
        k.floats("stage resolution", stage_a + 0x378, 32);
        k.exact("stage tail", stage_a + 0x3f8, 0x470 - 0x3f8);
        k.exact("record list", reinterpret_cast<uint64_t>(stage->records.data()), 8 * stage->records.capacity());
        k.exact("z seams", reinterpret_cast<uint64_t>(stage->seams_z.data()), 8 * stage->seams_z.capacity());
        k.exact("x seams", reinterpret_cast<uint64_t>(stage->seams_x.data()), 8 * stage->seams_x.capacity());
        k.exact("seam pool", seam_a, 0x20 * seam_n);
        for (uint64_t i = 0; i < pool_n; i++) {
            const uint64_t a = pool_a + 0x80 * i;
            k.exact("record head", a, 8);
            k.floats("record centre", a + 8, 2, 4096), k.floats("record size", a + 0x10, 1);
            k.floats("record heights", a + 0x14, 2, 1700);
            k.exact("record texture", a + 0x20, 0x20);
            k.distances(a + 0x40, 2, mode == 1);
            k.floats("record corners", a + 0x48, 4, 1700);
            k.exact("record links", a + 0x58, 0x28);
        }
        // the work state: the bucket store and the lists' heads
        if (stage->work) {
            const uint64_t w = reinterpret_cast<uint64_t>(stage->work), s = reinterpret_cast<uint64_t>(stage->work->buckets);
            k.exact("work", w, 0x58), k.exact("bucket store", s, 0x38);
            for (int b = 0; b < 40; b++) k.exact("bucket counts", reinterpret_cast<uint64_t>(stage->work->buckets->buckets.data()) + 0x108 * b + 0x100, 8);
        }
        // the resources' flags (every resource the node tree has: anything the engine changed outside the objects above)
        auto* res_lo = at<tera::Scene>(scene_a);
        std::vector<tera::Node*> todo;
        if (res_lo->root) todo.push_back(res_lo->root);
        while (!todo.empty()) {
            tera::Node* nd = todo.back();
            todo.pop_back();
            for (tera::Node* ch : nd->children) if (ch) todo.push_back(ch);
            for (tera::Resource** p = nd->resources; *p; p++) k.exact("resource", reinterpret_cast<uint64_t>(*p), sizeof(tera::Resource));
        }
        if (g_log != log) { k.worst = 2; if (k.first.empty()) k.first = "heap / NVN calls"; }
        if (k.worst == 2) {
            if (bad < 20) std::printf("case %u (mode %u): %s\n", c, mode, k.first.c_str());
            bad++;
        }
        inexact += k.worst == 1, edges += k.edge;
        records += stage->records.size(), seams += stage->seams_z.size() + stage->seams_x.size();
        modes[mode == 1]++;
    }
    libs_compare::summary(n, bad, inexact);
    std::printf("records %u, seams %u, mode 3D %u of %u, knife-edge surface distances in %u\n", records, seams, modes[1], n, edges);
    return bad != 0;
}
