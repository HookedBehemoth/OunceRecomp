// render/draw_shape.h's port against emu.py's runs of draw_shape 0x8008f8e0: the call log and the data region's bytes
// after (the context's +0x3b / +0x5c written back), bitwise. Usage: host <cases.bin> <image.bin>
#include <cstdio>
#include <cstring>
#include <vector>

#include "port/render/draw_shape.h"

using namespace hr::port::render;

namespace {
constexpr uint64_t kImg = 0x80000000, kData = 0x10000000, kDsize = 0x80000;
constexpr uint64_t kStubs = 0x30000000, kSOther = kStubs + 0x30;
std::vector<uint8_t> g_img, g_data(kDsize);

struct Mem final : GuestMemory {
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

struct Hooks final : DrawShapeHooks {
    const std::vector<Entry>* want = nullptr;
    std::vector<Entry> got;
    uint64_t ctx_guest = 0;
    uint64_t push(uint32_t id, std::vector<uint64_t> v) {
        const size_t i = got.size();
        got.push_back({id, std::move(v), 0});
        return want && i < want->size() ? (*want)[i].ret : 0;
    }
    std::vector<uint64_t> rec(const DrawShapeRecord& r) { return {ctx_guest, r.item, r.slot, (uint64_t)r.w2 | (uint64_t)r.w3 << 32}; }
    void set_geometry_mode(uint64_t cmd, uint8_t mode) override { push(2, {cmd, mode}); }
    uint32_t material_bind(DrawContext&, uint64_t item) override { return (uint32_t)push(1, {ctx_guest, item, 0}); }
    void call_slot30(uint64_t, uint64_t self, int32_t k, const DrawShapeRecord& r) override {
        std::vector<uint64_t> v{self, (uint32_t)k};
        for (uint64_t x : rec(r)) v.push_back(x);
        push(6, v);
    }
    uint32_t call_gate20(uint64_t, uint64_t self) override { return (uint32_t)push(5, {self}); }
    void call_slot58(uint64_t, uint64_t self, const DrawShapeRecord& r, uint32_t w2) override {
        std::vector<uint64_t> v{self, w2};
        for (uint64_t x : rec(r)) v.push_back(x);
        push(7, v);
    }
    void call_member(uint64_t fn, uint64_t self, const DrawShapeRecord& r) override {
        std::vector<uint64_t> v{fn, self};
        for (uint64_t x : rec(r)) v.push_back(x);
        push(4, v);
    }
    void call_invoke(uint64_t fn, uint64_t d8, const DrawShapeRecord& r) override {
        std::vector<uint64_t> v{fn == kSOther ? kSOther : fn, d8};
        for (uint64_t x : rec(r)) v.push_back(x);
        push(3, v);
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
    FILE* f = std::fopen(argv[1], "rb");
    if (!f) return 2;
    uint32_t n = 0, differ = 0, calls = 0;
    if (!rd(f, n)) return 2;
    uint64_t prev_top = kData + kDsize;
    for (uint32_t c = 0; c < n; c++) {
        std::memset(g_data.data(), 0, prev_top - kData);
        uint32_t nc;
        if (!rd(f, nc)) return 2;
        Mem mm;
        for (uint32_t k = 0; k < nc; k++) {
            uint64_t a;
            uint32_t len;
            if (!rd(f, a) || !rd(f, len)) return 2;
            uint8_t* p = mm.at(a, len);
            if (!p || std::fread(p, 1, len, f) != len) return 2;
        }
        uint64_t top, prm[5];
        uint32_t nl;
        if (!rd(f, top) || std::fread(prm, 8, 5, f) != 5 || !rd(f, nl)) return 2;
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
        // (the context: its fields from the guest bytes, written back after)
        const uint64_t cg = prm[1];
        uint8_t* cb = mm.at(cg, 0x70);
        DrawContext ctx;
        ctx.view_slot = cb[0x38], ctx.pass_byte = cb[0x39], ctx.geometry_mode = cb[0x3b], ctx.slot_override = cb[0x62];
        std::memcpy(&ctx.flags, cb + 0x5c, 4);
        Hooks h;
        h.want = &want, h.ctx_guest = cg;
        draw_shape(mm, prm[0], ctx, prm[2], (uint32_t)prm[3], (uint32_t)prm[4], h);
        cb[0x3b] = ctx.geometry_mode;
        std::memcpy(cb + 0x5c, &ctx.flags, 4);
        calls += nl;
        const bool log_ok = h.got == want;
        const bool mem_ok = std::memcmp(g_data.data(), expect.data(), expect.size()) == 0;
        if ((!log_ok || !mem_ok) && differ++ < 5) {
            std::printf("case %u:", c);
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
    std::printf("calls: %u\ndraw_shape: %u cases, %u differ\n", calls, n, differ);
    return differ ? 1 : 0;
}
