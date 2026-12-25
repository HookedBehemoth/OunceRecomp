// The memory figures of the renderer's report (libs/include/vk/host.h): the guest's, and the host's larger heap users
#include <atomic>
#include <cstdio>

#include "guest/guest_Memory.h"
#include "guest/guest_Thread.h"
#include "host.h"
#include "hos_ledger.h"
#include "nn/codec/codec_VideoDecoder.h"

extern "C" size_t hos_mem_ledger(char* out, size_t cap, hos_mem_figures* f) {
    static constexpr const char* kOwners[HL_N] = {"nvn recordings", "nvn command memory"};
    size_t length = 0;
    const auto put = [&](const char* pFormat, auto... arguments) {
        const int written = std::snprintf(out + length, length < cap ? cap - length : 0, pFormat, arguments...);
        if (written > 0) length += static_cast<size_t>(written);
    };
    int64_t sum = 0;
    for (int i = 0; i < HL_N; ++i) {
        const int64_t bytes = std::atomic_ref(hos_ledger[i]).load(std::memory_order_relaxed);
        sum += bytes;
        put("%s%s %lld", i != 0 ? ", " : "", kOwners[i], static_cast<long long>(bytes / (1 << 20)));
    }
    guest::Memory& memory = guest::GetMemory();
    const guest::MemoryFigures figures = memory.GetFigures();
    const int64_t video = nn::codec::GetVideoMemorySize();
    sum += video;
    put(", video pictures %lld", static_cast<long long>(video / (1 << 20)));
    const guest::ThreadCounts threads = guest::Thread::GetCounts();
    put("; the game's threads: %llu made, %d alive; its system region: %llu of %llu bytes used", static_cast<unsigned long long>(threads.made), threads.alive,
        static_cast<unsigned long long>(figures.usedSystem), static_cast<unsigned long long>(memory.GetSystem().size));
    *f = {};
    f->ours = static_cast<uint64_t>(sum);
    f->used_told = memory.GetUsedSize(false);
    f->total_told = memory.GetTotalSize();
    f->handed_out = figures.handedOut;
    f->pages = figures.pages;
    f->res_program = figures.residentProgram;
    f->res_system = figures.residentSystem;
    f->res_vamm = figures.residentVirtualHeap;
    f->res_heap = figures.residentHeap;
    f->res_regions = figures.residentRegions;
    return length < cap ? length : (cap != 0 ? cap - 1 : 0);
}
