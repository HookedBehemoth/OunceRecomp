// render/pass_key_draw.h's port against emu.py's runs of pass_key_draw 0x8028a2a0: the call log and the data region's
// bytes after, bitwise. Usage: host <cases.bin> <image.bin>
#include <cstdio>
#include <cstring>
#include <vector>

#include "port/render/pass_key_draw.h"

using namespace hr::port::render;

namespace {
constexpr uint64_t kImg = 0x80000000, kData = 0x10000000, kDsize = 0x80000;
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

struct Hooks final : KeyDrawHooks {
    const std::vector<Entry>* want = nullptr;
    std::vector<Entry> got;
    uint64_t push(uint32_t id, std::vector<uint64_t> v) {
        const size_t i = got.size();
        got.push_back({id, std::move(v), 0});
        return want && i < want->size() ? (*want)[i].ret : 0;
    }
    uint32_t observer_enabled(uint64_t fn, uint64_t obs) override { return (uint32_t)push(1, {fn, obs}); }
    void observer_notify(uint64_t fn, uint64_t obs, const KeyDrawEvent& e) override {
        push(2, {fn, obs, e.holder, (uint64_t)(uint32_t)e.kind | (uint64_t)(uint32_t)e.pass_kind << 32, e.zero_10, e.zero_18, e.owner, e.owner_2});
    }
    void call_commands(uint64_t cmd, int32_t n, const uint64_t* hs) override {
        std::vector<uint64_t> v{cmd, (uint64_t)(uint32_t)n};
        for (int32_t i = 0; i < n; i++) v.push_back(hs[i]);
        push(3, v);
    }
    void draw_inline(uint64_t q, uint64_t holder, uint64_t k, uint64_t o, uint64_t range, uint64_t out, uint64_t u) override {
        push(4, {q, holder, k, o, range, 0, out, u});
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
        uint64_t top, prm[3];
        uint32_t nl;
        if (!rd(f, top) || std::fread(prm, 8, 3, f) != 3 || !rd(f, nl)) return 2;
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
        h.want = &want;
        pass_key_draw(mm, prm[0], prm[1], prm[2], h);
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
                if (k < want.size()) std::printf(" (want id %u)", want[k].id);
            }
            std::printf("\n");
        }
        prev_top = top;
    }
    std::printf("calls: %u\npass_key_draw: %u cases, %u differ\n", calls, n, differ);
    return differ ? 1 : 0;
}
