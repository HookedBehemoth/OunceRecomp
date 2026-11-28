// foliage/gather_draw.h's ports against emu.py's runs of foliage_gather_gate 0x82c03980 and mesh_drawer_gather_a
// 0x82c039c0: w0 (the gate), the call log and the data region's bytes after (ctx+0x50 written back), bitwise.
// Usage: host <cases.bin> <image.bin>
#include <cstdio>
#include <cstring>
#include <vector>

#include "port/foliage/gather_draw.h"

using namespace hr::port;

namespace {
constexpr uint64_t kImg = 0x80000000, kData = 0x10000000, kDsize = 0x80000;
std::vector<uint8_t> g_img, g_data(kDsize);

struct Mem final : render::GuestMemory {
    uint8_t* at(uint64_t a, size_t n) override {
        if (a >= kData && a + n <= kData + kDsize) return g_data.data() + (a - kData);
        if (a >= kImg && a + n <= kImg + g_img.size()) return g_img.data() + (a - kImg);
        return nullptr;
    }
};

struct Entry {
    uint32_t id;
    std::vector<uint64_t> v;
    uint64_t ret;
    bool operator==(const Entry& o) const { return id == o.id && v == o.v; }
};

struct Hooks final : foliage::GatherDrawHooks {
    const std::vector<Entry>* want = nullptr;
    std::vector<Entry> got;
    uint64_t rec_guest = 0;
    uint64_t push(uint32_t id, std::vector<uint64_t> v) {
        const size_t i = got.size();
        got.push_back({id, std::move(v), 0});
        return want && i < want->size() ? (*want)[i].ret : 0;
    }
    void set_tiled_cache_action(uint64_t cmd, uint32_t a) override { push(1, {cmd, a}); }
    void set_tiled_cache_tile_size(uint64_t cmd, uint32_t w, uint32_t h) override { push(2, {cmd, w, h}); }
    void draw_mesh_tasks_indirect(uint64_t cmd, uint64_t a) override { push(3, {cmd, a}); }
    void bind_7a60(uint64_t job, const render::DrawShapeRecord&) override { push(4, {job, rec_guest}); }
    void bind_5d00(uint64_t job, const render::DrawShapeRecord&, uint64_t x2) override { push(5, {job, rec_guest, x2}); }
    void bind(uint64_t fn, uint64_t job, const render::DrawShapeRecord&, uint32_t name, uint64_t x3) override { push(6, {fn, job, rec_guest, name, x3, 0}); }
    void entry_vfunc10(uint64_t fn, uint64_t e, uint64_t job) override { push(7, {fn, e, job, 0}); }
    render::GuestMemory* mem = nullptr;
    uint32_t entry_vfunc28(uint64_t fn, uint64_t e) override {
        const uint64_t r = push(8, {fn, e});
        if (r >> 63) {   // (the stub's write: the vtable's +0x28 the default)
            uint64_t vt;
            std::memcpy(&vt, mem->at(e, 8), 8);
            const uint64_t d = 0x80365940;
            std::memcpy(mem->at(vt + 0x28, 8), &d, 8);
        }
        return (uint32_t)r;
    }
};

template <class T> bool rd(FILE* f, T& v) { return std::fread(&v, sizeof v, 1, f) == 1; }
}  // namespace

int main(int argc, char** argv) {
    if (argc < 3) return 2;
    FILE* fi = std::fopen(argv[2], "rb");
    if (!fi) return 2;
    std::fseek(fi, 0, SEEK_END);
    g_img.resize((size_t)std::ftell(fi));
    std::fseek(fi, 0, SEEK_SET);
    if (std::fread(g_img.data(), 1, g_img.size(), fi) != g_img.size()) return 2;
    std::fclose(fi);
    const std::vector<uint8_t> pristine = g_img;
    FILE* f = std::fopen(argv[1], "rb");
    if (!f) return 2;
    uint32_t n = 0, differ = 0, calls = 0;
    if (!rd(f, n)) return 2;
    uint64_t prev_top = kData + kDsize;
    std::vector<std::pair<uint64_t, uint32_t>> img_touched;
    for (uint32_t c = 0; c < n; c++) {
        std::memset(g_data.data(), 0, prev_top - kData);
        for (const auto& [a, len] : img_touched) std::memcpy(g_img.data() + (a - kImg), pristine.data() + (a - kImg), len);
        img_touched.clear();
        uint32_t which, nc;
        if (!rd(f, which) || !rd(f, nc)) return 2;
        Mem mm;
        for (uint32_t k = 0; k < nc; k++) {
            uint64_t a;
            uint32_t len;
            if (!rd(f, a) || !rd(f, len)) return 2;
            uint8_t* p = mm.at(a, len);
            if (!p || std::fread(p, 1, len, f) != len) return 2;
            if (a >= kImg) img_touched.push_back({a, len});
        }
        uint64_t top, prm[6], w0;
        uint32_t nl;
        if (!rd(f, top) || std::fread(prm, 8, 6, f) != 6 || !rd(f, w0) || !rd(f, nl)) return 2;
        std::vector<Entry> want(nl);
        for (Entry& e : want) {
            uint32_t nv;
            if (!rd(f, e.id) || !rd(f, nv)) return 2;
            e.v.resize(nv);
            if (nv && std::fread(e.v.data(), 8, nv, f) != nv) return 2;
            if (!rd(f, e.ret)) return 2;
        }
        std::vector<uint8_t> expect(g_data.begin(), g_data.begin() + (top - kData));
        uint32_t nr;
        if (!rd(f, nr)) return 2;
        for (uint32_t k = 0; k < nr; k++) {
            uint64_t a;
            uint32_t len;
            if (!rd(f, a) || !rd(f, len) || std::fread(expect.data() + (a - kData), 1, len, f) != len) return 2;
        }
        Hooks h;
        h.want = &want, h.rec_guest = prm[1], h.mem = &mm;
        bool w0_ok = true;
        if (which == 0) {
            w0_ok = foliage::foliage_gather_gate(mm, prm[0]) == (uint32_t)w0;
        } else {
            uint8_t* cb = mm.at(prm[2], 0x70);
            render::DrawContext ctx;
            ctx.pass_byte = cb[0x39];
            std::memcpy(&ctx.triangle_count, cb + 0x50, 4);
            render::DrawShapeRecord rec;
            rec.ctx = &ctx;
            foliage::mesh_drawer_gather_a(mm, prm[0], rec, ctx, cb[0x64], (uint32_t)prm[3], prm[4], prm[5], h);
            std::memcpy(cb + 0x50, &ctx.triangle_count, 4);
        }
        calls += nl;
        const bool log_ok = h.got == want;
        const bool mem_ok = std::memcmp(g_data.data(), expect.data(), expect.size()) == 0;
        if ((!log_ok || !mem_ok || !w0_ok) && differ++ < 5) {
            std::printf("case %u (%s):%s", c, which ? "drawer" : "gate", w0_ok ? "" : " w0 differs");
            if (!mem_ok)
                for (size_t k = 0, shown = 0; k < expect.size() && shown < 12; k++)
                    if (g_data[k] != expect[k]) std::printf(" +%llx %02x/%02x", (unsigned long long)(kData + k), g_data[k], expect[k]), shown++;
            if (!log_ok) {
                size_t k = 0;
                while (k < h.got.size() && k < want.size() && h.got[k] == want[k]) k++;
                std::printf(" log %zu/%zu, first differ at %zu", h.got.size(), want.size(), k);
                if (k < want.size()) {
                    std::printf(" want id %u [", want[k].id);
                    for (uint64_t x : want[k].v) std::printf(" %llx", (unsigned long long)x);
                    std::printf(" ]");
                }
                if (k < h.got.size()) {
                    std::printf(" got id %u [", h.got[k].id);
                    for (uint64_t x : h.got[k].v) std::printf(" %llx", (unsigned long long)x);
                    std::printf(" ]");
                }
            }
            std::printf("\n");
        }
        prev_top = top;
    }
    std::printf("calls: %u\nfoliage_gather: %u cases, %u differ\n", calls, n, differ);
    return differ ? 1 : 0;
}
