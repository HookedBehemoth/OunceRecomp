#include "vk_memlog.h"

#include <cstdio>
#include <mutex>

#include "host/host_Log.h"
#include "vk_account.h"
#include "vk_cmd.h"
#include "vk_internal.h"

namespace vk::memlog {

Gauges gauges;

namespace {

constexpr uint64_t kInterval = 300;
constexpr const char* kOwners[MO_N] = {"arenas", "task_pools", "queries", "constants", "tables", "uploads", "transient", "pool_buffers",
                                       "store_images", "other_images", "other", "lists", "scratch", "shader_code"};

bool IsOn() {
    static const bool s_IsOn = dbg(SET_DBG_MEMLOG);
    return s_IsOn;
}

double Mb(int64_t bytes) { return static_cast<double>(bytes) / (1 << 20); }

}  // namespace

void NoteUse(std::atomic<int64_t>& most, std::atomic<int64_t>& used, int64_t bytes) {
    used.fetch_add(bytes, std::memory_order_relaxed);
    for (int64_t m = most.load(std::memory_order_relaxed); bytes > m && !most.compare_exchange_weak(m, bytes, std::memory_order_relaxed);) {}
}

void NoteBlockPiece(const Mem* piece, int owner, uint32_t type, int64_t bytes, uint64_t alignment) {
    if (!IsOn()) return;
    static std::mutex s_Mutex;
    const std::lock_guard lock(s_Mutex);
    static std::FILE* const s_pFile = [] {
        std::FILE* const pFile = std::fopen("gpu_blocks.tsv", "w");
        if (pFile == nullptr) host::Fatal("debug.memlog: gpu_blocks.tsv cannot be written");
        std::setvbuf(pFile, nullptr, _IOLBF, 0);   // (a run is often killed)
        std::fprintf(pFile, "present\tpiece\towner\ttype\tbytes\talignment\n");
        return pFile;
    }();
    std::fprintf(s_pFile, "%llu\t%p\t%s\t%u\t%lld\t%llu\n", static_cast<unsigned long long>(present_count()), static_cast<const void*>(piece), kOwners[owner], type,
                 static_cast<long long>(bytes), static_cast<unsigned long long>(alignment));
}

void Present(uint64_t number) {
    if (!IsOn() || number % kInterval != 0) return;
    static std::FILE* const s_pFile = [] {
        std::FILE* const pFile = std::fopen("gpu_memory.tsv", "w");
        if (pFile == nullptr) host::Fatal("debug.memlog: gpu_memory.tsv cannot be written");
        std::fprintf(pFile, "present\tdriver");
        for (const char* pName : kOwners) std::fprintf(pFile, "\t%s", pName);
        std::fprintf(pFile, "\tvma_blocks\tvma_block_mb\tvma_used_mb\tvma_gaps\tvma_largest_gap\tpool_block_mb\tpool_used_mb\tpool_gaps\tpool_largest_gap"
                            "\tprimaries\tsecondaries\tshader_objects\tshader_mb\tarena_most\tarena_frame\ttask_most\ttask_frame\n");
        return pFile;
    }();
    int64_t device[MO_N]{}, host[MO_N]{}, process[MO_N]{};
    mem_owners(device, host, process);
    std::fprintf(s_pFile, "%llu\t%.0f", static_cast<unsigned long long>(number), Mb(vram_usage_now.load(std::memory_order_relaxed)));
    for (int i = 0; i < MO_N; ++i) std::fprintf(s_pFile, "\t%.1f", Mb(device[i] + host[i] + process[i]));
    const BlockUse vma = mem_block_use(), pools = memory_block_use();
    std::fprintf(s_pFile, "\t%lld\t%.0f\t%.0f\t%lld\t%.0f", static_cast<long long>(vma.blocks), Mb(vma.blockBytes), Mb(vma.usedBytes),
                 static_cast<long long>(vma.gaps), Mb(vma.largestGap));
    std::fprintf(s_pFile, "\t%.0f\t%.0f\t%lld\t%.0f", Mb(pools.blockBytes), Mb(pools.usedBytes), static_cast<long long>(pools.gaps), Mb(pools.largestGap));
    const CmdCounts buffers = cmd_counts();
    const auto take = [](std::atomic<int64_t>& value) { return value.exchange(0, std::memory_order_relaxed); };
    std::fprintf(s_pFile, "\t%lld\t%lld\t%lld\t%.0f", static_cast<long long>(buffers.primaries), static_cast<long long>(buffers.secondaries),
                 static_cast<long long>(gauges.shaderObjects.load(std::memory_order_relaxed)), Mb(gauges.shaderBytes.load(std::memory_order_relaxed)));
    std::fprintf(s_pFile, "\t%.2f\t%.2f\t%.2f\t%.2f\n", Mb(take(gauges.arenaMost)), Mb(take(gauges.arenaUsed)) / kInterval, Mb(take(gauges.taskMost)),
                 Mb(take(gauges.taskUsed)) / kInterval);
    std::fflush(s_pFile);
}

}  // namespace vk::memlog
