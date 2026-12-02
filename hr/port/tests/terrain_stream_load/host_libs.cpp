// Runs tera::StreamManager's LoadTexture, Allocate and GetLargestFree (libs/src/tera/tera_StreamLoad.cpp,
// tera_StreamAlloc.cpp) on emu.py's cases, in place at the emulator's address: results, every call with its bytes, and
// the region after.
// Build and run: LIBS=1 hr/port/tests/run.sh terrain_stream_load [seed]
#include <sys/mman.h>

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "tera/tera_System.h"

namespace {
constexpr uint64_t kD = 0x10000000, kRSize = 0x26000;
using Bytes = std::vector<uint8_t>;
struct Entry { uint32_t id; uint64_t a, r; Bytes data, out; };
std::vector<Entry> g_log;
size_t g_at;
bool g_bad;
uint64_t at(const void* p) { return reinterpret_cast<uint64_t>(p); }
uint64_t hook(uint32_t id, uint64_t a, const Bytes& data = {}, void* out = nullptr) {
    if (g_bad) return 0;
    if (g_at >= g_log.size()) { g_bad = true; std::printf("  call %u past the engine's\n", id); return 0; }
    const Entry& e = g_log[g_at++];
    if (e.id != id || e.a != a || e.data != data) {
        g_bad = true;
        std::printf("  call %zu: %u, engine %u, argument %llx, engine %llx%s\n", g_at, id, e.id, (unsigned long long)a, (unsigned long long)e.a, e.data != data ? ", data" : "");
        for (size_t i = 0; i < data.size() && i < e.data.size(); i++) if (data[i] != e.data[i]) { std::printf("  +%#zx %02x engine %02x\n", i, data[i], e.data[i]); break; }
        return 0;
    }
    if (out != nullptr && !e.out.empty()) std::memcpy(out, e.out.data(), e.out.size());
    return e.r;
}
Bytes bytes(const void* p, size_t n) { return Bytes(static_cast<const uint8_t*>(p), static_cast<const uint8_t*>(p) + n); }
template <class T> Bytes value(T v) { return bytes(&v, sizeof v); }
Bytes operator+(Bytes a, const Bytes& b) { a.insert(a.end(), b.begin(), b.end()); return a; }
Bytes hole(Bytes v, size_t o, size_t n) { std::memset(v.data() + o, 0, n); return v; }
Bytes alloc(u64 size, s32 align, u32 a, u32 b, u32 c) { return value(size) + value(align) + value(a) + value(b) + value(c); }
#define U(n) void unk_##n() override {}
struct FrameHeap : tera::StreamFrameHeap {
    U(00) U(08) U(10) U(18) U(20) U(28) U(30)
    void* Alloc(u64 s, s32 al, u32 a, u32 b, u32 c) override { return reinterpret_cast<void*>(hook(8, at(this), alloc(s, al, a, b, c))); }
    void Free(u64 a) override { hook(10, at(this), value(a)); }
};
struct Heap : tera::StreamHeap {
    U(00) U(08) U(10) U(18) U(20) U(28) U(30) U(38) U(50) U(58) U(60) U(68) U(70) U(78) U(80) U(88) U(90) U(98)
    void* Alloc(u64 s, s32 al, u32 a, u32 b, u32 c) override { return reinterpret_cast<void*>(hook(7, at(this), alloc(s, al, a, b, c))); }
    void Free(u64 a) override { hook(9, at(this), value(a)); }
    bool Contains(u64) override { return false; }
};
struct Device : tera::StreamFileDevice {
    U(00) U(08)
    u32 Read(tera::StreamFile* out, const tera::StreamFileRequest& r) override;
} g_default;
u32 Device::Read(tera::StreamFile* out, const tera::StreamFileRequest& r) {
    return static_cast<u32>(hook(18, this == &g_default ? 1 : at(this), bytes(&r, 0x15) + bytes(r.path, std::strlen(r.path) + 1), out));
}
struct Loader : tera::StreamLoader {
    bool Load(tera::StreamLoad& load, const char* const& path, const u8* file, u64 size) override {
        const Bytes m = hole(bytes(&load, 0x59), 0xc, 4);
        Bytes v = Bytes(m.begin(), m.begin() + 0x38) + Bytes(m.begin() + 0x40, m.end());
        if (load.gpu_memory != nullptr) v = v + hole(bytes(load.gpu_memory, 0x20), 0xc, 4);
        return hook(19, at(this), v + value(at(path)) + value(at(file)) + value(size), &load.cpu_align) & 1;
    }
};
struct FileOwner : tera::StreamFileOwner {
    void Release(tera::StreamFile* file) override { hook(20, at(this), bytes(file, 0x20)); }
};
struct Owner : tera::StreamOwner {
    s32 Notify(const tera::StreamNotice& n, s32 event) override { hook(21, at(this), hole(bytes(&n, 0x48), 12, 4) + value(event)); return 0; }
};
}  // namespace
namespace nn::os {
void LockMutex(MutexType* p) { hook(1, at(p)); }
void UnlockMutex(MutexType* p) { hook(2, at(p)); }
bool IsWriteLockHeldByCurrentThread(const ReaderWriterLockType* p) { return hook(3, at(p)) & 1; }
void AcquireWriteLock(ReaderWriterLockType* p) { hook(12, at(p)); }
void ReleaseWriteLock(ReaderWriterLockType* p) { hook(13, at(p)); }
void AcquireReadLock(ReaderWriterLockType* p) { hook(14, at(p)); }
void ReleaseReadLock(ReaderWriterLockType* p) { hook(15, at(p)); }
}  // namespace nn::os
namespace tera {
bool StreamHeap::Describe(StreamMemory* out, void* m) { return hook(4, at(this), value(at(m)), out) & 1; }
bool StreamHeap::IsLocked(void* m) { return hook(5, at(this), value(at(m))) & 1; }
void StreamHeap::SetLocked(void* m, bool l) { hook(6, at(this), value(at(m)) + value(u32(l))); }
void StreamHeap::SetOwner(void* m, u32 o) { hook(16, at(this), value(at(m)) + value(o)); }
void* StreamHeap::FindFree(u32 align, u64* size, u32 skipped) { hook(17, at(this), value(align) + value(skipped), size); return nullptr; }
StreamFileDevice* StreamFileDevice::GetDefault() { return &g_default; }
}  // namespace tera

int main(int, char** argv) {
    auto map = [](uint64_t a, size_t n) {
        return mmap(reinterpret_cast<void*>(a), n, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0) == reinterpret_cast<void*>(a);
    };
    if (!map(kD, kRSize)) return 2;
    auto* mem = reinterpret_cast<uint8_t*>(kD);
    static Device device;
    static Loader loader;
    static Owner owner;
    static FileOwner fileOwner;
    static Heap heap;
    static FrameHeap frame;
    struct Object { uint32_t offset; const void* with; };
    std::vector<Object> objects = {{0xb800, &loader}, {0xb820, &device}, {0xb840, &fileOwner}, {0xb860, &owner}};
    for (uint32_t g = 0; g < 3; g++) {
        objects.push_back({0xe000 + 0x4000 * g, &frame});
        objects.push_back({0x10000 + 0x4000 * g, &heap});
        objects.push_back({0x10020 + 0x4000 * g, &heap});
    }
    tera::System::s_pInstance = reinterpret_cast<tera::System*>(mem + 0xc000);
    FILE* f = std::fopen(argv[1], "rb");
    auto rd = [&](void* p, size_t n) { if (n && std::fread(p, n, 1, f) != 1) std::exit(2); };
    uint32_t n, bad = 0;
    rd(&n, 4);
    Bytes after(kRSize);
    for (uint32_t i = 0; i < n; i++) {
        uint32_t kind, args[5], nl;
        uint64_t want[6], got[6] = {};
        rd(mem, kRSize), rd(&kind, 4), rd(args, 20), rd(want, 0x30), rd(&nl, 4);
        g_log.resize(nl);
        for (Entry& e : g_log) {
            uint32_t dn;
            rd(&e.id, 4), rd(&e.a, 8), rd(&e.r, 8);
            for (Bytes* b : {&e.data, &e.out}) rd(&dn, 4), b->resize(dn), rd(b->data(), dn);
        }
        std::vector<uint64_t> saved;
        for (const Object& o : objects) {
            uint64_t v;
            std::memcpy(&v, mem + o.offset, 8), saved.push_back(v);
            std::memcpy(mem + o.offset, o.with, 8);
        }
        auto& man = *reinterpret_cast<tera::StreamManager*>(mem);
        g_at = 0, g_bad = false;
        if (kind == 0) got[0] = man.LoadTexture(*reinterpret_cast<tera::StreamJobInfo*>(mem + 0x8000));
        if (kind == 1) man.GetLargestFree(&got[0], &got[1]);
        if (kind == 2) {
            const tera::StreamAllocation a = man.Allocate(args[0], args[1], static_cast<s32>(args[2]), args[3], static_cast<s32>(args[4]));
            std::memcpy(got, &a, 0x30);
        }
        bool ok = !g_bad && g_at == nl && std::memcmp(got, want, 0x30) == 0;
        if (!ok && bad < 8) std::printf("case %u kind %u: result %llx engine %llx, calls %zu of %u\n", i, kind, (unsigned long long)got[0], (unsigned long long)want[0], g_at, nl);
        for (size_t k = 0; k < objects.size(); k++) std::memcpy(mem + objects[k].offset, &saved[k], 8);
        rd(after.data(), kRSize);
        for (uint32_t o = 0; o < kRSize && ok; o++) {
            if (mem[o] == after[o]) continue;
            if (bad < 8) std::printf("case %u kind %u: region +%#x: libs %02x engine %02x\n", i, kind, o, mem[o], after[o]);
            ok = false;
        }
        bad += !ok;
    }
    std::printf("%u cases, %u differ\n", n, bad);
    return bad != 0;
}
