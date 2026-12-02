// Runs tera::ReadSceneFile (libs/src/tera/tera_SceneFile.cpp) on emu.py's cases, in place at the emulator's address: the
// result, the calls and the region after are compared bitwise (the nodes' positions within 1e-3).
// Build and run: LIBS=1 hr/port/tests/run.sh terrain_scene_file [seed]
#include <sys/mman.h>

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#include "tera/tera_SceneFile.h"
#include "tera/tera_System.h"

namespace {
constexpr uint64_t kD = 0x10000000, kRSize = 0x20000;
struct Entry { uint32_t id; uint64_t a[2]; float f[2]; uint64_t r; std::string text; };
std::vector<Entry> g_log;
size_t g_at;
bool g_bad, g_end;
uint64_t at(const void* p) { return reinterpret_cast<uint64_t>(p); }
uint64_t hook(uint32_t id, uint64_t a, uint64_t b = 0, float x = 0, float y = 0, const std::string& text = {}) {
    if (g_at >= g_log.size()) { g_bad = true; return 0; }
    const Entry& e = g_log[g_at++];
    if (e.id != id || e.a[0] != a || e.a[1] != b || std::fabs(e.f[0] - x) > 1e-3f || std::fabs(e.f[1] - y) > 1e-3f || e.text != text) {
        if (!g_bad) std::printf("  call %u (%llx %llx %g %g), engine %u (%llx %llx %g %g)\n", id, (unsigned long long)a, (unsigned long long)b, x, y, e.id, (unsigned long long)e.a[0], (unsigned long long)e.a[1], e.f[0], e.f[1]);
        g_bad = true;
    }
    return e.r;
}
struct Type : tera::ResourceType {
    void* Cast(const void*) override { return nullptr; }
    void unk_08() override {}
    void Destroy() override { hook(4, at(this)); }
    void unk_18() override {} void unk_20() override {} ResourceType* Clone(void*, u32) override { return nullptr; } void unk_30() override {}
    void unk_38() override {} void unk_40() override {}
    void GetExtraSize(u32*, tera::Descriptor*) override {}
    void MakeExtra(void*, u32, const void*, u32, const tera::Descriptor*) override {} u8 GetExtraVersion() override { return 0; }
    bool DecodeTexels(void*, const void*, u32, u32, const tera::Descriptor*) override { return false; } void unk_68() override {}
    void unk_70() override {} void unk_78() override {} void unk_80() override {} void unk_88() override {}
    void unk_90() override {} void unk_98() override {}
    void ReadRecord(tera::Resource* resource, const void* record) override { hook(5, at(resource), at(record)); }
};
struct Listener : tera::SceneListener {
    void OnSceneRead(tera::Scene& scene) override {
        hook(7, at(&scene));
    }
    bool IsSet() override { return hook(6, at(this)) & 1; }
};
}  // namespace
namespace tera {
System* System::s_pInstance = nullptr;
void Descriptor::UpdateTextureSize() { hook(1, at(this)); }
ResourceType* ResourceType::Create(void* buffer, u32 size, const char* const& name) {
    return reinterpret_cast<ResourceType*>(hook(2, at(buffer), size, 0, 0, std::string(name, std::strlen(name) + 1)));
}
NormalMapType* NormalMapType::CastFrom(ResourceType* t) { return reinterpret_cast<NormalMapType*>(hook(3, at(t))); }
Node* SceneGetOrCreateNode(Scene* scene, Heap*, const nn::util::Float2& p, f32 size) {
    uint32_t w;
    std::memcpy(&w, &size, 4);  // (the size bitwise)
    scene->root_x = 77.0f, scene->root_z = -55.0f;
    return reinterpret_cast<Node*>(hook(8, at(scene), w, p.x, p.y));
}
void Scene::ReleaseNodeResources(Node* root, const sead::Buffer<Descriptor*>& d) { hook(9, at(root), at(&d)); }
void Scene::SelectViewDescriptors() { g_end = true; }
HeapManager* HeapManager::GetInstance() { return nullptr; }
void* Heap::AlignedAlloc(u64 align, u64 size) { return reinterpret_cast<void*>(hook(10, align, size)); }
void SetUpMaterialTextures(Scene&, const SceneFile&) { g_bad = true; }
}  // namespace tera

int main(int, char** argv) {
    auto map = [](uint64_t a, size_t n) {
        return mmap(reinterpret_cast<void*>(a), n, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0) == reinterpret_cast<void*>(a);
    };
    if (!map(kD, kRSize) || !map(0x84eb0000, 0x1000)) return 2;
    auto* def = reinterpret_cast<tera::Descriptor*>(0x84eb0920);
    def->id = 7, def->slot = 0x1f;
    tera::Descriptor::SetDefault(def);
    tera::System::s_pInstance = reinterpret_cast<tera::System*>(kD + 0x4000);
    auto* mem = reinterpret_cast<uint8_t*>(kD);
    static Type type;
    static Listener listener;
    FILE* f = std::fopen(argv[1], "rb");
    auto rd = [&](void* p, size_t n) { if (n && std::fread(p, n, 1, f) != 1) std::exit(2); };
    uint32_t n, bad = 0, read = 0;
    rd(&n, 4);
    std::vector<uint8_t> after(kRSize);
    for (uint32_t i = 0; i < n; i++) {
        uint32_t end, nl;
        rd(mem, kRSize), rd(&end, 4), rd(after.data(), kRSize), rd(&nl, 4);
        g_log.resize(nl);
        for (Entry& e : g_log) {
            uint32_t size;
            rd(&e.id, 4), rd(e.a, 16), rd(e.f, 8), rd(&e.r, 8), rd(&size, 4);
                        e.text.resize(size);
            rd(e.text.data(), size);
        }
        g_at = 0, g_bad = g_end = false;
        uint64_t saved[2];
        std::memcpy(&saved[0], mem + 0x1c200, 8), std::memcpy(&saved[1], mem + 0x4438, 8);
        std::memcpy(mem + 0x1c200, static_cast<void*>(&type), 8), std::memcpy(mem + 0x4438, static_cast<void*>(&listener), 8);
        const bool got = tera::ReadSceneFile(*reinterpret_cast<tera::Scene*>(kD), nullptr, *reinterpret_cast<tera::SceneFile*>(mem + 0xa000));
        std::memcpy(mem + 0x1c200, &saved[0], 8), std::memcpy(mem + 0x4438, &saved[1], 8);
        read += got;
        bool ok = !g_bad && g_at == nl && got == (end != 0) && g_end == (end != 0);
        if (!ok && bad < 10) std::printf("case %u: read %d engine %u, calls %zu of %u%s\n", i, got, end, g_at, nl, g_bad ? ", differ" : "");
        for (uint32_t o = 0; o < kRSize && ok; o++) {
            if (mem[o] == after[o]) continue;
            if (bad < 10) std::printf("case %u: region +%#x: libs %02x engine %02x\n", i, o, mem[o], after[o]);
            ok = false;
        }
        bad += !ok;
    }
    std::printf("%u cases (%u read), %u differ\n", n, read, bad);
    return bad != 0;
}
