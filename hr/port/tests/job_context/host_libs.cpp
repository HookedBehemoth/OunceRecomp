// The libs/ variant of host.cpp: compares gsys::SetupJobContext (libs/src/gsys/gsys_JobRecord.cpp) with
// render_job_record's job context setup 0x800855ac..0x80085b90 from emu.py. K, P, the views, the table and the arena
// slots are read in place (gsys::JobKey / JobPass / JobPassView / ArenaSlot are the exact layouts); ctx starts from the
// case's bytes. The engine reads the core index twice (os_core_index: the TLS value, or the core number); the host does
// those reads (logged as the engine's) and passes the index in, a case whose two reads differ is skipped. The viewport
// procs (job_viewport_set) are not part of the libs function: their log entries are dropped. Compared bitwise: x20,
// ctx, the views' +0x46a bytes and the TLS / core reads.
// Build and run: LIBS=1 hr/port/tests/run.sh job_context [seed]
#include <sys/mman.h>

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "gsys/gsys_JobRecord.h"
#include "port/os_core.h"
#include "port/tests/libs_compare.h"

namespace {
constexpr uintptr_t kData = 0x10000000;
constexpr size_t kRegion = 0x10000;
constexpr uint64_t kK = 0x0, kP = 0x1000, kViews = 0x2000, kSlots = 0x5000;
constexpr int kViewCount = 4;
constexpr uint32_t kProcTls = 3, kProcCore = 4;

struct Entry { uint32_t proc; uint64_t a[5]; };
std::vector<Entry> g_log;
std::vector<uint64_t> g_ret;
size_t g_next = 0;
uint64_t next_ret() { return g_next < g_ret.size() ? g_ret[g_next++] : 0xdeadull; }

/// ctx's bytes: exact, except the blend colour source's floats (+0xa0..+0xaf, fmul): within libs_compare's tolerance,
/// any NaN for a NaN (the default NaN's sign differs between the hosts), a subnormal for a flushed zero.
bool same_ctx(const uint8_t* got, const uint8_t* want, size_t& at) {
    for (at = 0; at < 0x180; at++) {
        if (at >= 0xa0 && at < 0xb0) continue;
        if (got[at] != want[at]) return false;
    }
    for (at = 0xa0; at < 0xb0; at += 4) {
        uint32_t g, w;
        float gf, wf;
        std::memcpy(&g, got + at, 4), std::memcpy(&w, want + at, 4);
        std::memcpy(&gf, &g, 4), std::memcpy(&wf, &w, 4);
        if (g == w || (gf != gf && wf != wf) || libs_compare::near(g, w)) continue;
        if (std::fabs(gf) < 1.2e-38f && std::fabs(wf) < 1.2e-38f) continue;
        return false;
    }
    return true;
}
}  // namespace

namespace hr::port {
uint64_t hook_os_get_tls_value(uint32_t slot) { g_log.push_back({kProcTls, {slot, 0, 0, 0, 0}}); return next_ret(); }
int32_t hook_os_get_current_core_number() { g_log.push_back({kProcCore, {}}); return (int32_t)next_ret(); }
}  // namespace hr::port

int main(int argc, char** argv) {
    if (argc < 2) return 2;
    void* data = (void*)kData;
    if (mmap(data, kRegion, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0) != data) {
        std::perror("mmap");
        return 2;
    }
    FILE* f = std::fopen(argv[1], "rb");
    if (!f) return 2;
    auto rd = [&](void* p, size_t n) { if (n && std::fread(p, n, 1, f) != 1) std::exit(2); };
    static_assert(sizeof(gsys::JobContext) == 0x180);
    uint32_t n, bad = 0, skipped = 0;
    rd(&n, 4);
    for (uint32_t c = 0; c < n; c++) {
        std::memset(data, 0, kRegion);
        uint32_t nw;
        rd(&nw, 4);
        for (uint32_t i = 0; i < nw; i++) {
            uint32_t off, size;
            rd(&off, 4), rd(&size, 4);
            rd((uint8_t*)data + off, size);
        }
        gsys::JobContext ctx;
        rd(&ctx, sizeof ctx);
        uint32_t rect[4], tls_slot, nret;
        uint64_t cmd, holder, unk_c0;
        rd(rect, 16), rd(&cmd, 8), rd(&holder, 8), rd(&unk_c0, 8), rd(&tls_slot, 4), rd(&nret, 4);
        g_ret.assign(nret, 0);
        rd(g_ret.data(), 8 * nret);
        g_next = 0;
        g_log.clear();
        uint64_t x20;
        uint8_t ctx_after[0x180], views_after[kViewCount];
        uint32_t nlog;
        rd(&x20, 8), rd(ctx_after, sizeof ctx_after), rd(views_after, sizeof views_after), rd(&nlog, 4);
        std::vector<Entry> log;
        for (uint32_t i = 0; i < nlog; i++) {
            Entry e;
            rd(&e.proc, 4), rd(e.a, 40);
            if (e.proc == kProcTls || e.proc == kProcCore) log.push_back(e);
        }

        const gsys::JobKey& key = *reinterpret_cast<const gsys::JobKey*>(kData + kK);
        const gsys::JobPass& pass = *reinterpret_cast<const gsys::JobPass*>(kData + kP);
        const uint32_t core1 = hr::port::os_core_index(tls_slot);
        const uint32_t core2 = hr::port::os_core_index(tls_slot);
        if (core1 != core2) {
            skipped++;
            continue;
        }
        gsys::JobContextInputs in;
        in.job = holder;
        in.unkC0 = unk_c0;
        in.pSlots = reinterpret_cast<const gsys::ArenaSlot*>(kData + kSlots);
        in.coreIndex = core1;
        const uint64_t libs_x20 = gsys::SetupJobContext(ctx, pass, key, in);

        const char* what = nullptr;
        size_t at = 0;
        if (libs_x20 != x20) what = "x20";
        else if (!same_ctx((const uint8_t*)&ctx, ctx_after, at)) {
            what = "ctx";
        } else {
            for (int v = 0; v < kViewCount && !what; v++)
                if (((const uint8_t*)data)[kViews + 0x480 * v + 0x46a] != views_after[v]) what = "view", at = v;
            if (!what && (g_log.size() != log.size() || g_next != nret)) what = "log size";
            for (size_t i = 0; !what && i < log.size(); i++)
                if (g_log[i].proc != log[i].proc || std::memcmp(g_log[i].a, log[i].a, 40) != 0) what = "log", at = i;
        }
        if (what) {
            if (bad < 12) {
                std::printf("case %u: %s at %zx", c, what, at);
                if (!std::strcmp(what, "ctx")) std::printf(": engine %02x libs %02x", ctx_after[at], ((uint8_t*)&ctx)[at]);
                if (!std::strcmp(what, "x20"))
                    std::printf(": engine %016llx libs %016llx", (unsigned long long)x20, (unsigned long long)libs_x20);
                std::printf("\n");
            }
            bad++;
        }
    }
    std::printf("%u skipped (the two core reads differ)\n", skipped);
    std::printf("%u cases, %u differ\n", n - skipped, bad);
    return bad != 0;
}
