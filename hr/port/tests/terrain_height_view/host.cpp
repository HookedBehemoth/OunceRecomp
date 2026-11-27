// Runs hr/port/terrain/height_sample.cpp's tera_cell_split, tera_height_sample_bounded, tera_height_sample and
// hr/port/terrain/view_setup.cpp's tera_view_select and tera_scene_view_setup on the cases emu.py wrote and compares
// them with the engine's: the result words (floats NaN-class equal: the host's NaN payloads and default NaN sign are
// not the A64 ones; everything else bitwise), the hooks' calls in order with their arguments (the same log emu.py's
// stubs wrote; the hooks return the case's scripted values), and the whole data region after the call. The data region
// is mapped at the address emu.py used (and mirrored 4 GiB above, where the samplers' wrapped texel offsets read), so
// the pointers in the case data are valid here.
// Build: g++ -std=c++20 -O2 -ffp-contract=off -fno-fast-math -ffunction-sections -fdata-sections -fuse-ld=lld -Wl,--gc-sections -Ihr hr/port/tests/terrain_height_view/host.cpp
//        hr/port/terrain/height_sample.cpp hr/port/terrain/view_setup.cpp hr/port/math/logf.cpp -o <scratch>/thv_host
// Run: <scratch>/thv_host <cases.bin>
#include <sys/mman.h>

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "port/terrain/height_sample.h"
#include "port/terrain/view_setup.h"

using namespace hr::port::terrain;

namespace {

constexpr uint64_t kData = 0x10000000, kDataSize = 0x40000, kHigh = kData + 0x100000000ull;
uint8_t* const g_data = reinterpret_cast<uint8_t*>(kData);
uint8_t* const g_high = reinterpret_cast<uint8_t*>(kHigh);

enum : uint64_t { T_LOCK = 1, T_UNLOCK, T_QUERY, T_RES, T_SEL, T_CAST, T_SETSIZE, T_RANGES, T_UPDATE };

template <class T> bool rd(FILE* f, T& v) { return std::fread(&v, sizeof v, 1, f) == 1; }
float fb(uint64_t bits) { float f; uint32_t u = (uint32_t)bits; std::memcpy(&f, &u, 4); return f; }
uint32_t bf(float f) { uint32_t u; std::memcpy(&u, &f, 4); return u; }
uint64_t ad(const void* p) { return reinterpret_cast<uint64_t>(p); }

std::vector<std::pair<uint64_t, uint64_t>> g_script;
std::vector<bool> g_taken;
std::vector<uint64_t> g_log;
uint64_t g_default_entry;

uint64_t pop(uint64_t tag) {
    for (size_t i = 0; i < g_script.size(); i++)
        if (g_script[i].first == tag && !g_taken[i]) {
            g_taken[i] = true;
            return g_script[i].second;
        }
    return 0;
}
void log(uint64_t tag, std::initializer_list<uint64_t> words) {
    g_log.push_back(tag);
    g_log.push_back(words.size());
    g_log.insert(g_log.end(), words.begin(), words.end());
}

bool nan32(uint64_t w) { return w <= 0xffffffffu && std::isnan(fb(w)); }

}  // namespace

// ---- the hooks (the same as emu.py's stubs) ----
namespace hr::port::terrain {
void tera_view_set_size(uint8_t* view, uint8_t* drawer, float size) {
    log(T_SETSIZE, {ad(view), ad(drawer), bf(size)});
    uint64_t b[9];
    for (auto& w : b) w = pop(T_SETSIZE);
    std::memcpy(view + 0xc, b, 0x44);
}
void tera_view_ranges_update(uint8_t* view, uint32_t arg) { log(T_UPDATE, {ad(view), arg}); }
float* tera_stage_ranges(void* stage) {
    log(T_RANGES, {ad(stage)});
    return reinterpret_cast<float*>(pop(T_RANGES));
}
void tera_view_lock(uint8_t* view) { log(T_LOCK, {ad(view + 0x580)}); }
void tera_view_unlock(uint8_t* view) { log(T_UNLOCK, {ad(view + 0x580)}); }
void tera_height_query(float* result, const float point[2], const uint8_t* drawer, int32_t level, int32_t bits) {
    log(T_QUERY, {bf(*result), bf(point[0]), bf(point[1]), ad(drawer), (uint32_t)level, (uint32_t)bits, 0, 0});
    *result = fb(pop(T_QUERY));
}
uint32_t tera_view_resolution(uint8_t* view) {
    uint64_t obj;
    std::memcpy(&obj, view + 0x128, 8);
    log(T_RES, {obj});
    return (uint32_t)pop(T_RES);
}
const uint8_t* tera_default_texture_entry() { return reinterpret_cast<const uint8_t*>(g_default_entry); }
void tera_stage_select(void* stage, const uint8_t* drawer, void* context, uint32_t index, uint32_t flag) {
    const auto* c = static_cast<const TeraViewContext*>(context);
    log(T_SEL, {ad(stage), ad(drawer), ad(c->view), bf(c->eye[0]), bf(c->eye[1]), bf(c->eye[2]), c->resolution,
                c->record_base, index, flag});
}
void* tera_stage_cast(void* stage) {
    log(T_CAST, {ad(stage)});
    return reinterpret_cast<void*>(pop(T_CAST));
}
}  // namespace hr::port::terrain

int main(int argc, char** argv) {
    if (argc < 2) return 2;
    for (uint8_t* m : {g_data, g_high})
        if (mmap(m, kDataSize, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0) != m) {
            std::perror("mmap");
            return 2;
        }
    FILE* f = std::fopen(argv[1], "rb");
    uint32_t ns[5];
    if (!f || std::fread(ns, 4, 5, f) != 5) return 2;
    const char* names[5] = {"cell_split", "height_sample_bounded", "height_sample", "view_select", "scene_view_setup"};
    int bad[5] = {}, nan_only = 0, total = 0, calls = 0;
    for (int kind = 0; kind < 5; kind++) {
        for (uint32_t i = 0; i < ns[kind]; i++) {
            uint32_t k, nchunks;
            if (!rd(f, k) || !rd(f, nchunks) || k != (uint32_t)kind) return 3;
            std::memset(g_data, 0, kDataSize);
            uint64_t top = kData;
            for (uint32_t c = 0; c < nchunks; c++) {
                uint64_t a;
                uint32_t len;
                if (!rd(f, a) || !rd(f, len) || a < kData || a + len > kData + kDataSize) return 3;
                if (std::fread(reinterpret_cast<void*>(a), 1, len, f) != len) return 3;
                if (a + len > top) top = a + len;
            }
            std::memcpy(g_high, g_data, kDataSize);
            uint64_t p[16];
            uint32_t nscript, nlog, outlen;
            if (std::fread(p, 8, 16, f) != 16 || !rd(f, nscript)) return 3;
            g_script.resize(nscript);
            for (auto& s : g_script)
                if (!rd(f, s.first) || !rd(f, s.second)) return 3;
            g_taken.assign(nscript, false);
            if (!rd(f, nlog)) return 3;
            std::vector<uint64_t> want_log(nlog);
            if (nlog && std::fread(want_log.data(), 8, nlog, f) != nlog) return 3;
            if (!rd(f, outlen)) return 3;
            std::vector<uint8_t> want(outlen);
            if (outlen && std::fread(want.data(), 1, outlen, f) != outlen) return 3;
            g_log.clear();
            total++;
            // the port's result: bytes compared word by word (float words NaN-class equal)
            std::vector<uint8_t> got;
            std::vector<bool> is_float;
            if (kind == 0) {
                TeraCell c;
                tera_cell_split(&c, (p[1] & 1) != 0, fb(p[2]), fb(p[3]), fb(p[4]), fb(p[5]));
                got.resize(16);
                std::memcpy(got.data(), &c, 16);
                is_float = {false, false, true, true};
            } else if (kind == 1 || kind == 2) {
                const float r = kind == 1
                                    ? tera_height_sample_bounded(reinterpret_cast<TeraHeightSamplerBounded*>(p[0]),
                                                                 fb(p[1]), fb(p[2]))
                                    : tera_height_sample(reinterpret_cast<TeraViewParams*>(p[0]),
                                                         reinterpret_cast<TeraHeightSampler*>(p[1]), fb(p[2]), fb(p[3]));
                got.resize(4);
                std::memcpy(got.data(), &r, 4);
                is_float = {true};
            } else {
                if (kind == 3) {
                    g_default_entry = p[3];
                    tera_view_select(reinterpret_cast<uint8_t*>(p[0]), reinterpret_cast<const uint8_t*>(p[1]),
                                     reinterpret_cast<const float*>(p[2]));
                } else {
                    tera_scene_view_setup(reinterpret_cast<uint8_t*>(p[0]), (uint32_t)p[1]);
                }
                got.assign(g_data, g_data + (top - kData));
                is_float.assign(got.size() / 4, true);
            }
            bool ok = got.size() == want.size();
            for (size_t w = 0; ok && w < got.size() / 4; w++) {
                uint32_t e, g;
                std::memcpy(&e, want.data() + 4 * w, 4);
                std::memcpy(&g, got.data() + 4 * w, 4);
                if (e == g) continue;
                if (is_float[w] && std::isnan(fb(e)) && std::isnan(fb(g))) { nan_only++; continue; }
                if (bad[kind] < 6) std::printf("%s %u: word %zu (0x%llx; p0 0x%llx) engine %08x port %08x\n", names[kind], i, w,
                                (unsigned long long)(kind >= 3 ? kData + 4 * w : 0), (unsigned long long)p[0], e, g);
                ok = false;
            }
            if (ok && got.size() % 4 && std::memcmp(got.data(), want.data(), got.size()) != 0) ok = false;
            bool log_ok = g_log.size() == want_log.size();
            for (size_t w = 0; log_ok && w < g_log.size(); w++) {
                if (g_log[w] == want_log[w]) continue;
                if (nan32(g_log[w]) && nan32(want_log[w])) { nan_only++; continue; }
                log_ok = false;
            }
            calls += (int)g_log.size();
            if (!log_ok) {
                if (bad[kind] < 6) {
                    std::printf("%s %u: hook log differs (engine %zu words, port %zu)\n", names[kind], i,
                                want_log.size(), g_log.size());
                    for (size_t w = 0; w < std::max(g_log.size(), want_log.size()) && w < 48; w++)
                        std::printf("  %2zu %16llx %16llx\n", w, w < want_log.size() ? (unsigned long long)want_log[w] : 0ull,
                                    w < g_log.size() ? (unsigned long long)g_log[w] : 0ull);
                }
                ok = false;
            }
            if (!ok) bad[kind]++;
        }
    }
    for (int kind = 0; kind < 5; kind++) std::printf("%s: %u cases, %d differ\n", names[kind], ns[kind], bad[kind]);
    std::printf("hook log words %d; NaN-class-only float matches %d; %d cases\n", calls, nan_only, total);
    return bad[0] + bad[1] + bad[2] + bad[3] + bad[4] ? 1 : 0;
}
