// Runs tera::StreamManager's jobs (libs/src/tera/tera_StreamJobs.cpp, tera_StreamQueue.cpp, tera_Stream.cpp's Load) on
// emu.py's steps, in place at the emulator's address: results, every call with its bytes, and the region after.
// Build and run: LIBS=1 hr/port/tests/run.sh terrain_stream_jobs [seed]
#include <sys/mman.h>

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "tera/tera_System.h"

namespace {
constexpr uint64_t kD = 0x10000000, kRSize = 0x16000;
struct Entry { uint32_t id; uint64_t a, r; std::vector<uint8_t> data; };
std::vector<Entry> g_log;
size_t g_at;
bool g_bad;
using Bytes = std::vector<uint8_t>;
uint64_t at(const void* p) { return reinterpret_cast<uint64_t>(p); }
uint64_t hook(uint32_t id, uint64_t a, const Bytes& data = {}) {
    if (g_bad) return 0;
    if (g_at >= g_log.size()) { g_bad = true; return 0; }
    const Entry& e = g_log[g_at++];
    if (e.id != id || e.a != a || e.data != data) {
        g_bad = true;
        std::printf("  call %zu: %u, engine %u, argument %llx, engine %llx%s\n", g_at, id, e.id, (unsigned long long)a, (unsigned long long)e.a, e.data != data ? ", data" : "");
        for (size_t i = 0; i < data.size() && i < e.data.size(); i++) if (data[i] != e.data[i]) { std::printf("  +%#zx %02x engine %02x\n", i, data[i], e.data[i]); break; }
    }
    return e.r;
}
Bytes bytes(const void* p, size_t n, std::initializer_list<std::pair<size_t, size_t>> holes = {}) {
    Bytes v(static_cast<const uint8_t*>(p), static_cast<const uint8_t*>(p) + n);
    for (auto [o, s] : holes) std::memset(v.data() + o, 0, s);
    return v;
}
template <class T> Bytes value(T v) { return bytes(&v, sizeof v); }
Bytes operator+(Bytes a, const Bytes& b) { a.insert(a.end(), b.begin(), b.end()); return a; }
Bytes notice(const tera::StreamNotice& n) {
    Bytes v = bytes(&n, 0x48, {{12, 4}});
    if (at(n.texture) < kD || at(n.texture) >= kD + kRSize) std::memset(v.data() + 16, 0, 8);
    return v;
}
struct Listener : tera::StreamListener {
    bool Notify(const tera::StreamNotice& n) override { return hook(7, at(this), notice(n)) & 1; }
};
struct Owner : tera::StreamOwner {
    s32 Notify(const tera::StreamNotice& n, s32 event) override { return static_cast<s32>(hook(8, at(this), notice(n) + value(event))); }
};
struct JobSignal : tera::StreamJobSignal {
    void unk_00() override {} void unk_08() override {}
    void Signal(u32 a, u32 b) override { hook(11, at(this), value(a) + value(b)); }
};
#define U(n) void unk_##n() override {}
struct FrameHeap : tera::StreamFrameHeap {
    U(00) U(08) U(10) U(18) U(20) U(28) U(30)
    void* Alloc(u64, s32, u32, u32, u32) override { return nullptr; }
    void Free(u64 a) override { hook(10, at(this), value(a)); }
};
struct Heap : tera::StreamHeap {
    U(00) U(08) U(10) U(18) U(20) U(28) U(30) U(38) U(50) U(58) U(60) U(68) U(70) U(78) U(80) U(88) U(90) U(98)
    void* Alloc(u64, s32, u32, u32, u32) override { return nullptr; }
    void Free(u64 a) override { hook(9, at(this), value(a)); }
    bool Contains(u64) override { return false; }
};
}  // namespace
namespace nn::os {
void LockMutex(MutexType* p) { hook(1, at(p)); }
void UnlockMutex(MutexType* p) { hook(2, at(p)); }
void AcquireWriteLock(ReaderWriterLockType* p) { hook(12, at(p)); }
void ReleaseWriteLock(ReaderWriterLockType* p) { hook(13, at(p)); }
}  // namespace nn::os
namespace tera {
u32 StreamManager::LoadTexture(StreamJobInfo& info) {
    if (!g_bad && g_at < g_log.size() && g_log[g_at].data.size() == 0xc0) {   // (what the engine's load sets)
        const uint8_t* want = g_log[g_at].data.data();
        u16 flags;
        std::memcpy(&flags, want, 2), std::memcpy(&info.texture, want + 0x48, 8);
        info.flags |= flags & 0xc0;
    }
    return static_cast<u32>(hook(3, 0, bytes(&info, 0xc0, {{2, 2}, {0xac, 4}, {0xb1, 15}})));
}
bool StreamHeap::IsLocked(void* m) { return hook(5, at(this), value(at(m))) & 1; }
void StreamHeap::SetLocked(void* m, bool l) { hook(6, at(this), value(at(m)) + value(u32(l))); }
}  // namespace tera

int main(int, char** argv) {
    auto map = [](uint64_t a, size_t n) {
        return mmap(reinterpret_cast<void*>(a), n, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0) == reinterpret_cast<void*>(a);
    };
    if (!map(kD, kRSize)) return 2;
    auto* mem = reinterpret_cast<uint8_t*>(kD);
    static Listener listener;
    static Owner owner;
    static JobSignal signal;
    static FrameHeap frame;
    static Heap heap;
    tera::System::s_pInstance = reinterpret_cast<tera::System*>(mem + 0x12100);
    FILE* f = std::fopen(argv[1], "rb");
    auto rd = [&](void* p, size_t n) { if (n && std::fread(p, n, 1, f) != 1) std::exit(2); };
    uint32_t n, bad = 0, total = 0;
    rd(&n, 4);
    Bytes after(kRSize);
    for (uint32_t i = 0; i < n; i++) {
        uint32_t steps;
        rd(mem, kRSize), rd(&steps, 4);
        uint64_t saved[13];
        auto object = [&](int k) { return mem + 0x11f00 + (k < 10 ? 0x10 * k : 0xa0 + 0x40 * (k - 10)); };
        for (int k = 0; k < 13; k++) {
            std::memcpy(&saved[k], object(k), 8);
            std::memcpy(object(k), k < 8 ? static_cast<void*>(&listener) : k == 8 ? static_cast<void*>(&owner) : k == 9 ? static_cast<void*>(&signal) : k == 10 ? static_cast<void*>(&frame) : static_cast<void*>(&heap), 8);
        }
        auto& man = *reinterpret_cast<tera::StreamManager*>(mem);
        bool ok = true;
        for (uint32_t s = 0; s < steps; s++, total++) {
            uint32_t kind, size, nl;
            uint64_t args[3], x0, x1, where, r0 = 0, r1 = 0;
            rd(&kind, 4), rd(args, 24), rd(&x0, 8), rd(&x1, 8), rd(&size, 4), rd(&where, 8);
            Bytes blob(size);
            rd(blob.data(), size);
            if (ok) std::memcpy(reinterpret_cast<void*>(where), blob.data(), size);
            rd(&nl, 4);
            g_log.resize(nl);
            for (Entry& e : g_log) {
                uint32_t dn;
                rd(&e.id, 4), rd(&e.a, 8), rd(&e.r, 8), rd(&dn, 4);
                e.data.resize(dn);
                rd(e.data.data(), dn);
            }
            if (!ok) continue;
            g_at = 0, g_bad = false;
            tera::StreamPost post{};
            if (kind == 0) post = man.Cancel(*reinterpret_cast<tera::StreamDrop*>(args[0]));
            if (kind == 1) post = man.Post(*reinterpret_cast<tera::StreamRequest*>(args[0]), args[1] & 1);
            if (kind < 2) r0 = static_cast<uint32_t>(post.result), r1 = at(post.job);
            if (kind == 2) man.Drop(*reinterpret_cast<tera::StreamDrop*>(args[0]));
            if (kind == 6) man.RetireTexture(reinterpret_cast<tera::StreamTexture*>(args[0]), args[1]);
            if (kind == 3) man.DestroyTexture(reinterpret_cast<tera::StreamTexture*>(args[0]));
            if (kind == 4) r0 = man.Load(*reinterpret_cast<tera::Scene*>(mem + 0x8000), *reinterpret_cast<tera::Node*>(mem + 0xb800), mem[0xc040], args[0], args[1] & 1);
            ok = !g_bad && g_at == nl && r0 == x0 && r1 == x1;
            if (!ok && bad < 8) std::printf("case %u step %u kind %u: result %llx %llx engine %llx %llx, calls %zu of %u\n", i, s, kind, (unsigned long long)r0, (unsigned long long)r1, (unsigned long long)x0, (unsigned long long)x1, g_at, nl);
        }
        rd(after.data(), kRSize);
        for (int k = 0; k < 13; k++) std::memcpy(object(k), &saved[k], 8);
        // (the queue's slots past its count hold old jobs)
        for (uint8_t* r : {mem, after.data()}) {
            int32_t count;
            std::memcpy(&count, r + 0x3144, 4);
            std::memset(r + 0x11c00 + 8 * count, 0, 8 * (16 - count));
        }
        for (uint32_t o = 0; o < kRSize && ok; o++) {
            if (mem[o] == after[o]) continue;
            if (bad < 8) std::printf("case %u: region +%#x: libs %02x engine %02x\n", i, o, mem[o], after[o]);
            ok = false;
        }
        bad += !ok;
    }
    std::printf("%u cases (%u steps), %u differ\n", n, total, bad);
    return bad != 0;
}
