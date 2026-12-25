// The memory pools and buffers (libs/src/vk/vk_MemoryPool.cpp, vk_Buffer.cpp, vk_UploadGuard.cpp, vk_address_map.cpp) over a stand-in for the Vulkan
// memory behind them (vk_memory.cpp): what the CPU can reach while a pool lives, and what is copied when. Linux: the writes
// that must fault are made in a process of their own.
#include <sys/mman.h>

#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "ounce/ounce_Settings.h"
#include "rx_nvn.h"
#include "test_harness.h"
#include "test_process.h"
#include "vk_Buffer.h"
#include "vk_MemoryPool.h"
#include "vk_address_map.h"
#include "vk_pool_memory.h"

using nn::gfx::NvnMemoryPoolFlags;
using nn::gfx::PoolRole;
using nn::test::EndsProcess;
using vk::PoolClass;

extern "C" void hos_fatal(struct GuestContext*, const char* fmt, ...) {
    std::va_list args;
    va_start(args, fmt);
    std::vfprintf(stderr, fmt, args);
    va_end(args);
    std::abort();
}
int setting_bool(setting_id) { return 0; }

namespace {

constexpr u64 kSize = 0x4000;

struct Range {
    u64 gpu, size;
};
std::vector<Range> s_Uploads, s_Invalidations;
s32 s_Live = 0;
u8* s_pMapping = nullptr;   // the one mapped pool's
u8* s_pMappedStorage = nullptr;
void (*s_pWhileMade)() = nullptr;   // called once the renderer has a new pool
u64 s_WhileMadeAddress = 0;

u8* AllocatePages(u64 size) {
    void* p = mmap(nullptr, size, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (p == MAP_FAILED) std::abort();
    return static_cast<u8*>(p);
}

}  // namespace

namespace hsd {

uint8_t* memory_pool_create(uint64_t, uint8_t* storage, uint64_t size, NvnMemoryPoolFlags flags, const nn::gfx::PoolMaker& maker, PoolClass& cls) {
    ++s_Live;
    cls = vk::ClassifyPool(flags, maker.role).poolClass;
    if (s_pWhileMade != nullptr) s_pWhileMade();
    if (cls == PoolClass::Vram) return nullptr;
    if (!vk::IsOneCopy(cls)) return storage;
    s_pMapping = AllocatePages(size);
    s_pMappedStorage = storage;
    std::memcpy(s_pMapping, storage, size);
    return s_pMapping;
}
void memory_pool_destroy(uint64_t, uint64_t size) {
    --s_Live;
    if (s_pMapping == nullptr) return;
    std::memcpy(s_pMappedStorage, s_pMapping, size);
    munmap(s_pMapping, size);
    s_pMapping = nullptr;
}
void memory_upload(uint64_t gpu, uint64_t size) { s_Uploads.push_back({gpu, size}); }
void memory_invalidate(uint64_t gpu, uint64_t size) { s_Invalidations.push_back({gpu, size}); }

}  // namespace hsd

namespace {

constexpr NvnMemoryPoolFlags kCached = NvnMemoryPoolFlags::CpuCached | NvnMemoryPoolFlags::GpuCached;

/// The flags and roles of the game's pools (nvn.log_pools), and combinations that no rule covers
struct ClassRow {
    u32 flags;
    PoolRole role;
    PoolClass poolClass;
};
constexpr ClassRow kClasses[] = {
    {0x22, PoolRole::Heap, PoolClass::Mapped},   // uniform blocks, vertex streams, reports
    {0x24, PoolRole::Heap, PoolClass::HostCached},   // object blocks: culling lists, GPU results
    {0x12, PoolRole::Heap, PoolClass::HostCached},   // display lists, CPU-uncached shared memory
    {0xa1, PoolRole::Heap, PoolClass::Vram},   // CPU_NO_ACCESS, compressible
    {0x18c, PoolRole::Heap, PoolClass::HostOnly},   // the render-target allocator's physical pool
    {0x64, PoolRole::Heap, PoolClass::Invalid},   // shader code is no heap memory
    {0xa2, PoolRole::Dynamic, PoolClass::Mapped},   // agl's pool allocators (FontWork)
    {0x22, PoolRole::Dynamic, PoolClass::Mapped},
    {0x24, PoolRole::GpuInput, PoolClass::Uploaded},   // in-place BFRES vertex and index data
    {0x22, PoolRole::GpuInput, PoolClass::Uploaded},
    {0xa2, PoolRole::GpuInput, PoolClass::Uploaded},
    {0x64, PoolRole::Shared, PoolClass::HostCached},   // NDSR's weights beside its programs
    {0x21, PoolRole::GpuInput, PoolClass::Vram},
    {0x22, PoolRole::Shared, PoolClass::HostCached},   // Vfx3's resource pool
    {0x24, PoolRole::Shared, PoolClass::HostCached},
    {0xa4, PoolRole::Shared, PoolClass::HostCached},
    {0x0a, PoolRole::Shared, PoolClass::HostOnly},
    {0x21, PoolRole::Shared, PoolClass::Vram},   // sead's shader scratch
    {0x24, PoolRole::Images, PoolClass::HostOnly},   // the texture heap
    {0x21, PoolRole::Images, PoolClass::HostOnly},   // display buffers, in-place textures
    {0x18c, PoolRole::Images, PoolClass::HostOnly},
    {0x12, PoolRole::Host, PoolClass::HostOnly},   // events, command memory
    {0x62, PoolRole::Host, PoolClass::HostOnly},   // shader archives
    {0x22, PoolRole::Host, PoolClass::HostOnly},   // descriptor pools
    {0x24, PoolRole::None, PoolClass::Invalid},   // no role: the maker needs one
    {0x218, PoolRole::Images, PoolClass::Invalid},   // virtual: no memory
    {0x18c, PoolRole::Shared, PoolClass::Invalid},   // physical outside the heap and images
    {0x26, PoolRole::Heap, PoolClass::Invalid},   // two CPU access flags
    {0x20, PoolRole::Heap, PoolClass::Invalid},   // no CPU access flag
    {0x4, PoolRole::Heap, PoolClass::Invalid},   // no GPU access flag
    {0x424, PoolRole::Heap, PoolClass::Invalid},   // an unknown bit
};

/// The rules written out apart, for every word of flags under every role
PoolClass ModelClass(u32 f, PoolRole role) {
    const u32 cpu = f & 7, gpu = f & 0x38;
    if ((f & ~0x3ffu) != 0 || (f & 0x200) != 0) return PoolClass::Invalid;
    if ((cpu != 1 && cpu != 2 && cpu != 4) || (gpu != 8 && gpu != 0x10 && gpu != 0x20)) return PoolClass::Invalid;
    const bool isHeap = role == PoolRole::Heap || role == PoolRole::Dynamic;
    if (role == PoolRole::Host || role == PoolRole::Images) return PoolClass::HostOnly;
    if (!isHeap && role != PoolRole::GpuInput && role != PoolRole::Shared) return PoolClass::Invalid;
    if ((f & 0x100) != 0) return isHeap ? PoolClass::HostOnly : PoolClass::Invalid;
    if (isHeap && (f & 0x40) != 0) return PoolClass::Invalid;
    if (gpu == 8) return PoolClass::HostOnly;
    if (cpu == 1) return PoolClass::Vram;
    if (isHeap) return cpu == 4 || gpu == 0x10 ? PoolClass::HostCached : PoolClass::Mapped;
    return role == PoolRole::Shared ? PoolClass::HostCached : PoolClass::Uploaded;
}

void TestClasses() {
    const auto check = [](u32 flags, PoolRole role, PoolClass wanted) {
        const vk::PoolClassification got = vk::ClassifyPool(static_cast<NvnMemoryPoolFlags>(flags), role);
        if (got.poolClass != wanted) std::fprintf(stderr, "flags %#x role %s: %s, not %s\n", flags, vk::GetPoolRoleName(role), vk::GetPoolClassName(got.poolClass), vk::GetPoolClassName(wanted));
        NN_TEST_CHECK(got.poolClass == wanted && (got.pWhyInvalid != nullptr) == (wanted == PoolClass::Invalid));
    };
    for (const ClassRow& row : kClasses) check(row.flags, row.role, row.poolClass);
    for (u32 flags = 0; flags < 2048; ++flags) {
        for (s32 role = 0; role <= static_cast<s32>(PoolRole::Dynamic) + 1; ++role) {
            check(flags, static_cast<PoolRole>(role), ModelClass(flags, static_cast<PoolRole>(role)));
        }
    }
    NN_TEST_CHECK(vk::IsOneCopy(PoolClass::Mapped) && vk::IsOneCopy(PoolClass::HostCached) && !vk::IsOneCopy(PoolClass::Uploaded) && !vk::IsOneCopy(PoolClass::Vram));
}

/// A one-copy pool: its bytes are the mapping's while it lives, for the CPU and by GPU address; the storage is out of reach,
/// and has them again after the end
void TestOneCopy() {
    u8* const pStorage = AllocatePages(kSize);
    pStorage[5] = 7;
    vk::MemoryPool pool;
    std::memset(&pool, 0xcc, sizeof pool);   // (the game's heap)
    pool.Initialize(pStorage, kSize, kCached, {PoolRole::Heap, "test"});
    u8* const pCpu = pool.GetCpuAddress();
    NN_TEST_CHECK(pool.IsInitialized() && !pool.IsVirtual() && pool.GetSize() == kSize && pool.GetFlags() == kCached);
    NN_TEST_CHECK(pCpu != nullptr && pCpu != pStorage && pCpu[5] == 7);
    NN_TEST_CHECK(vk::GetCpuPointer(pool.GetGpuAddress() + 5) == pCpu + 5 && vk::GetGpuAddress(reinterpret_cast<u64>(pCpu)) == pool.GetGpuAddress());
    NN_TEST_CHECK(EndsProcess([&] { static_cast<void>(*static_cast<volatile u8*>(pStorage)); }));
    pCpu[6] = 9;
    pool.Flush(0, 0x100);
    NN_TEST_CHECK(s_Uploads.empty());
    pool.Invalidate(0x10, 0x20);
    NN_TEST_CHECK(s_Invalidations.size() == 1 && s_Invalidations[0].gpu == pool.GetGpuAddress() + 0x10 && s_Invalidations[0].size == 0x20);
    const u64 gpu = pool.GetGpuAddress();
    pool.Finalize();
    NN_TEST_CHECK(pool.GetGpuAddress() == 0 && pool.GetCpuAddress() == nullptr && pool.GetFlags() == NvnMemoryPoolFlags::None);
    NN_TEST_CHECK(!pool.IsInitialized() && s_Live == 0 && pStorage[5] == 7 && pStorage[6] == 9 && vk::GetCpuPointer(gpu) == nullptr);
    pool.Finalize();   // (a second end does nothing)
    NN_TEST_CHECK(s_Live == 0);
}

/// An uploaded pool: the CPU reads its storage and cannot write it but by a file read, whose range is uploaded, as a flushed one
void TestUploaded() {
    s_Uploads.clear();
    u8* const pStorage = AllocatePages(2 * kSize);
    vk::MemoryPool pools[2];
    for (u32 i = 0; i < 2; ++i) pools[i].Initialize(pStorage + i * kSize, kSize, kCached, {PoolRole::GpuInput, "test"});
    NN_TEST_CHECK(pools[0].GetCpuAddress() == pStorage && pStorage[1] == 0);
    NN_TEST_CHECK(EndsProcess([&] { pStorage[1] = 1; }));

    // (a read across the end of the first into the second, and one inside the first meanwhile)
    const u64 address = reinterpret_cast<u64>(pStorage);
    vk::BeginFileRead(address + kSize - 0x10, 0x30);
    vk::BeginFileRead(address, 0x100);
    pStorage[kSize - 1] = pStorage[kSize] = 3;
    vk::EndFileRead(address + kSize - 0x10, 0x30);
    NN_TEST_CHECK(s_Uploads.size() == 2 && s_Uploads[0].gpu == pools[0].GetGpuAddress() + kSize - 0x10 && s_Uploads[0].size == 0x10 &&
                  s_Uploads[1].gpu == pools[1].GetGpuAddress() && s_Uploads[1].size == 0x20);
    NN_TEST_CHECK(!EndsProcess([&] { pStorage[1] = 1; }) && EndsProcess([&] { pStorage[kSize] = 1; }));
    vk::EndFileRead(address, 0x100);
    NN_TEST_CHECK(EndsProcess([&] { pStorage[1] = 1; }));

    s_Uploads.clear();
    pools[1].Flush(0x40, 0x80);
    pools[1].Flush(-1, 0x80);
    NN_TEST_CHECK(s_Uploads.size() == 1 && s_Uploads[0].gpu == pools[1].GetGpuAddress() + 0x40 && s_Uploads[0].size == 0x80);

    pools[0].Finalize();
    pStorage[1] = 1;
    NN_TEST_CHECK(EndsProcess([&] { pStorage[kSize] = 1; }));   // (the second still lives)
    // (an entry of the guard is used again)
    pools[0].Initialize(pStorage, kSize, kCached, {PoolRole::GpuInput, "test"});
    NN_TEST_CHECK(EndsProcess([&] { pStorage[1] = 1; }));
    for (vk::MemoryPool& pool : pools) pool.Finalize();
    pStorage[1] = pStorage[kSize] = 1;
    NN_TEST_CHECK(s_Live == 0);
}

/// A file read under way while pools end and are made over its range, and pools that lie in one another
void TestFileReadsAndNestedPools() {
    s_Uploads.clear();
    u8* const pStorage = AllocatePages(2 * kSize);
    const u64 address = reinterpret_cast<u64>(pStorage);
    vk::MemoryPool pool;
    // (made during the read: the pages read into stay writable until its end, the others do not, and the pool has the bytes)
    vk::BeginFileRead(address, 0x800);
    pool.Initialize(pStorage, kSize, kCached, {PoolRole::GpuInput, "test"});
    pStorage[1] = 1;
    NN_TEST_CHECK(EndsProcess([&] { pStorage[0x1000] = 1; }));
    vk::EndFileRead(address, 0x800);
    NN_TEST_CHECK(EndsProcess([&] { pStorage[1] = 1; }));
    NN_TEST_CHECK(s_Uploads.size() == 1 && s_Uploads[0].gpu == pool.GetGpuAddress() && s_Uploads[0].size == 0x800);

    // (a read begun over the first pool ends over its successor, into which another read goes on)
    vk::BeginFileRead(address, 0x800);
    pool.Finalize();
    pool.Initialize(pStorage, kSize, kCached, {PoolRole::GpuInput, "test"});
    vk::BeginFileRead(address + 0x100, 0x100);
    vk::EndFileRead(address, 0x800);
    NN_TEST_CHECK(!EndsProcess([&] { pStorage[1] = 1; }));
    vk::EndFileRead(address + 0x100, 0x100);
    NN_TEST_CHECK(EndsProcess([&] { pStorage[1] = 1; }));
    NN_TEST_CHECK(EndsProcess([&] { vk::EndFileRead(address, 0x800); }));   // (none is under way)

    // (one inside another: its end leaves the outer one's pages read-only, and a read into both goes to both)
    vk::MemoryPool inner;
    inner.Initialize(pStorage + 0x1000, 0x1000, kCached, {PoolRole::GpuInput, "test"});
    s_Uploads.clear();
    vk::BeginFileRead(address + 0x1000, 0x10);
    pStorage[0x1000] = 1;
    vk::EndFileRead(address + 0x1000, 0x10);
    NN_TEST_CHECK(s_Uploads.size() == 2);
    inner.Finalize();
    NN_TEST_CHECK(EndsProcess([&] { pStorage[0x1000] = 1; }));

    // (a one-copy pool inside: its bytes are the outer one's at its end, whose pages are read-only again)
    inner.Initialize(pStorage + 0x1000, 0x1000, kCached, {PoolRole::Heap, "test"});
    inner.GetCpuAddress()[4] = 8;
    s_Uploads.clear();
    inner.Finalize();
    NN_TEST_CHECK(pStorage[0x1004] == 8 && EndsProcess([&] { pStorage[0x1000] = 1; }));
    NN_TEST_CHECK(s_Uploads.size() == 1 && s_Uploads[0].gpu == pool.GetGpuAddress() + 0x1000 && s_Uploads[0].size == 0x1000);
    pool.Finalize();
    pStorage[0x1000] = 1;
    NN_TEST_CHECK(s_Live == 0);

    // (a read that ends while the renderer takes the pool: its bytes are named to it)
    s_Uploads.clear();
    vk::BeginFileRead(address, 0x800);
    s_pWhileMade = [] { vk::EndFileRead(s_WhileMadeAddress, 0x800); };
    s_WhileMadeAddress = address;
    pool.Initialize(pStorage, kSize, kCached, {PoolRole::GpuInput, "test"});
    s_pWhileMade = nullptr;
    NN_TEST_CHECK(s_Uploads.size() == 1 && s_Uploads[0].gpu == pool.GetGpuAddress() && s_Uploads[0].size == 0x800);
    pool.Finalize();

    // (a one-copy pool over a range that a file is read into: the bytes would go to its sealed storage)
    vk::BeginFileRead(address + 0x1000, 0x10);
    NN_TEST_CHECK(EndsProcess([&] { pool.Initialize(pStorage, kSize, kCached, {PoolRole::Heap, "test"}); }));
    NN_TEST_CHECK(!EndsProcess([&] { pool.Initialize(pStorage + 0x2000, 0x1000, kCached, {PoolRole::Heap, "test"}); }));
    vk::EndFileRead(address + 0x1000, 0x10);
}

/// Pools with no memory for the GPU to reach by the CPU's address: the host's own, the GPU's own, a virtual one
void TestOthers() {
    s_Uploads.clear();
    u8* const pStorage = AllocatePages(kSize);
    vk::MemoryPool pool;
    pool.Initialize(pStorage, kSize, kCached, {PoolRole::Host, "test"});
    pStorage[1] = 1;
    pool.Flush(0, 0x100);
    NN_TEST_CHECK(pool.GetCpuAddress() == pStorage && s_Uploads.empty());
    pool.Finalize();
    pool.Initialize(pStorage, kSize, NvnMemoryPoolFlags::CpuNoAccess | NvnMemoryPoolFlags::GpuCached, {PoolRole::Heap, "test"});
    NN_TEST_CHECK(pool.GetCpuAddress() == nullptr);
    pool.Finalize();
    pool.InitializeVirtual(0x100000, NvnMemoryPoolFlags::CpuNoAccess, {PoolRole::Images, "test"});
    NN_TEST_CHECK(pool.IsVirtual() && pool.GetGpuAddress() >= vk::kVirtualBase && pool.GetSize() == 0x100000 && s_Live == 0);
    NN_TEST_CHECK(NN_UTIL_HAS_ANY(pool.GetFlags(), NvnMemoryPoolFlags::Virtual));
    pool.Finalize();
    NN_TEST_CHECK(!pool.IsVirtual() && s_Live == 0);
    NN_TEST_CHECK(EndsProcess([&] { pool.Initialize(pStorage, kSize, kCached, {}); }));   // (no role)
    NN_TEST_CHECK(EndsProcess([&] { pool.Initialize(nullptr, kSize, kCached, {PoolRole::Host, "test"}); }));
    NN_TEST_CHECK(EndsProcess([&] { pool.InitializeVirtual(0x1000, NvnMemoryPoolFlags::None, {PoolRole::Images, "test"}); }));
}

/// A buffer reads and writes its pool's memory at its offset; without a pool it has room for its size, which stays valid
void TestBuffer() {
    s_Uploads.clear(), s_Invalidations.clear();
    vk::MemoryPool pool;
    pool.Initialize(AllocatePages(kSize), kSize, kCached, {PoolRole::Heap, "test"});
    vk::Buffer buffer;
    std::memset(&buffer, 0xcc, sizeof buffer);
    buffer.Initialize(&pool, 0x100, 0x40);
    NN_TEST_CHECK(buffer.GetGpuAddress() == pool.GetGpuAddress() + 0x100 && buffer.GetCpuAddress() == pool.GetCpuAddress() + 0x100 && buffer.GetSize() == 0x40);
    buffer.Invalidate(8, 4);
    buffer.Flush(8, 4);
    NN_TEST_CHECK(s_Uploads.empty() && s_Invalidations.size() == 1 && s_Invalidations[0].gpu == pool.GetGpuAddress() + 0x108);
    buffer.Initialize(&pool, kSize - 0x40, 0x40);
    NN_TEST_CHECK(EndsProcess([&] { buffer.Initialize(&pool, kSize - 0x3f, 0x40); }) && EndsProcess([&] { buffer.Initialize(&pool, -1, 1); }));
    buffer.Finalize();
    NN_TEST_CHECK(buffer.GetGpuAddress() == 0 && buffer.GetSize() == 0);
    pool.Finalize();

    // (one that outlives its pool, also when the object holds another pool since: its use ends the program, its end does not)
    pool.Initialize(AllocatePages(kSize), kSize, kCached, {PoolRole::Heap, "test"});
    buffer.Initialize(&pool, 0x100, 0x40);
    const auto isUnusable = [&] {
        return EndsProcess([&] { static_cast<void>(buffer.GetGpuAddress()); }) && EndsProcess([&] { static_cast<void>(buffer.GetCpuAddress()); }) &&
               EndsProcess([&] { buffer.Flush(0, 4); }) && EndsProcess([&] { buffer.Invalidate(0, 4); });
    };
    NN_TEST_CHECK(!isUnusable());
    pool.Finalize();
    NN_TEST_CHECK(isUnusable());
    pool.Initialize(AllocatePages(kSize), kSize, kCached, {PoolRole::Heap, "test"});
    NN_TEST_CHECK(isUnusable());
    buffer.Finalize();
    pool.Finalize();

    pool.Initialize(AllocatePages(kSize), kSize, kCached, {PoolRole::GpuInput, "test"});
    buffer.Initialize(&pool, 0x100, 0x40);
    buffer.Flush(0x10, 0x20);
    NN_TEST_CHECK(s_Uploads.size() == 1 && s_Uploads[0].gpu == pool.GetGpuAddress() + 0x110 && s_Uploads[0].size == 0x20);
    pool.Finalize();
    pool.Initialize(AllocatePages(kSize), kSize, NvnMemoryPoolFlags::CpuNoAccess | NvnMemoryPoolFlags::GpuCached, {PoolRole::Heap, "test"});
    buffer.Initialize(&pool, 0x100, 0x40);
    NN_TEST_CHECK(buffer.GetCpuAddress() == nullptr && buffer.GetGpuAddress() == pool.GetGpuAddress() + 0x100);
    pool.Finalize();

    NN_TEST_CHECK(EndsProcess([&] { buffer.Initialize(&pool, 0, 0x3d0); }));   // (the pool has ended)
    buffer.Initialize(nullptr, 0, 0x3d0);
    u8* const pSmall = buffer.GetCpuAddress();
    NN_TEST_CHECK(pSmall != nullptr && buffer.GetGpuAddress() == 0 && pSmall[0x3cf] == 0);
    pSmall[0x3cf] = 5;
    buffer.Flush(0, 0x3d0);
    buffer.Invalidate(0, 0x3d0);
    vk::Buffer large;
    large.Initialize(nullptr, 0, 0x20001);
    u8* const pLarge = large.GetCpuAddress();
    std::memset(pLarge, 1, 0x20001);
    NN_TEST_CHECK(pSmall[0x3cf] == 5 && large.GetCpuAddress() == pLarge);
}

/// Refused by who is asked before: nothing is made, ended or copied
void TestRefused() {
    s_Uploads.clear();
    u8* const pStorage = AllocatePages(kSize);
    vk::MemoryPool pool;
    pool.Initialize(pStorage, kSize, kCached, {PoolRole::GpuInput, "test"});
    vk::g_pBeforePoolWork = [](vk::PoolWork) { return false; };
    pool.Flush(0, 0x100);
    pool.Finalize();
    NN_TEST_CHECK(s_Uploads.empty() && pool.IsInitialized() && s_Live == 1);
    vk::g_pBeforePoolWork = nullptr;
    pool.Finalize();
    NN_TEST_CHECK(s_Live == 0);
}

}  // namespace

int main() {
    TestClasses();
    TestOneCopy();
    TestUploaded();
    TestFileReadsAndNestedPools();
    TestOthers();
    TestBuffer();
    TestRefused();
    return nn::test::g_Failures == 0 ? 0 : 1;
}
