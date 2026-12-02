// libs' load of an effect file (vfx_ResourceFile) against the engine's 0x81272760 run by emu.py, and the four look-ups by
// number (shaders 0x81275060, compute shaders 0x812751a0, textures 0x812752e0, meshes 0x812753e0) after every whole load,
// with numbers that the file has and that it has not. The engine runs its hash maps and the linear allocator (vfx_LinearAllocator).
// Stubs, which log what they get and answer at random: the allocator (it fails at times), a shader file's and a mesh's setup,
// a set owner's setup 0x81271340, a shader by its index. Stubs that only log: the release after a failure 0x81273c00, a set
// owner's constructor, a texture file's opening. Stubs that answer from their input: cityhash64 (a short hash), strings.
// libs' Resource is made in place. Everything is compared exactly: the logs, the returned flag, and the region but the maps
// (seen through the look-ups), the vtable and the meshes themselves (their constructor is not ported).
// Not tested: a full memory inside the maps (libs' use the standard allocator), textures inside a file (the driver's work),
// a mesh's name that its own table lacks (the engine stops). The memory handed out starts as zeros.
#include <sys/mman.h>

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <new>
#include <vector>

#include "nn/vfx/vfx_ResourceFile.h"
#include "port/tests/libs_compare.h"

namespace {
using namespace nn::vfx;
constexpr uintptr_t DATA = 0x10000000, SIZE = 0x7000, VT = 0x21000000, MAPS = 0xe8, MAPS_END = 0x200;
uint8_t* const D = reinterpret_cast<uint8_t*>(DATA);
FILE* fin;
void rd(void* p, size_t n) {
    if (n && std::fread(p, n, 1, fin) != 1) { std::puts("short read"); std::exit(2); }
}
uint32_t rd32() { uint32_t v; rd(&v, 4); return v; }
using Event = std::vector<uint32_t>;
std::vector<Event> g_log, g_want;
uint32_t low(const void* p) { return static_cast<uint32_t>(reinterpret_cast<uintptr_t>(p)); }
uint32_t low(uint64_t v) { return static_cast<uint32_t>(v); }
void words(Event& e, const void* p, size_t n) {
    const size_t at = e.size();
    e.resize(at + n);
    if (n) std::memcpy(&e[at], p, 4 * n);
}
uint32_t log_result(Event e) {
    const size_t i = g_log.size();
    const uint32_t v = i < g_want.size() && !g_want[i].empty() ? g_want[i].back() : 0;
    e.push_back(v);
    g_log.push_back(e);
    return v;
}
template <class T>
T field(const void* p, size_t o) { T v; std::memcpy(&v, static_cast<const uint8_t*>(p) + o, sizeof v); return v; }
template <class T>
T* pointer(uint32_t v) { return reinterpret_cast<T*>(static_cast<uintptr_t>(v)); }

struct HostHeap : Heap {
    void* Allocate(u64 size, u64 alignment) override {
        return pointer<void>(log_result({0x18, low(static_cast<Allocator*>(this)), low(size), low(alignment)}));
    }
    bool IsFreeNeeded() override { return log_result({0x60, low(static_cast<Allocator*>(this))}); }
};
}  // namespace

namespace nn::vfx {
bool ShaderFile::Init(const nn::gfx::Device* d, const u8* p, System* s) {
    pData = reinterpret_cast<const ShaderFileData*>(p);
    return log_result({0x9000, low(this), low(d), low(p), low(s)});
}
const nn::gfx::Shader* ShaderFile::GetShader(s32 i) const {
    return pointer<nn::gfx::Shader>(log_result({0x9001, low(this), static_cast<uint32_t>(i)}));
}
void Resource::Release(const ResourceLoadInfo& info) {
    Event e{0x9002, low(this)};
    words(e, &info, 8);
    g_log.push_back(e);
}
TextureFile* LoadTextureFile(const nn::gfx::Device*, const void* p) {
    g_log.push_back({0x9003, low(p)});
    return const_cast<TextureFile*>(static_cast<const TextureFile*>(p));
}
bool FileMesh::Init(const nn::gfx::Device* d, Heap* h, const u8* p, std::string_view n) {
    return log_result({0x9004, low(this), low(d), low(h), low(p), low(n.data()), low(n.size())});
}
void MeshPrimitive::BindVertexBuffer(nn::gfx::CommandBuffer*, s32, PrimitiveDrawInfo&) const {}
void MeshPrimitive::DrawInstanced(nn::gfx::CommandBuffer*, s32, s32, PrimitiveDrawInfo&) const {}
EmitterSetOwner* ConstructEmitterSetOwner(void* p) {
    g_log.push_back({0x9005, low(p)});
    return static_cast<EmitterSetOwner*>(p);
}
bool InitEmitterSetOwner(EmitterSetOwner* o, const EmitterSetData& d, const EmitterSetOwnerInitInfo& info, std::string_view n) {
    Event e{0x9006, low(o), low(&d)};
    words(e, &info, 12);
    e.push_back(low(n.data()));
    e.push_back(low(n.size()));
    return log_result(e);
}
u64 CalcNameHash(std::string_view name) {
    uint64_t h = name.size();
    for (unsigned char c : name) h = h * 0x100000001b3 ^ c;
    return h;
}
// The same as vfx_ParticleResource.cpp's, which has its own test
s32 NameTable::Find(std::string_view name) const {
    const u64 hash = CalcNameHash(name);
    for (s32 i = 0; i < count; i++)
        if (pHashes[i] == hash) return name == ppNames[i] ? i : -1;
    return -1;
}
}  // namespace nn::vfx

int main(int argc, char** argv) {
    if (argc < 2) return 2;
    if (mmap(D, 0x10000, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0) != D) return 2;
    fin = std::fopen(argv[1], "rb");
    if (!fin) return 2;
    const uint32_t n = rd32();
    uint32_t bad = 0, shown = 0, whole = 0;
    static_assert(sizeof(Resource) <= MAPS_END);
    alignas(16) static HostHeap heap;
    Heap* const pEngineHeap = reinterpret_cast<Heap*>(D + 0x380);
    std::vector<uint8_t> before(SIZE), after(SIZE);
    for (uint32_t c = 0; c < n; c++) {
        g_want.assign(rd32(), {});
        for (Event& e : g_want) { e.resize(rd32()); rd(e.data(), 4 * e.size()); }
        rd(before.data(), SIZE);
        rd(after.data(), SIZE);
        std::memcpy(D, before.data(), SIZE);
        g_log.clear();
        std::memcpy(static_cast<void*>(pEngineHeap), &heap, sizeof(Heap));
        Resource* pResource = new (D) Resource;
        std::memcpy(D + 0x28, &before[0x28], 4);   // what the load must clear
        D[0x31] = before[0x31];
        const bool ok = pResource->Load(*reinterpret_cast<ResourceData*>(D + 0x200), *reinterpret_cast<ResourceLoadInfo*>(D + 0x2c0),
                                        0x1234, {reinterpret_cast<const char*>(D + 0x1800), 9});
        whole += ok;
        g_log.push_back({0x9007, ok});
        std::vector<uint8_t> mine(D, D + SIZE);
        for (u64 key = 0; ok && key < 13; key++) {
            const auto found = [key](uint32_t kind, const void* p) { g_log.push_back({0x9008 + kind, low(key), low(p)}); };
            found(0, pResource->FindShader(key));
            found(1, pResource->FindComputeShader(key));
            found(2, pResource->FindTexture(key));
            found(3, pResource->FindPrimitive(key));
        }
        pResource->~Resource();
        const uint32_t meshes = field<uint32_t>(after.data(), 0xd0), meshCount = field<uint32_t>(after.data(), 0xd8);
        for (std::vector<uint8_t>* p : {&mine, &after}) {
            std::fill_n(p->begin(), 8, 0);
            std::fill(p->begin() + MAPS, p->begin() + MAPS_END, 0);
            std::copy_n(before.begin() + 0x380, sizeof(Heap), p->begin() + 0x380);
            if (meshCount) std::fill_n(p->begin() + (meshes - DATA), 0x350 * meshCount, 0);
        }
        const bool log = g_log == g_want;
        if (log && mine == after) continue;
        bad++;
        if (shown++ >= 6) continue;
        std::printf("case %u: differs (%s)\n", c, log ? "memory" : "log");
        for (uintptr_t o = 0, k = 0; o < SIZE && k < 8; o += 4) {
            const uint32_t a = field<uint32_t>(mine.data(), o), b = field<uint32_t>(after.data(), o);
            if (a != b) std::printf("  +0x%lx: libs %08x engine %08x\n", o, a, b), k++;
        }
        for (size_t i = 0; !log && i < std::max(g_log.size(), g_want.size()); i++) {
            if (i < g_log.size() && i < g_want.size() && g_log[i] == g_want[i]) continue;
            std::printf("  entry %zu: libs", i);
            if (i < g_log.size()) for (uint32_t v : g_log[i]) std::printf(" %x", v);
            std::printf("\n   engine");
            if (i < g_want.size()) for (uint32_t v : g_want[i]) std::printf(" %x", v);
            std::puts("");
            break;
        }
    }
    std::printf("loaded whole: %u\n", whole);
    libs_compare::summary(n, bad, 0);
    return bad != 0;
}
