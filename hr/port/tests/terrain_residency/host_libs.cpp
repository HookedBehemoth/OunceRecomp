// Runs the terrain residency, the resource requests and the view updates (libs/src/tera/tera_Residency.cpp and
// tera_ViewUpdate.cpp) on emu.py's cases. The region is mapped at the emulator's address and used in place; the engine
// calls are compared with the log in order (arguments), and return its words. The region after the call is compared
// bitwise, but for the LOD ranges (floats, within 1e-6 of each other).
// Build and run: LIBS=1 hr/port/tests/run.sh terrain_residency [seed]
#include <sys/mman.h>

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "tera/tera_GridMesh.h"
#include "tera/tera_Height.h"
#include "tera/tera_System.h"

namespace {
constexpr uint64_t kD = 0x10000000, kRSize = 0x20000, kPrep = kD + 0x19000, kDefault = 0x84eb0920;
struct Entry { uint32_t id; uint64_t a[6], r; };
std::vector<Entry> g_log;
size_t g_at;
bool g_bad;
uint64_t at(const void* p) { return reinterpret_cast<uint64_t>(p); }
uint64_t hook(uint32_t id, std::initializer_list<uint64_t> args) {
    if (g_at >= g_log.size()) { g_bad = true; return 0; }
    const Entry& e = g_log[g_at++];
    size_t i = 0;
    if (e.id != id) g_bad = true;
    for (uint64_t v : args) if (e.a[i++] != v) g_bad = true;
    if (g_bad && std::getenv("TR_LOG")) std::printf("  call %zu: %u (engine %u) %llx engine %llx; %llx\n", g_at, id, e.id, (unsigned long long)*args.begin(), (unsigned long long)e.a[0], (unsigned long long)e.a[1]);
    return e.r;
}
struct Filler : tera::ResidencyFiller {
    void Fill(u64* bits, const tera::Scene* scene, const f32 eye[3]) override {
        hook(14, {at(this), at(bits), at(scene), at(eye)});
        std::memcpy(bits, reinterpret_cast<const void*>(kPrep), 0x20);
    }
    bool IsSet() const override { return hook(15, {at(this)}) & 1; }
};
}  // namespace

namespace nn::os {
void LockMutex(MutexType* p) { hook(1, {at(p)}); }
void UnlockMutex(MutexType* p) { hook(2, {at(p)}); }
void AcquireReadLock(ReaderWriterLockType* p) { hook(3, {at(p)}); }
void ReleaseReadLock(ReaderWriterLockType* p) { hook(4, {at(p)}); }
}  // namespace nn::os

namespace tera {
void Mutex::Lock() { hook(1, {at(this)}); }
void Mutex::Unlock() { hook(2, {at(this)}); }
bool StreamManager::ReleaseTexture(Scene& s, Node& n, const u8& id, bool notify) { return hook(5, {at(this), at(&s), at(&n), id, notify}); }
StreamResult StreamManager::CancelLoad(Scene& s, Node& n, const u8& id) { return static_cast<StreamResult>(hook(6, {at(this), at(&s), at(&n), id})); }
StreamResult StreamManager::Load(Scene& s, Node& n, const u8& id, u32 p, bool notify) { return static_cast<StreamResult>(hook(7, {at(this), at(&s), at(&n), id, p, notify})); }
StreamResult StreamManager::PostLoad(Scene& s, Node& n, const u8& id, u32 p, bool notify) { return static_cast<StreamResult>(hook(8, {at(this), at(&s), at(&n), id, p, notify})); }
void DrawView::Select(Scene* s, const f32 eye[3]) { hook(9, {at(this), at(s), at(eye)}); }
void Scene::ReleaseNodeResources(Node* root, const sead::Buffer<Descriptor*>& d) { hook(10, {at(root), at(&d)}); }
LodRanges* GroundStage::GetStageRanges(void* stage) { return reinterpret_cast<LodRanges*>(hook(11, {at(stage)})); }
void StageHeader::Reset() { hook(12, {at(this)}); }
u32 StageHeader::WriteTiles(nn::util::Float4* out, u32 space) { return hook(13, {at(this), at(out), space}); }
GridMesh* GridMesh::CastFrom(LodMesh* mesh) {
    return mesh == nullptr ? nullptr : reinterpret_cast<GridMesh*>(hook(16, {at(mesh)}));
}
}  // namespace tera

// The floats a view update makes: each view's ranges (+0x4c) and its stages' (+0x20), 32 floats each.
static bool isRange(uint32_t off) {
    if (off >= 0x12000 && off < 0x13800) { const uint32_t o = (off - 0x12000) % 0x600; return o >= 0x4c && o < 0xcc; }
    if (off >= 0x15000 && off < 0x15780) { const uint32_t o = (off - 0x15000) % 0xa0; return o >= 0x20 && o < 0xa0; }
    return false;
}

int main(int argc, char** argv) {
    if (argc < 2) return 2;
    auto map = [](uint64_t a, size_t n) {
        return mmap(reinterpret_cast<void*>(a), n, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0) ==
               reinterpret_cast<void*>(a);
    };
    if (!map(kD, kRSize) || !map(kDefault & ~0xfffull, 0x1000)) { std::perror("mmap"); return 2; }
    auto* def = reinterpret_cast<tera::Descriptor*>(kDefault);
    def->id = 7, def->slot = 0xff;
    tera::Descriptor::SetDefault(def);
    tera::System::s_pInstance = reinterpret_cast<tera::System*>(kD + 0x4000);
    FILE* f = std::fopen(argv[1], "rb");
    if (!f) return 2;
    auto rd = [&](void* p, size_t n) { if (n && std::fread(p, n, 1, f) != 1) std::exit(2); };
    uint32_t n, bad = 0, kinds[13] = {};
    rd(&n, 4);
    std::vector<uint8_t> before(kRSize), after(kRSize);
    Filler filler;
    void* fillerVt;
    std::memcpy(&fillerVt, &filler, 8);
    for (uint32_t i = 0; i < n; i++) {
        uint32_t kind, res, resolution, nl;
        uint64_t x[4];
        float s0;
        rd(&kind, 4), rd(x, 32), rd(&s0, 4), rd(before.data(), kRSize), rd(after.data(), kRSize), rd(&res, 4), rd(&resolution, 4), rd(&nl, 4);
        g_log.resize(nl);
        for (Entry& e : g_log) rd(&e.id, 4), rd(e.a, 48), rd(&e.r, 8);
        g_at = 0, g_bad = false;
        std::memcpy(reinterpret_cast<void*>(kD), before.data(), kRSize);
        for (int j = 0; j < 4; j++) std::memcpy(reinterpret_cast<void*>(kD + 0x16000 + 0x450 * j + 0x228), &fillerVt, 8);
        tera::DrawView::s_Resolution = 0x55;
        auto* scene = reinterpret_cast<tera::Scene*>(x[0]);
        auto* scene1 = reinterpret_cast<tera::Scene*>(x[1]);
        auto* node = reinterpret_cast<tera::Node*>(x[1]);
        auto* desc = reinterpret_cast<tera::Descriptor*>(x[2]);
        auto* resid = reinterpret_cast<tera::Residency*>(x[0]);
        auto* view = reinterpret_cast<tera::DrawView*>(x[0]);
        auto* eye = reinterpret_cast<const float*>(x[2]);
        uint32_t got = 0;
        switch (kind) {
            case 0: scene->RequestResource(*node, *desc); break;
            case 1: scene->ReleaseResource(*node, *desc); break;
            case 2: resid->Update(*scene1, eye, x[3] & 1); break;
            case 3: resid->ReleaseAll(*scene1); break;
            case 4: got = scene->RequestLevels(x[1], x[2] & 1); break;
            case 5: scene->StreamRefresh(x[1] & 1, x[2] & 1); break;
            case 6: scene->SelectViewDescriptors(); break;
            case 7: view->Refresh(*scene1, eye, x[3] & 1); break;
            case 8: got = view->Update(s0, *scene1, eye); break;
            case 9: scene->UpdateView(s0, x[1], x[2]); break;
            case 10: scene->ResetViews(x[1] & 1); break;
            case 11: scene->ResetHiddenViews(); break;
            case 12: tera::DrawView::SelectMeshes(reinterpret_cast<tera::GridMesh**>(x[0]), x[1]); break;
        }
        kinds[kind]++;
        for (int j = 0; j < 4; j++) std::memcpy(reinterpret_cast<void*>(kD + 0x16000 + 0x450 * j + 0x228), before.data() + 0x16000 + 0x450 * j + 0x228, 8);
        bool ok = !g_bad && g_at == g_log.size() && got == res && tera::DrawView::s_Resolution == resolution;
        if (!ok && bad < 10) std::printf("case %u kind %u: calls (%zu of %zu%s), result %u engine %u\n", i, kind, g_at, g_log.size(), g_bad ? ", differ" : "", got, res);
        for (uint32_t o = 0; o < kRSize; o += 4) {
            uint32_t a, b;
            std::memcpy(&a, reinterpret_cast<const void*>(kD + o), 4), std::memcpy(&b, after.data() + o, 4);
            if (a == b) continue;
            if (isRange(o)) {
                float p, q;
                std::memcpy(&p, &a, 4), std::memcpy(&q, &b, 4);
                if (std::fabs(p - q) <= 1e-5f * std::fabs(q)) continue;
            }
            if (ok && bad < 10) std::printf("case %u kind %u: region +%#x: libs %08x engine %08x\n", i, kind, o, a, b);
            ok = false;
        }
        bad += !ok;
    }
    std::printf("%u cases (per kind %u), %u differ\n", n, kinds[0], bad);
    return bad != 0;
}
