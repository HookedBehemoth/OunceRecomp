// agl::ViewFrustumCluster::Create (libs/src/agl/agl_ViewFrustumClusterCreate.cpp, agl_UniformBlock.cpp) on the arenas of
// emu.py, in place, with the same bump heap: the calls in order and every byte of the arena. The blocks have libs' virtual
// tables while it runs. Without a heap argument the engine asks for the current heap at each allocation; here the heap's
// new does, so a null heap is logged as the current one.
// Build and run: LIBS=1 hr/port/tests/run.sh cluster_create [seed]
#include <sys/mman.h>

#include <array>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "agl/agl_ViewFrustumCluster.h"
#include "sead/sead_Delegate1.h"
#include "sead/sead_Heap.h"

namespace {
using Entry = std::array<uint64_t, 5>;
std::vector<Entry> got, want;
FILE* fin;
void rd(void* p, size_t n) { if (n && std::fread(p, n, 1, fin) != 1) { std::puts("short read"); std::exit(2); } }
template <class T> T get() { T v; rd(&v, sizeof v); return v; }
uint64_t A(const void* p) { return reinterpret_cast<uint64_t>(p); }
constexpr uint64_t kObject = 0x10000000, kSetup = kObject + 0x640, kNext = kObject + 0x700, kPool = 0x10100000, kHeap = 0x30000100, kCurrent = 0x30000110;
uint64_t g_next, g_free;
uint32_t g_fail, g_flags, g_hasPool, g_copy;
void* bump(size_t size) {
    void* p = reinterpret_cast<void*>(g_next);
    g_next = (g_next + size + 15) & ~15ull;
    return p;
}
void* allocate(size_t size, const sead::Heap* pHeap, s32 alignment) {
    got.push_back({1, pHeap ? A(pHeap) : kCurrent, size, static_cast<uint64_t>(alignment)});
    return size == g_fail ? nullptr : bump(size);
}
}  // namespace

void* operator new(std::size_t size, sead::Heap* pHeap, s32 alignment) { return allocate(size, pHeap, alignment); }
void* operator new[](std::size_t size, sead::Heap* pHeap, s32 alignment, const std::nothrow_t&) noexcept { return allocate(size, pHeap, alignment); }
s64 sead::GetFreeSize(const Heap& heap) { got.push_back({2, A(&heap)}); return static_cast<s64>(g_free - g_next); }
sead::Heap* sead::GetCurrentHeap() { return reinterpret_cast<Heap*>(kCurrent); }
void agl::UniformBlock::AllocateMemory(sead::Heap* pHeap, s32 copies, s32 elements) {
    got.push_back({3, A(this), A(pHeap), static_cast<uint64_t>(copies), static_cast<uint64_t>(elements)});
    SetCpuAddress(bump(GetSize()));
    SetMemoryPoolOffset(0x5000);
    SetMemoryPool(g_hasPool ? reinterpret_cast<agl::detail::MemoryPool*>(kPool) : nullptr);
    SetElementCount(static_cast<u16>(elements));
    SetCopies(static_cast<u8>(g_copy << 4 | static_cast<uint32_t>(copies)));
}
void agl::detail::FlushMappedRange(MemoryPool* p, s64 offset, s64 size) {
    got.push_back({5, A(p), static_cast<uint64_t>(offset), static_cast<uint64_t>(size)});
}
void agl::ViewFrustumCluster::UpdateHeader(bool anyLights) { got.push_back({4, A(this), anyLights}); }

int main(int argc, char** argv) {
    if (argc < 2 || !(fin = std::fopen(argv[1], "rb"))) return 2;
    const auto n = get<uint32_t>();
    const auto base = get<uint64_t>();
    const auto size = get<uint32_t>();
    void* mem = reinterpret_cast<void*>(base);
    const int flags = MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE;
    if (mmap(mem, size, PROT_READ | PROT_WRITE, flags, -1, 0) != mem) return 2;
    if (mmap(reinterpret_cast<void*>(kPool), 0x1000, PROT_READ | PROT_WRITE, flags, -1, 0) != reinterpret_cast<void*>(kPool)) return 2;
    std::vector<uint32_t> after(size / 4);
    const agl::UniformBlock uniform;
    const agl::ShaderStorageBlock storage;
    uint64_t uniformTable, storageTable, uniformEngine, storageEngine;
    std::memcpy(&uniformTable, static_cast<const void*>(&uniform), 8);
    std::memcpy(&storageTable, static_cast<const void*>(&storage), 8);
    uint32_t bad = 0;
    for (uint32_t c = 0; c < n; c++) {
        const bool hasHeap = get<uint32_t>() != 0;
        g_fail = get<uint32_t>(), g_flags = get<uint32_t>(), g_hasPool = get<uint32_t>(), g_copy = get<uint32_t>();
        g_free = get<uint64_t>();
        rd(mem, size);
        want.resize(get<uint32_t>());
        rd(want.data(), want.size() * sizeof(Entry));
        rd(after.data(), size);
        got.clear();
        g_next = kNext;
        auto& pool = *new (reinterpret_cast<void*>(kPool)) agl::detail::MemoryPool;
        pool.InitializeMapped(nullptr, g_flags);
        auto word = [](uint64_t o) -> uint64_t& { return *reinterpret_cast<uint64_t*>(kObject + o); };
        uniformEngine = word(0x430), storageEngine = word(0x4b8);
        word(0x430) = uniformTable, word(0x4b8) = word(0x548) = storageTable;
        reinterpret_cast<agl::ViewFrustumCluster*>(kObject)->Create(*reinterpret_cast<const agl::ViewFrustumClusterSetup*>(kSetup), hasHeap ? reinterpret_cast<sead::Heap*>(kHeap) : nullptr);
        word(0x430) = uniformEngine, word(0x4b8) = word(0x548) = storageEngine;
        // the engine leaves a layout's last four bytes and a member's last byte as they were
        for (uint64_t o : {0x440, 0x4c8, 0x558}) {
            const uint64_t padding = word(o) + 0xc;
            *reinterpret_cast<uint32_t*>(padding) = after[(padding - kObject) / 4];
            const auto* pLayout = reinterpret_cast<const agl::UniformBlockLayout*>(word(o));
            for (uint32_t i = 0; i < pLayout->memberCapacity; i++) {
                const uint64_t last = A(&pLayout->pMembers[i]) + 0xb;
                *reinterpret_cast<uint8_t*>(last) = reinterpret_cast<const uint8_t*>(after.data())[last - kObject];
            }
        }
        const bool calls = got != want;
        if (!calls && !std::memcmp(mem, after.data(), size)) continue;
        if (bad++ < 5) {
            std::printf("case %u%s %zu %zu\n", c, calls ? " calls" : "", got.size(), want.size());
            for (size_t i = 0; i < got.size() && i < want.size(); i++)
                if (got[i] != want[i]) {
                    for (auto* e : {&got[i], &want[i]}) std::printf("  %zu: %lu %lx %lx %lx %lx\n", i, (*e)[0], (*e)[1], (*e)[2], (*e)[3], (*e)[4]);
                    break;
                }
            const auto* p = static_cast<const uint32_t*>(mem);
            for (uint32_t i = 0, k = 0; i < size / 4 && k < 6; i++)
                if (p[i] != after[i]) k++, std::printf("  +%05x libs %08x engine %08x\n", 4 * i, p[i], after[i]);
        }
    }
    std::printf("%u cases, %u differ\n", n, bad);
    return bad != 0;
}
