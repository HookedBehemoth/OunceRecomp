// Runs hr/port/terrain/normalmap_draw.cpp's tera_normalmap_pass on the cases emu.py wrote and compares its hook calls,
// expanded here into the engine's calls the way an adapter would make them (draw_quad: the primitive shape's attrib /
// stream states, its vertex buffers, DrawElements; update_block: UpdateUniformBuffer on [[g_84cb4fd0]+0x78] / +0x38),
// with the engine's call log, bitwise (arguments, the description dta_alloc gets minus its unwritten +0x34, the 16
// bytes of each block). The data region is mapped at emu.py's address; the format row byte is read from the image.
// Build: g++ -std=c++20 -O2 -ffp-contract=off -fno-fast-math -Ihr hr/port/tests/terrain_normalmap_pass/host.cpp
//        hr/port/terrain/normalmap_draw.cpp -o <scratch>/nmp
// Run (repository root): <scratch>/nmp <cases.bin>
#include <sys/mman.h>

#include <cstdio>
#include <cstring>
#include <vector>

#include "port/terrain/normalmap_draw.h"

using namespace hr::port::terrain;

namespace {

constexpr uint64_t kData = 0x10000000, kDataSize = 0x20000;
constexpr uint64_t G = 0x10001000, PROG = 0x10005100, SLOTS = 0x10005200, CTX = 0x10006000, CMD = 0x10006100,
                   OUT = 0x10006200, INP = 0x10006400, SCR = 0x10006600, TMP = 0x10006800, UBO = 0x10007000,
                   PS = 0x10008000, VBUFS = 0x1000a000, DRAW = 0x1000c000, DEV = 0x1000d000, DTA = 0x1000e000;
constexpr uint64_t kNameNormalMap = 0x83d542a1;   // "NormalMap"

template <class T> T rdm(uint64_t a) { T v; std::memcpy(&v, reinterpret_cast<const void*>(a), sizeof v); return v; }
template <class T> bool rd(FILE* f, T& v) { return std::fread(&v, sizeof v, 1, f) == 1; }

struct Entry {
    uint32_t id;
    uint64_t a[6];
    uint8_t extra[64];
};
std::vector<Entry> g_log;
void log(uint32_t id, std::initializer_list<uint64_t> a, const void* extra = nullptr, size_t n = 0) {
    Entry e{id, {}, {}};
    size_t i = 0;
    for (uint64_t v : a) e.a[i++] = v;
    if (extra) std::memcpy(e.extra, extra, n);
    g_log.push_back(e);
}

struct Hooks final : TeraNormalmapPassHooks {
    void* alloc_target(const TeraNormalmapTargetDesc& d) override {
        uint8_t b[0x38] = {};
        const uint64_t name = kNameNormalMap;
        std::memcpy(b, &name, 8);
        std::memcpy(b + 8, &d.format, 4), std::memcpy(b + 0xc, &d.type, 4);
        std::memcpy(b + 0x10, &d.width, 4), std::memcpy(b + 0x14, &d.height, 4);
        std::memcpy(b + 0x18, &d.depth, 4), std::memcpy(b + 0x1c, &d.mips, 4);
        std::memcpy(b + 0x20, &d.ptr, 8), std::memcpy(b + 0x28, &d.unk_28, 4), std::memcpy(b + 0x2c, &d.unk_2c, 4);
        std::memcpy(b + 0x30, &d.flags, 4);
        log(1, {DTA, CTX, 0, 1}, b, 0x38);
        return reinterpret_cast<void*>(TMP);
    }
    void set_target(void* t) override { log(2, {G, CTX, reinterpret_cast<uint64_t>(t)}); }
    void bind_program() override { log(3, {PROG, CTX}); }
    void bind_input(const void*) override { log(4, {PROG, CTX, 0, SCR}); }
    void update_block(uint32_t, int32_t off, const float v[4]) override {
        log(5, {CMD, rdm<uint64_t>(UBO + 0x78), rdm<uint64_t>(UBO + 0x38), (uint64_t)(int64_t)off, 16}, v, 16);
    }
    void draw_quad() override {
        log(6, {CMD, 16, PS + 0x13e4});
        log(7, {CMD, 16, PS + 0x1428});
        const uint32_t n = rdm<uint32_t>(PS + 0x13d0);
        const uint64_t arr = rdm<uint64_t>(PS + 0x13d8);
        for (uint32_t i = 0; i < n; i++) {
            const uint64_t obj = rdm<uint64_t>(arr + 8 * i);
            if (!obj) continue;
            log(8, {obj + 8});
            log(9, {CMD, i, obj + 8 + 0x1000, rdm<uint32_t>(obj + 0x120)});
        }
        const uint32_t count = rdm<uint32_t>(DRAW + 0x4d8);
        if (count) {
            log(8, {DRAW + 0x4e0});
            log(10, {CMD, rdm<uint32_t>(DRAW + 0x4b4), rdm<uint32_t>(DRAW + 0x4b0), count, DRAW + 0x4e0 + 0x1000});
        }
    }
    void unbind() override { log(11, {G, CTX}); }
    void barrier(uint32_t bits) override { log(12, {CMD, bits}); }
    void build_mips(void* t) override { log(13, {reinterpret_cast<uint64_t>(t), CTX}); }
    void copy_target(void* s, void* d) override {
        log(14, {reinterpret_cast<uint64_t>(s), CTX, reinterpret_cast<uint64_t>(d)});
    }
    void free_target(void* t) override { log(15, {DTA, reinterpret_cast<uint64_t>(t)}); }
};

}  // namespace

int main(int argc, char** argv) {
    if (argc < 2) return 2;
    uint8_t* const data = reinterpret_cast<uint8_t*>(kData);
    if (mmap(data, kDataSize, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0) != data) {
        std::perror("mmap");
        return 2;
    }
    FILE* img = std::fopen("work/re/oot/export/image.bin", "rb");
    uint8_t fmt_rows[0x100 * 0x15 + 0x10];
    if (!img || std::fseek(img, 0x83f47b44 - 0x80000000, SEEK_SET) ||
        std::fread(fmt_rows, 1, sizeof fmt_rows, img) != sizeof fmt_rows)
        return 2;
    FILE* f = std::fopen(argv[1], "rb");
    uint32_t n;
    if (!f || !rd(f, n)) return 2;
    uint32_t bad = 0;
    for (uint32_t ci = 0; ci < n; ci++) {
        uint32_t nch;
        if (!rd(f, nch)) return 3;
        std::memset(data, 0, kDataSize);
        for (uint32_t c = 0; c < nch; c++) {
            uint64_t a;
            uint32_t len;
            if (!rd(f, a) || !rd(f, len) || a < kData || a + len > kData + kDataSize) return 3;
            if (std::fread(reinterpret_cast<void*>(a), 1, len, f) != len) return 3;
        }
        float s;
        uint32_t nlog;
        if (!rd(f, s) || !rd(f, nlog)) return 3;
        std::vector<Entry> want(nlog);
        for (auto& e : want)
            if (!rd(f, e.id) || std::fread(e.a, 8, 6, f) != 6 || std::fread(e.extra, 1, 64, f) != 64) return 3;

        TeraNormalmapPassInput in;
        in.s = s;
        in.output = reinterpret_cast<void*>(OUT);
        in.output_w = rdm<uint16_t>(OUT + 0x40);
        in.output_levels = rdm<uint8_t>(OUT + 0x49);
        in.format_flag = fmt_rows[0x15 * rdm<uint8_t>(OUT + 0xb8) + 0xa];
        in.input = reinterpret_cast<const void*>(INP);
        in.input_w = rdm<uint16_t>(INP + 0x40);
        in.block_count = rdm<uint32_t>(PROG + 0x38);
        in.slot_words = reinterpret_cast<const int32_t*>(SLOTS);
        in.g_aa8 = rdm<uint8_t>(G + 0xaa8);
        in.device_flags = rdm<uint32_t>(DEV + 0x9cc);
        Hooks h;
        g_log.clear();
        tera_normalmap_pass(in, h);

        bool ok = g_log.size() == want.size();
        for (size_t i = 0; ok && i < want.size(); i++) {
            Entry w = want[i];
            if (w.id == 1) std::memset(w.extra + 0x34, 0, 4);
            const Entry& g = g_log[i];
            ok = w.id == g.id && !std::memcmp(w.a, g.a, sizeof w.a) && !std::memcmp(w.extra, g.extra, 64);
            if (!ok && bad < 5)
                std::fprintf(stderr, "case %u entry %zu: want id %u %lx %lx %lx %lx got id %u %lx %lx %lx %lx\n", ci, i, w.id,
                             (unsigned long)w.a[0], (unsigned long)w.a[1], (unsigned long)w.a[2], (unsigned long)w.a[3], g.id,
                             (unsigned long)g.a[0], (unsigned long)g.a[1], (unsigned long)g.a[2], (unsigned long)g.a[3]);
        }
        if (!ok && g_log.size() != want.size() && bad < 5)
            std::fprintf(stderr, "case %u: %zu entries, want %zu\n", ci, g_log.size(), want.size());
        bad += !ok;
    }
    std::printf("%u cases, %u differ\n", n, bad);
    return bad ? 1 : 0;
}
