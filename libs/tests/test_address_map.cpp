// The GPU addresses of the game's memory (libs/src/vk/vk_address_map.cpp) against a plain list of ranges.
#include <atomic>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <random>
#include <thread>
#include <vector>

#include "test_harness.h"
#include "vk/vk_address_map.h"

namespace {

/// A pool of size bytes at the next device address, as a driver may give it
uint64_t Add(uint64_t cpu, uint64_t size) {
    static uint64_t s_Next = 0x800000000000;
    const uint64_t gpu = s_Next;
    s_Next += (size + 0xffff) / 0x10000 * 0x10000;
    vk::AddAddresses(gpu, cpu, size);
    return gpu;
}

/// The GPU address of CPU memory in a pool (0: in none)
uint64_t GetGpuAddress(uint64_t cpu) {
    vk::AddressRange range;
    return vk::FindAddressRange(cpu, &range) ? range.gpu + (cpu - range.cpu) : 0;
}

/// Reads and writes that go through a range's memory, across its end, and after another memory took its place
void TestMemory() {
    static uint8_t s_Storage[0x20000], s_Mapping[0x20000];
    const uint64_t gpu = Add(reinterpret_cast<uint64_t>(s_Storage), sizeof(s_Storage));
    const uint32_t value = 0x12345678;
    uint32_t read = 0;
    NN_TEST_CHECK(vk::WriteMemory(gpu + 0x100, &value, 4) && std::memcmp(s_Storage + 0x100, &value, 4) == 0);
    NN_TEST_CHECK(vk::ReadMemory(gpu + 0x100, &read, 4) && read == value);
    NN_TEST_CHECK(vk::GetCpuPointer(gpu + 5) == s_Storage + 5);
    NN_TEST_CHECK(vk::GetContiguousSize(gpu + 0x1fff0, 0x100) == 0x10);
    // (the next pool's addresses follow without a gap: a copy goes on in it)
    static uint8_t s_Next[0x10000];
    const uint64_t next = Add(reinterpret_cast<uint64_t>(s_Next), sizeof(s_Next));
    NN_TEST_CHECK(next == gpu + sizeof(s_Storage));
    uint8_t across[8];
    s_Storage[0x1ffff] = 7, s_Next[0] = 9;
    NN_TEST_CHECK(vk::ReadMemory(next - 4, across, 8) && across[3] == 7 && across[4] == 9);

    NN_TEST_CHECK(vk::ListMappedRanges({}) == 0);
    vk::RetargetAddresses(gpu, reinterpret_cast<uint64_t>(s_Mapping));
    NN_TEST_CHECK(vk::GetCpuPointer(gpu + 5) == s_Mapping + 5);
    NN_TEST_CHECK(GetGpuAddress(reinterpret_cast<uint64_t>(s_Mapping) + 9) == gpu + 9);
    NN_TEST_CHECK(GetGpuAddress(reinterpret_cast<uint64_t>(s_Storage) + 9) == 0);
    vk::AddressRange mapped[2];
    NN_TEST_CHECK(vk::ListMappedRanges(mapped) == 1 && mapped[0].gpu == gpu && mapped[0].size == sizeof(s_Mapping));

    vk::ForgetCpuMemory(gpu);
    NN_TEST_CHECK(vk::GetCpuPointer(gpu + 5) == nullptr && GetGpuAddress(reinterpret_cast<uint64_t>(s_Mapping) + 9) == 0);
    NN_TEST_CHECK(vk::ListMappedRanges({}) == 0 && vk::ListAddressRanges({}) == 2);   // (its addresses stay until their release)
    vk::ReleaseAddresses(gpu);
    NN_TEST_CHECK(vk::GetCpuPointer(gpu + 5) == nullptr && !vk::ReadMemory(gpu, &read, 4));
    NN_TEST_CHECK(!vk::ReadMemory(next + sizeof(s_Next) - 2, &read, 4));   // (past the last pool)
    vk::ReleaseAddresses(next);
    NN_TEST_CHECK(vk::ListAddressRanges({}) == 0);

    // (video memory: addresses with no CPU memory behind them)
    const uint64_t video = Add(0, 0x10000);
    vk::AddressRange found;
    NN_TEST_CHECK(video != 0 && vk::GetCpuPointer(video) == nullptr && !vk::ReadMemory(video, &read, 4) && !vk::FindAddressRange(0x10000, &found) && vk::ListAddressRanges({}) == 1);
    vk::ReleaseAddresses(video);
    NN_TEST_CHECK(vk::ListAddressRanges({}) == 0);
}

void TestStorageNumbers() {
    const uint64_t first = vk::TakeStorageNumbers(0x10000000);
    NN_TEST_CHECK(first == vk::kStorageNumbers && vk::TakeStorageNumbers(1) == first + 0x10000000);
    NN_TEST_CHECK(vk::TakeStorageNumbers(1) == first + 0x10010000 && vk::GetCpuPointer(first) == nullptr);
}

/// Pools made, moved to a mapping and ended in any order: every look-up as a walk of the list gives it
void TestAgainstList() {
    std::mt19937_64 random{5};
    std::vector<vk::AddressRange> list;
    uint64_t cpu = 0x100000;
    for (int step = 0; step < 20000; ++step) {
        const uint64_t what = random() % 8;
        if (what < 3 || list.empty()) {
            const uint64_t size = 1 + random() % 0x30000;
            const uint64_t gpu = Add(cpu, size);
            list.push_back({gpu, cpu, size, false});
            cpu += size + random() % 0x1000;
        } else if (what < 5) {
            const size_t i = random() % list.size();
            vk::ReleaseAddresses(list[i].gpu);
            list.erase(list.begin() + static_cast<ptrdiff_t>(i));
        } else if (what == 5) {
            vk::AddressRange& r = list[random() % list.size()];
            vk::RetargetAddresses(r.gpu, cpu);
            r.cpu = cpu, r.isMapped = true;
            cpu += r.size;
        }
        if (list.empty()) continue;
        const vk::AddressRange& r = list[random() % list.size()];
        const uint64_t at = random() % (r.size + 0x20);
        uint8_t* expected = nullptr;
        uint64_t gpu = 0;
        for (const vk::AddressRange& o : list) {
            if (r.gpu + at >= o.gpu && r.gpu + at < o.gpu + o.size) expected = reinterpret_cast<uint8_t*>(o.cpu + (r.gpu + at - o.gpu));
            if (r.cpu + at >= o.cpu && r.cpu + at < o.cpu + o.size) gpu = o.gpu + (r.cpu + at - o.cpu);
        }
        NN_TEST_CHECK(vk::GetCpuPointer(r.gpu + at) == expected);
        NN_TEST_CHECK(GetGpuAddress(r.cpu + at) == gpu);
    }
    NN_TEST_CHECK(vk::ListAddressRanges({}) == list.size());
    for (const vk::AddressRange& r : list) vk::ReleaseAddresses(r.gpu);
}

/// Pools in the memory of a larger one (files used in place): the innermost holds its bytes, the larger one all others
void TestNested() {
    constexpr uint64_t kCpu = 0x40000000;
    const uint64_t whole = Add(kCpu, 0x1000000);
    uint64_t parts[40];
    for (uint64_t i = 0; i < 40; ++i) parts[i] = Add(kCpu + 0x1000 * (i + 1), 0x800);
    for (uint64_t i = 0; i < 40; ++i) {
        NN_TEST_CHECK(GetGpuAddress(kCpu + 0x1000 * (i + 1) + 0x7ff) == parts[i] + 0x7ff);
        NN_TEST_CHECK(GetGpuAddress(kCpu + 0x1000 * (i + 1) + 0x800) == whole + 0x1000 * (i + 1) + 0x800);
    }
    NN_TEST_CHECK(GetGpuAddress(kCpu + 0xffffff) == whole + 0xffffff && GetGpuAddress(kCpu + 0x1000000) == 0);
    vk::ReleaseAddresses(whole);
    NN_TEST_CHECK(GetGpuAddress(kCpu + 0xffffff) == 0 && GetGpuAddress(kCpu + 0x1000) == parts[0]);
    for (const uint64_t gpu : parts) vk::ReleaseAddresses(gpu);
}

/// A pool's memory goes as soon as ForgetCpuMemory returns, while other threads copy from it
void TestEndWhileRead() {
    constexpr uint64_t kSize = 0x100000;
    static uint8_t s_Kept[0x10000];
    const uint64_t kept = Add(reinterpret_cast<uint64_t>(s_Kept), sizeof(s_Kept));
    std::atomic<uint64_t> current{0};
    std::atomic<bool> isDone{false};
    std::atomic<int> reads{0}, wrong{0};
    std::vector<std::thread> threads;
    for (int i = 0; i < 3; ++i) {
        threads.emplace_back([&] {
            std::vector<uint8_t> bytes(kSize);
            while (!isDone.load()) {
                const uint64_t gpu = current.load();
                if (gpu != 0 && vk::ReadMemory(gpu, bytes.data(), kSize)) ++reads, wrong += bytes[0] != 0x5a || bytes[kSize - 1] != 0x5a;
            }
        });
    }
    for (int i = 0; i < 300; ++i) {
        auto* pMemory = static_cast<uint8_t*>(std::malloc(kSize));
        std::memset(pMemory, 0x5a, kSize);
        const uint64_t gpu = Add(reinterpret_cast<uint64_t>(pMemory), kSize);
        const int before = reads.load();
        current.store(gpu);
        while (reads.load() == before) std::this_thread::yield();
        vk::ForgetCpuMemory(gpu);
        std::memset(pMemory, 0xa5, kSize);   // (another's now: a copy still going on would have these bytes)
        std::free(pMemory);
        vk::ReleaseAddresses(gpu);
    }
    isDone.store(true);
    for (std::thread& thread : threads) thread.join();
    NN_TEST_CHECK(reads.load() >= 300 && wrong.load() == 0);
    vk::ReleaseAddresses(kept);
}

}  // namespace

int main() {
    TestEndWhileRead();
    TestMemory();
    TestStorageNumbers();
    TestAgainstList();
    TestNested();
    return nn::test::g_Failures == 0 ? 0 : 1;
}
