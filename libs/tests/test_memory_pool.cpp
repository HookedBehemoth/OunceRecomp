// The memory pools (libs/src/vk/vk_MemoryPool.cpp, vk_UploadGuard.cpp, vk_address_map.cpp) over a stand-in for the Vulkan
// memory behind them (vk_memory.cpp): what the CPU can reach while a pool lives, and what is copied when. Linux: the writes
// that must fault are made in a process of their own.
#include <sys/mman.h>
#include <sys/wait.h>
#include <unistd.h>

#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "nvn_pool_role.h"
#include "ounce/ounce_Settings.h"
#include "rx_nvn.h"
#include "test_harness.h"
#include "vk_MemoryPool.h"
#include "vk_address_map.h"
#include "vk_pool_memory.h"

using nn::gfx::NvnMemoryPoolFlags;
using nn::gfx::PoolRole;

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

u8* AllocatePages(u64 size) {
    void* p = mmap(nullptr, size, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (p == MAP_FAILED) std::abort();
    return static_cast<u8*>(p);
}

/// Whether the access ends a process
template <typename F>
bool EndsProcess(F access) {
    std::fflush(nullptr);
    const pid_t child = fork();
    if (child == 0) {
        std::fclose(stderr);
        access();
        _exit(0);
    }
    int status = 0;
    waitpid(child, &status, 0);
    return !WIFEXITED(status) || WEXITSTATUS(status) != 0;
}

}  // namespace

namespace hsd {

uint8_t* memory_pool_create(uint64_t, uint8_t* storage, uint64_t size, uint32_t flags, int role, const char*, int* cls) {
    ++s_Live;
    *cls = nvn_pool_classify(flags, role, nullptr);
    if (*cls == NVN_POOL_CLASS_VRAM) return nullptr;
    if (!nvn_pool_class_one_copy(*cls)) return storage;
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
    NN_TEST_CHECK(nvn_pool_is_live(nullptr) == 0);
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
    TestOneCopy();
    TestUploaded();
    TestOthers();
    TestRefused();
    return nn::test::g_Failures == 0 ? 0 : 1;
}
