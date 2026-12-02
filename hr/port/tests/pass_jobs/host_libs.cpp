// The libs/ variant of host.cpp: gsys::RenderPipeline::CutQueueJobs and NextJob (libs/src/gsys/gsys_RenderPipeline.cpp)
// run in place on emu.py's region (the pipeline, the queue, the key and the arrays at the engine's addresses and
// offsets); kind 1 writes its outcome to the region's first 16 bytes as the emulation does. The region after is
// compared bitwise with the engine's.
// Build and run: LIBS=1 hr/port/tests/run.sh pass_jobs [seed]
#include <sys/mman.h>

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "gsys/gsys_RenderPipeline.h"

namespace {
constexpr uint64_t kD = 0x10000000, kRS = 0x10000;
template <class T> void wr(uint64_t a, T v) { std::memcpy(reinterpret_cast<void*>(a), &v, sizeof v); }
}  // namespace

int main(int argc, char** argv) {
    if (argc < 2) return 2;
    setvbuf(stdout, nullptr, _IOLBF, 0);
    if (mmap(reinterpret_cast<void*>(kD), kRS, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE,
             -1, 0) != reinterpret_cast<void*>(kD)) {
        std::perror("mmap");
        return 2;
    }
    FILE* f = std::fopen(argv[1], "rb");
    if (!f) return 2;
    auto rdf = [&](void* p, size_t n) { if (n && std::fread(p, n, 1, f) != 1) std::exit(2); };
    uint32_t n, kinds[2] = {}, bad = 0;
    rdf(&n, 4);
    std::vector<uint8_t> before, after;
    for (uint32_t c = 0; c < n; c++) {
        uint32_t kind, len;
        uint64_t L, P, Q, K;
        rdf(&kind, 4), rdf(&L, 8), rdf(&P, 8), rdf(&Q, 8), rdf(&K, 8), rdf(&len, 4);
        before.resize(len), after.resize(len);
        rdf(before.data(), len), rdf(after.data(), len);
        kinds[kind & 1]++;
        std::memcpy(reinterpret_cast<void*>(kD), before.data(), len);
        auto& pipeline = *reinterpret_cast<gsys::RenderPipeline*>(L);
        if (kind == 0) {
            pipeline.CutQueueJobs(reinterpret_cast<const void*>(P), reinterpret_cast<gsys::RenderQueue*>(Q),
                                  reinterpret_cast<const gsys::CascadePassKey*>(K));
        } else {
            const gsys::RenderJobEntry* e = pipeline.NextJob();
            wr<uint64_t>(kD, e ? 1 : 0);
            wr<uint64_t>(kD + 8, e ? uint64_t(uint32_t(int32_t(e - pipeline.pEntries))) : 0);
        }
        const uint8_t* now = reinterpret_cast<const uint8_t*>(kD);
        if (std::memcmp(now, after.data(), len) != 0) {
            if (bad < 10) {
                uint32_t b = 0;
                while (now[b] == after[b]) b++;
                std::printf("case %u kind %u: region +%#x: libs %02x engine %02x\n", c, kind, b, now[b], after[b]);
            }
            bad++;
        }
    }
    std::printf("%u cases (%u cut, %u claim), %u differ\n", n, kinds[0], kinds[1], bad);
    return bad != 0;
}
