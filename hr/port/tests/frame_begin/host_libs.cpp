// The libs side of the frame's first step: gsys::RenderPipeline::BeginFrame (gsys_RenderPipelineViewWork.cpp) on emu.py's
// pipeline, in place (the virtual table words of the listener and the blocks are the host's during the call). Compared
// exactly: the region after the call and the calls in order.
#include <sys/mman.h>

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <vector>

#include "agl/agl_CubeMap.h"
#include "gsys/gsys_RenderPipeline.h"

namespace {
constexpr uint64_t D = 0x10000000, BLK = 0x7400, LIS = 0x7600;
constexpr size_t kSize = 0x9000;
uint8_t* const g_data = reinterpret_cast<uint8_t*>(D);
struct Entry { uint64_t id, a, b; bool operator==(const Entry&) const = default; };
std::vector<Entry> g_log;
uint32_t g_counter, g_on;
template <class T> T& at(uint64_t a) { return *reinterpret_cast<T*>(D + a); }
uint64_t addr(const void* p) { return reinterpret_cast<uint64_t>(p); }
struct Listener : gsys::RenderPipelineListener {
    void OnViewEvent(uint32_t, gsys::RenderPipeline&, gsys::RmViewRecord&) override {}
    void OnFrameEvent(uint32_t event, gsys::RenderPipeline&) override { g_log.push_back({2, addr(this), event}); }
};
uint64_t vtable(const void* p) { uint64_t v; std::memcpy(&v, p, 8); return v; }
}  // namespace

namespace agl::env {
const CubeFrameConstants& GetCubeFrameConstants() {
    static const CubeFrameConstants constants;
    return constants;
}
void CubeManager::SetupFrame(const CubeFrameConstants&) { g_log.push_back({4, addr(this), 0}); }
}  // namespace agl::env

namespace gsys {
void RenderPipeline::BeginQueueBuild(u16 flags) { g_log.push_back({1, addr(this) + 0x31f8, flags}); }
void RenderPipeline::PollEnvFiles() { g_log.push_back({3, addr(this) + 0x1c8, 0}); }
bool BeginObject3108Frame(void* p) { g_log.push_back({5, addr(p), 0}); return g_on != 0; }
void RenderPipeline::UpdateProbePart() { g_log.push_back({6, addr(this) + 0x2f00, 0}); }
void RenderPipeline::BeginPostFrame(const FrameOverride* p) { g_log.push_back({7, addr(this) + 0x1b58, addr(p)}); }
void RenderPipelineListener::NotifyViewJob(u32, RenderPipeline&, RmViewRecord&, u32) {}
void RenderPipelineListener::NotifyFrameJob(u32, RenderPipeline&, s32) {}
u32 GetFrameCounter() { return g_counter; }
}  // namespace gsys

int main(int argc, char** argv) {
    if (argc < 2) return 2;
    if (mmap(g_data, kSize, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0) != g_data) return 2;
    const Listener listener;
    const agl::ShaderStorageBlock block;
    FILE* f = std::fopen(argv[1], "rb");
    uint32_t n, bad = 0;
    if (!f || std::fread(&n, 4, 1, f) != 1) return 2;
    std::vector<uint8_t> after(kSize);
    for (uint32_t c = 0; c < n; c++) {
        uint32_t count;
        if (std::fread(&g_counter, 4, 1, f) != 1 || std::fread(&g_on, 4, 1, f) != 1 || std::fread(g_data, kSize, 1, f) != 1 ||
            std::fread(after.data(), kSize, 1, f) != 1 || std::fread(&count, 4, 1, f) != 1) return 2;
        std::vector<Entry> want(count);
        if (count && std::fread(want.data(), sizeof(Entry), count, f) != count) return 2;
        g_log.clear();
        const uint64_t tables[3] = {at<uint64_t>(LIS), at<uint64_t>(BLK), at<uint64_t>(BLK + 0x90)};
        at<uint64_t>(LIS) = vtable(&listener);
        at<uint64_t>(BLK) = at<uint64_t>(BLK + 0x90) = vtable(&block);
        at<gsys::RenderPipeline>(0).BeginFrame();
        at<uint64_t>(LIS) = tables[0], at<uint64_t>(BLK) = tables[1], at<uint64_t>(BLK + 0x90) = tables[2];
        const char* what = nullptr;
        size_t where = 0;
        for (size_t i = 0; i < kSize && !what; i++)
            if (g_data[i] != after[i]) what = "data", where = i;
        if (!what && g_log != want) what = "log";
        if (what && bad++ < 12) std::printf("case %u: %s at %zx (%zu calls, engine %u)\n", c, what, where, g_log.size(), count);
    }
    std::printf("%u cases, %u differ\n", n, bad);
    return bad != 0;
}
