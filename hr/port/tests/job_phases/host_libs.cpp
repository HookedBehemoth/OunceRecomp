// The libs/ test of the view phases: gsys::RenderPipeline::RunViewPhases (gsys_RenderPipelinePhases.cpp) against
// emu.py's job_phase_per_list 0x800766e0. Run in place: the arena at the engine's addresses (the same fill and
// patches), the pipeline's listener swapped for a host object (its engine object's job words copied; restored after),
// the engine functions the phases call defined here as logging stubs (emu.py's ids and argument registers, among
// them CreateViewPasses: id 6); then the call log and every arena byte compared with the engine's.
// Build and run: LIBS=1 hr/port/tests/run.sh job_phases [seed]
#include <sys/mman.h>

#include <bit>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "gsys/gsys_RenderPipeline.h"

namespace {

constexpr uint64_t kA0 = 0x10000000;
constexpr uint64_t kDefaultListenerJob = 0x83b73f10;   // the listener class's default vfunc +0x38
enum Region { rL, rE, rClaims, rConfig, rEntries, rViews, rISettings, rItems, rItemList, rSettings, rPSettings,
              rProbes, rCameras, rListener, rCount };
uint64_t base[rCount];
uint32_t size[rCount];

template <class T> T rd(uint64_t a) { T v; std::memcpy(&v, reinterpret_cast<const void*>(a), sizeof v); return v; }

struct Entry {
    uint32_t id = 0;
    uint64_t x[5] = {};
    uint32_t s[4] = {};
    bool operator==(const Entry&) const = default;
};
std::vector<Entry> g_log;
void log(uint32_t id, std::initializer_list<uint64_t> xs, std::initializer_list<f32> ss = {}) {
    Entry e;
    e.id = id;
    size_t i = 0;
    for (uint64_t v : xs) e.x[i++] = v;
    i = 0;
    for (f32 v : ss) e.s[i++] = std::bit_cast<uint32_t>(v);
    g_log.push_back(e);
}
uint64_t A(const void* p) { return reinterpret_cast<uint64_t>(p); }

/// The engine listener's stand-in: its job words copied; the engine's default job (the walk) when its vfunc +0x38
/// is the class's, else the listener's own (logged)
struct Listener final : gsys::RenderPipelineListener {
    uint64_t engine = 0;
    void OnViewJob(u32 arg, gsys::RenderPipeline& pipeline, gsys::RmViewRecord& view, u32 index) override {
        if (rd<uint64_t>(rd<uint64_t>(engine) + 0x38) == kDefaultListenerJob)
            return gsys::RenderPipelineListener::OnViewJob(arg, pipeline, view, index);
        log(13, {engine, arg, A(&pipeline), A(&view), index});
    }
    void OnViewEvent(u32, gsys::RenderPipeline&, gsys::RmViewRecord&) override { std::abort(); }
};

void fill(uint8_t* p, size_t n, uint64_t seed) {
    for (size_t i = 0; i * 8 < n; i++) {
        uint64_t z = seed + (i + 1) * 0x9e3779b97f4a7c15ull;
        z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9ull;
        z = (z ^ (z >> 27)) * 0x94d049bb133111ebull;
        z ^= z >> 31;
        std::memcpy(p + 8 * i, &z, n - 8 * i < 8 ? n - 8 * i : 8);
    }
}

}  // namespace

namespace agl {
void ViewFrustumCluster::WriteBlock() { log(0, {A(this)}); }
}  // namespace agl

namespace gsys {
void RenderPipelineListener::NotifyViewJob(u32, RenderPipeline&, RmViewRecord&, u32 index) { log(14, {id, index}); }
void RenderPipelineListener::NotifyFrameJob(u32, RenderPipeline&, s32) { std::abort(); }
void UpdateViewItem(void* pItem, u8 viewSlot, const RenderViewCamera* pCamera, const nn::util::MatrixRowMajor4x4f& projection,
                    const nn::util::Float2& offset, f32 a, f32 b, f32 c, f32 d) {
    log(1, {A(pItem), viewSlot, A(pCamera), A(&projection), A(&offset)}, {a, b, c, d});
}
void SunShadowModule::BindViewSlots(RmViewRecord& view) { log(2, {A(this), A(&view)}); }
void SunShadowModule::UpdateViewShadow(RmViewRecord& view) { log(3, {A(this), A(&view)}); }
void UpdateObject3100(void* pObject, u8 viewSlot, const RenderViewCamera* pCamera, const nn::util::MatrixRowMajor4x4f& projection,
                      const nn::util::Float2& offset, f32 a, f32 b, f32 c, f32 d) {
    log(4, {A(pObject), viewSlot, A(pCamera), A(&projection), A(&offset)}, {a, b, c, d});
}
void RenderPipeline::UpdateViewFlags(RmViewRecord& view) { log(5, {A(this), A(&view)}); }
void RenderPipeline::CreateViewPasses(RmViewRecord& view, u64) { log(6, {A(this), A(&view)}); }
void RenderPipeline::UpdateViewSlot(u8 viewSlot) { log(7, {A(this), viewSlot}); }
void UpdateObject3b70(void* pObject, u8 viewSlot, const RenderViewCamera* pCamera, const nn::util::MatrixRowMajor4x4f& projection) {
    log(8, {A(pObject), viewSlot, A(pCamera), A(&projection)});
}
void ViewItemRenderer::UpdateView(RmViewRecord& view) { log(9, {A(this), A(&view)}); }
void UpdateObject3108(void* pObject) { log(10, {A(pObject)}); }
void RenderViewHelper::UpdateView(RmViewRecord& view, u32 flag) { log(11, {A(this), A(&view), flag}); }
}  // namespace gsys

namespace nn::os {
void YieldThread() { log(12, {}); }
}  // namespace nn::os

int main(int argc, char** argv) {
    if (argc < 2) return 2;
    setvbuf(stdout, nullptr, _IOLBF, 0);
    FILE* f = std::fopen(argv[1], "rb");
    if (!f) return 2;
    auto rdf = [&](void* p, size_t n) { if (n && std::fread(p, n, 1, f) != 1) std::exit(2); };
    uint32_t n, nreg;
    rdf(&n, 4), rdf(&nreg, 4);
    if (nreg != rCount) return 2;
    for (int r = 0; r < rCount; r++) rdf(&base[r], 8), rdf(&size[r], 4);
    const size_t total = base[rCount - 1] + size[rCount - 1] - kA0;
    if (base[0] != kA0 ||
        mmap(reinterpret_cast<void*>(kA0), (total + 0xfff) & ~(size_t)0xfff, PROT_READ | PROT_WRITE,
             MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0) != reinterpret_cast<void*>(kA0)) {
        std::perror("mmap");
        return 2;
    }
    uint8_t* arena = reinterpret_cast<uint8_t*>(kA0);
    uint32_t bad = 0;
    std::vector<uint8_t> expect;
    for (uint32_t ci = 0; ci < n; ci++) {
        uint64_t seed;
        rdf(&seed, 8);
        fill(arena, total, seed);
        uint32_t np;
        rdf(&np, 4);
        for (uint32_t k = 0; k < np; k++) {
            uint32_t off, len;
            rdf(&off, 4), rdf(&len, 4);
            rdf(arena + off, len);
        }
        expect.assign(arena, arena + total);
        uint32_t nc;
        rdf(&nc, 4);
        for (uint32_t k = 0; k < nc; k++) {
            uint32_t off;
            uint8_t v;
            rdf(&off, 4), rdf(&v, 1);
            expect[off] = v;
        }
        uint32_t nl;
        rdf(&nl, 4);
        std::vector<Entry> want(nl);
        for (Entry& e : want) rdf(&e.id, 4), rdf(e.x, 40), rdf(e.s, 16);

        auto& pipeline = *reinterpret_cast<gsys::RenderPipeline*>(base[rL]);
        g_log.clear();
        Listener listener;
        gsys::RenderPipelineListener* const pEngine = pipeline.pListener;
        if (pEngine) {
            listener.engine = A(pEngine);
            listener.id = rd<uint32_t>(A(pEngine) + 0x68);
            listener.jobFlags = rd<uint8_t>(A(pEngine) + 0x70);
            pipeline.pListener = &listener;
        }
        pipeline.RunViewPhases(0);
        pipeline.pListener = pEngine;

        uint32_t at = 0;
        while (at < total && arena[at] == expect[at]) at++;
        if (at < total || g_log != want) {
            if (bad < 5) {
                std::printf("case %u: log %zu / %zu entries", ci, g_log.size(), want.size());
                if (at < total) std::printf(", arena +%#x: libs %02x engine %02x", at, arena[at], expect[at]);
                std::printf("\n");
                for (size_t i = 0; i < want.size() || i < g_log.size(); i++) {
                    const Entry e = i < want.size() ? want[i] : Entry{}, h = i < g_log.size() ? g_log[i] : Entry{};
                    if (e == h) continue;
                    std::printf("  %zu engine %u %llx %llx %llx  libs %u %llx %llx %llx\n", i, e.id,
                                (unsigned long long)e.x[0], (unsigned long long)e.x[1], (unsigned long long)e.x[2], h.id,
                                (unsigned long long)h.x[0], (unsigned long long)h.x[1], (unsigned long long)h.x[2]);
                }
            }
            bad++;
        }
    }
    std::printf("%u cases, %u differ\n", n, bad);
    return bad != 0;
}
