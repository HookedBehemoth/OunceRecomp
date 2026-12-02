// The libs side of the frame's first step's parts: gsys::RenderPipeline::BeginQueueBuild and BeginPostFrame
// (gsys_RenderPipelineBegin.cpp) on emu.py's pipeline, in place. Compared exactly: the region after the call.
#include <sys/mman.h>

#include <cstdint>
#include <cstdio>
#include <vector>

#include "gsys/gsys_RenderPipeline.h"

namespace {
constexpr uint64_t D = 0x10000000;
constexpr size_t kSize = 0x9000;
uint8_t* const g_data = reinterpret_cast<uint8_t*>(D);
}  // namespace

void gsys::RenderPipelineListener::NotifyViewJob(u32, RenderPipeline&, RmViewRecord&, u32) {}
void gsys::RenderPipelineListener::NotifyFrameJob(u32, RenderPipeline&, s32) {}

int main(int argc, char** argv) {
    if (argc < 2) return 2;
    if (mmap(g_data, kSize, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0) != g_data) return 2;
    FILE* f = std::fopen(argv[1], "rb");
    uint32_t n, bad = 0;
    if (!f || std::fread(&n, 4, 1, f) != 1) return 2;
    std::vector<uint8_t> after(kSize);
    for (uint32_t c = 0; c < n; c++) {
        uint32_t head[2];
        uint64_t override;
        if (std::fread(head, 8, 1, f) != 1 || std::fread(&override, 8, 1, f) != 1 || std::fread(g_data, kSize, 1, f) != 1 ||
            std::fread(after.data(), kSize, 1, f) != 1) return 2;
        auto& pipeline = *reinterpret_cast<gsys::RenderPipeline*>(D);
        if (head[0] == 0) pipeline.BeginQueueBuild(static_cast<u16>(head[1]));
        else pipeline.BeginPostFrame(reinterpret_cast<const gsys::FrameOverride*>(override));
        for (size_t i = 0; i < kSize; i++) {
            if (g_data[i] == after[i]) continue;
            if (bad++ < 12) std::printf("case %u (%u): at %zx: %02x, engine %02x\n", c, head[0], i, g_data[i], after[i]);
            break;
        }
    }
    std::printf("%u cases, %u differ\n", n, bad);
    return bad != 0;
}
