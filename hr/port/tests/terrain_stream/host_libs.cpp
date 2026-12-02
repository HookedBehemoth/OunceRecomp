// Runs tera::StreamManager's terrain requests (libs/src/tera/tera_Stream.cpp) on emu.py's cases, in place at the
// emulator's address: results, calls with the requests' bytes and names, and the region after are compared bitwise.
// Build and run: LIBS=1 hr/port/tests/run.sh terrain_stream [seed]
#include <sys/mman.h>

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "tera/tera_System.h"

namespace {
constexpr uint64_t kD = 0x10000000, kRSize = 0x14000;
struct Entry { uint32_t id; uint64_t a, r; std::vector<uint8_t> data; };
std::vector<Entry> g_log;
size_t g_at;
bool g_bad;
uint64_t at(const void* p) { return reinterpret_cast<uint64_t>(p); }
uint64_t hook(uint32_t id, uint64_t a, const std::vector<uint8_t>& data = {}) {
    if (g_at >= g_log.size()) { g_bad = true; return 0; }
    const Entry& e = g_log[g_at++];
    if (e.id != id || e.a != a || e.data != data) {
        g_bad = true;
        if (e.id == id && e.data.size() == data.size())
            for (size_t i = 0; i < data.size(); i++) {
                if (data[i] == e.data[i]) continue;
                std::printf("  call %u data +%#zx\n", id, i);
                break;
            }
        else std::printf("  call %u, engine %u (%zu, %zu bytes)\n", id, e.id, data.size(), e.data.size());
    }
    return e.r;
}
std::vector<uint8_t> bytes(const void* p, size_t n, std::initializer_list<std::pair<size_t, size_t>> holes) {
    std::vector<uint8_t> v(static_cast<const uint8_t*>(p), static_cast<const uint8_t*>(p) + n);
    for (auto [o, s] : holes) std::memset(v.data() + o, 0, s);
    return v;
}
void text(std::vector<uint8_t>& v, const char* s) { v.insert(v.end(), s, s + std::strlen(s) + 1); }
std::vector<uint8_t> drop_bytes(const tera::StreamDrop& d) {
    auto v = bytes(&d, 0x58, {{0, 8}, {0xe, 2}, {0x3c, 4}, {0x41, 7}, {0x48, 8}});
    text(v, d.name);
    return v;
}
std::vector<uint8_t> word(uint64_t a) { return bytes(&a, 8, {}); }

struct Owner : tera::StreamOwner {
    s32 Notify(const tera::StreamNotice& n, s32 event) override {
        auto v = bytes(&n, 0x48, {{12, 4}});
        const auto e = bytes(&event, 4, {});
        v.insert(v.end(), e.begin(), e.end());
        hook(10, at(this), v);
        return 0;
    }
};
struct FrameHeap : tera::StreamFrameHeap {
    void unk_00() override {} void unk_08() override {} void unk_10() override {} void unk_18() override {}
    void unk_20() override {} void unk_28() override {} void unk_30() override {}
    void* Alloc(u64, s32, u32, u32, u32) override { return nullptr; }
    void Free(u64 a) override { hook(8, at(this), word(a)); }
};
struct Heap : tera::StreamHeap {
    void unk_00() override {} void unk_08() override {} void unk_10() override {} void unk_18() override {}
    void unk_20() override {} void unk_28() override {} void unk_30() override {} void unk_38() override {}
    void* Alloc(u64, s32, u32, u32, u32) override { return nullptr; }
    void Free(u64 a) override { hook(9, at(this), word(a)); }
    void unk_50() override {} void unk_58() override {} void unk_60() override {} void unk_68() override {}
    void unk_70() override {} void unk_78() override {} void unk_80() override {} void unk_88() override {}
    void unk_90() override {} void unk_98() override {}
    bool Contains(u64 a) override { return hook(7, at(this), word(a)) & 1; }
};
}  // namespace
namespace nn::os {
void LockMutex(MutexType* p) { hook(1, at(p)); }
void UnlockMutex(MutexType* p) { hook(2, at(p)); }
}  // namespace nn::os
namespace tera {
StreamPost StreamManager::Cancel(const StreamDrop& d) { return {static_cast<StreamResult>(hook(3, 0, drop_bytes(d))), nullptr}; }
void StreamManager::Drop(const StreamDrop& d) { hook(5, 0, drop_bytes(d)); }
void StreamManager::DestroyTexture(StreamTexture* t) { hook(6, at(t)); }
StreamPost StreamManager::Post(const StreamRequest& r, bool limited) {
    auto v = bytes(&r, 0xb0, {{0, 16}, {0x2c, 4}, {0x34, 4}});
    text(v, r.name), text(v, r.file);
    return {static_cast<StreamResult>(hook(4, limited, v)), nullptr};
}
}  // namespace tera

int main(int, char** argv) {
    auto map = [](uint64_t a, size_t n) {
        return mmap(reinterpret_cast<void*>(a), n, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0) == reinterpret_cast<void*>(a);
    };
    if (!map(kD, kRSize) || !map(0x84eb0000, 0x1000)) return 2;
    auto* def = reinterpret_cast<tera::Descriptor*>(0x84eb0920);
    def->id = 7, def->slot = 0x1f;
    def->type_name.Init(), def->short_name.Init();
    tera::Descriptor::SetDefault(def);
    auto* mem = reinterpret_cast<uint8_t*>(kD);
    static FrameHeap frame;
    static Heap heap;
    static Owner owner;
    FILE* f = std::fopen(argv[1], "rb");
    auto rd = [&](void* p, size_t n) { if (n && std::fread(p, n, 1, f) != 1) std::exit(2); };
    uint32_t n, bad = 0;
    rd(&n, 4);
    std::vector<uint8_t> after(kRSize);
    for (uint32_t i = 0; i < n; i++) {
        uint32_t fn, kind, prio, notify, nl;
        uint64_t addr, res, got = 0;
        rd(&fn, 4), rd(&addr, 8), rd(&kind, 4), rd(&prio, 4), rd(&notify, 4), rd(mem, kRSize), rd(&res, 8), rd(after.data(), kRSize), rd(&nl, 4);
        g_log.resize(nl);
        for (Entry& e : g_log) {
            uint32_t size;
            rd(&e.id, 4), rd(&e.a, 8), rd(&e.r, 8), rd(&size, 4);
            e.data.resize(size);
            rd(e.data.data(), size);
        }
        g_at = 0, g_bad = false;
        const uint64_t objects[5] = {0x10000, 0x10100, 0x10200, 0x10300, 0xf740};
        uint64_t saved[5];
        for (int k = 0; k < 5; k++) std::memcpy(&saved[k], mem + objects[k], 8), std::memcpy(mem + objects[k], k == 4 ? static_cast<void*>(&owner) : k == 1 ? static_cast<void*>(&frame) : static_cast<void*>(&heap), 8);
        auto& man = *reinterpret_cast<tera::StreamManager*>(mem);
        auto& scene = *reinterpret_cast<tera::Scene*>(mem + 0x8000);
        auto& node = *reinterpret_cast<tera::Node*>(mem + 0xb800);
        const u8& id = mem[0xf700];
        if (fn == 0) got = man.ReleaseTexture(scene, node, id, notify);
        if (fn == 1) got = static_cast<uint32_t>(man.CancelLoad(scene, node, id));
        if (fn == 2) got = static_cast<uint32_t>(man.PostLoad(scene, node, id, prio, notify));
        if (fn == 3) got = man.FreeMemory(addr);
        for (int k = 0; k < 5; k++) std::memcpy(mem + objects[k], &saved[k], 8);
        bool ok = !g_bad && g_at == nl && got == res;
        if (!ok && bad < 10) std::printf("case %u fn %u: result %llx engine %llx, calls %zu of %u%s\n", i, fn, (unsigned long long)got, (unsigned long long)res, g_at, nl, g_bad ? ", differ" : "");
        for (uint32_t o = 0; o < kRSize && ok; o++) {
            if (mem[o] == after[o]) continue;
            if (bad < 10) std::printf("case %u fn %u: region +%#x: libs %02x engine %02x\n", i, fn, o, mem[o], after[o]);
            ok = false;
        }
        bad += !ok;
    }
    std::printf("%u cases, %u differ\n", n, bad);
    return bad != 0;
}
