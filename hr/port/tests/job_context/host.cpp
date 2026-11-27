// Compares hr/port/render/job_context.cpp (job_viewport_set, job_context_setup) with render_job_record's
// 0x80085560..0x80085b90 under unicorn (emu.py): the data region is rebuilt from the case's writes at the emulator's
// address (K, P, the views, the table and the arena slots are read in place: their structs are the exact layouts),
// ctx starts from the case's bytes, and x20, ctx, the views' +0x46a bytes and the call log (the NVN procs, the TLS and
// core reads) are compared bitwise. Build (repository root):
//   g++ -std=c++20 -O2 -ffp-contract=off -Ihr hr/port/tests/job_context/host.cpp hr/port/render/job_context.cpp -o <dir>/jc
// Run: <dir>/jc <cases.bin>
#include <sys/mman.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "port/os_core.h"
#include "port/render/job_context.h"

using namespace hr::port::render;

namespace {
constexpr uintptr_t kData = 0x10000000;
constexpr size_t kRegion = 0x10000;
constexpr uint64_t kK = 0x0, kP = 0x1000, kViews = 0x2000, kSlots = 0x5000;
constexpr int kViewCount = 4;

struct Entry { uint32_t proc; uint64_t a[5]; };
std::vector<Entry> g_log;
std::vector<uint64_t> g_ret;
size_t g_next = 0;
uint32_t bits(float f) { uint32_t u; std::memcpy(&u, &f, 4); return u; }
uint64_t next_ret() { return g_next < g_ret.size() ? g_ret[g_next++] : 0xdeadull; }
}  // namespace

namespace hr::port {
uint64_t hook_os_get_tls_value(uint32_t slot) { g_log.push_back({3, {slot, 0, 0, 0, 0}}); return next_ret(); }
int32_t hook_os_get_current_core_number() { g_log.push_back({4, {}}); return (int32_t)next_ret(); }
}  // namespace hr::port

namespace hr::port::render {
void command_set_scissor(uint64_t cmd, int32_t x, int32_t y, int32_t w, int32_t h) {
    g_log.push_back({0, {cmd, (uint32_t)x, (uint32_t)y, (uint32_t)w, (uint32_t)h}});
}
void command_set_viewport(uint64_t cmd, int32_t x, int32_t y, int32_t w, int32_t h) {
    g_log.push_back({1, {cmd, (uint32_t)x, (uint32_t)y, (uint32_t)w, (uint32_t)h}});
}
void command_set_depth_range(uint64_t cmd, float n, float f) { g_log.push_back({2, {cmd, bits(n), bits(f), 0, 0}}); }
}  // namespace hr::port::render

int main(int argc, char** argv) {
    if (argc < 2) return 2;
    void* data = (void*)kData;
    if (mmap(data, kRegion, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0) != data) {
        std::perror("mmap");
        return 2;
    }
    FILE* f = std::fopen(argv[1], "rb");
    if (!f) return 2;
    auto rd = [&](void* p, size_t n) { if (std::fread(p, n, 1, f) != 1) std::exit(2); };
    uint32_t n, bad = 0;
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
        JobContext ctx;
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
        std::vector<Entry> log(nlog);
        for (Entry& e : log) rd(&e.proc, 4), rd(e.a, 40);

        const JobKey& key = *reinterpret_cast<const JobKey*>(kData + kK);
        const JobPass& pass = *reinterpret_cast<const JobPass*>(kData + kP);
        job_viewport_set(cmd, (int32_t)rect[0], (int32_t)rect[1], (int32_t)rect[2], (int32_t)rect[3], key);
        JobContextInputs in;
        in.job = holder;
        in.unk_c0 = unk_c0;
        in.slots = reinterpret_cast<const hr::port::cull::ArenaSlot*>(kData + kSlots);
        in.core_tls_slot = tls_slot;
        const uint64_t port_x20 = job_context_setup(ctx, pass, key, in);

        const char* what = nullptr;
        size_t at = 0;
        if (port_x20 != x20) what = "x20";
        else if (std::memcmp(&ctx, ctx_after, sizeof ctx) != 0) {
            what = "ctx";
            while (((const uint8_t*)&ctx)[at] == ctx_after[at]) at++;
        } else {
            for (int v = 0; v < kViewCount && !what; v++)
                if (((const uint8_t*)data)[kViews + 0x480 * v + 0x46a] != views_after[v]) what = "view", at = v;
            if (!what && (g_log.size() != log.size() || g_next != nret)) what = "log size";
            for (size_t i = 0; !what && i < log.size(); i++)
                if (g_log[i].proc != log[i].proc || std::memcmp(g_log[i].a, log[i].a, 40) != 0) what = "log", at = i;
        }
        if (what && bad++ < 12) {
            std::printf("case %u: %s differs at %zx", c, what, at);
            if (!std::strcmp(what, "ctx")) std::printf(": engine %02x port %02x", ctx_after[at], ((uint8_t*)&ctx)[at]);
            if (!std::strcmp(what, "x20")) std::printf(": engine %016llx port %016llx", (unsigned long long)x20,
                                                       (unsigned long long)port_x20);
            std::printf("\n");
        }
    }
    std::printf("%u cases, %u differ\n", n, bad);
    return bad != 0;
}
