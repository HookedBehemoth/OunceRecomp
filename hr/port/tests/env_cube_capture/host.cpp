// render/env_cube_capture.h's ports against emu.py's runs of the engine's env cube capture: the call log (every
// callee with its arguments) and the data region's bytes after, bitwise. Usage: host <cases.bin> <image.bin>
#include <cstdio>
#include <cstring>
#include <vector>

#include "port/a64.h"
#include "port/render/env_cube_capture.h"

using namespace hr::port;
using namespace hr::port::render;

namespace {
constexpr uint64_t kImg = 0x80000000, kData = 0x10000000, kDsize = 0x80000;
constexpr uint64_t kSQuery = 0x30000010, kSListen = 0x30000020, kSEndl = 0x30000030, kSTvcall = 0x30000040, kSCamupd = 0x30000050;
uint8_t kPattern[0x74];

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

void addq(std::vector<uint64_t>& v, const void* p, size_t n) {
    uint8_t b[0x100] = {};
    std::memcpy(b, p, n);
    for (size_t k = 0; k < (n + 7) / 8; k++) {
        uint64_t x;
        std::memcpy(&x, b + 8 * k, 8);
        v.push_back(x);
    }
}

struct Hooks final : EnvCubeHooks {
    const std::vector<Entry>* want = nullptr;
    std::vector<Entry> got;
    uint64_t push(uint32_t id, std::vector<uint64_t> v) {
        const size_t i = got.size();
        got.push_back({id, std::move(v), 0});
        return want && i < want->size() ? (*want)[i].ret : 0;
    }
    uint64_t gate_query(uint64_t fn, uint64_t o, uint64_t a) override { return push(1, {fn, o, a}); }
    void cubemap_filter(uint64_t e) override { push(2, {e}); }
    void entry_release(uint64_t e) override { push(3, {e, 0}); }
    void cluster_dispatch(uint64_t c) override { push(4, {c}); }
    void clear(uint64_t t, uint32_t w3, uint64_t x4, const EnvCubeViewport& vp, uint32_t depth) override {
        std::vector<uint64_t> v{t, 0, w3, x4, 0, 1, depth};
        uint8_t b[0x24];
        std::memcpy(b, &vp.vtable, 8), std::memcpy(b + 8, &vp.x0, 4), std::memcpy(b + 0xc, &vp.y0, 4), std::memcpy(b + 0x10, &vp.x1, 4);
        std::memcpy(b + 0x14, &vp.y1, 4), std::memcpy(b + 0x18, &vp.mode, 4), std::memcpy(b + 0x1c, &vp.depth_near, 4), std::memcpy(b + 0x20, &vp.depth_far, 4);
        addq(v, b, 0x24);
        push(5, v);
    }
    uint32_t listener(uint64_t o, uint64_t fn, const EnvCubeListenerInfo& i) override {
        return (uint32_t)push(6, {o, fn, i.manager, i.target, i.key_object, i.entry, i.flags, i.face, i.index, i.phase});
    }
    void key_draw(uint64_t o, const EnvCubeKeyArgs& a) override {
        uint8_t b[0xdc] = {};
        std::memcpy(b, a.setup, 0x88), std::memcpy(b + 0x88, &a.viewport_vtable, 8), std::memcpy(b + 0x90, a.s90, 0x10);
        std::memcpy(b + 0xa0, &a.a0, 8), std::memcpy(b + 0xa8, &a.a8, 4), std::memcpy(b + 0xb0, a.b0, 0x10);
        std::memcpy(b + 0xc0, &a.key, 8), std::memcpy(b + 0xc8, &a.c8, 8), std::memcpy(b + 0xd0, &a.d0, 8), std::memcpy(b + 0xd8, &a.d8, 4);
        std::vector<uint64_t> v{o};
        addq(v, b, 0xdc);
        push(7, v);
    }
    void end_listener(uint64_t o, uint64_t fn, uint64_t t, uint32_t f) override { push(8, {o, fn, t, f}); }
    void end_target(uint64_t t) override { push(9, {t, 1}); }
    void barrier(uint32_t b) override { push(10, {b}); }
    void dta_free(uint64_t d, uint64_t b) override { push(11, {d, b}); }
    void target_vcall(uint64_t o, uint64_t fn, uint64_t a) override { push(12, {o, fn, a}); }
    void depth_target(uint64_t s, uint32_t k, const uint8_t d[0x3c]) override {
        std::vector<uint64_t> v{s, k};
        addq(v, d, 0x34);
        push(13, v);
    }
    void cube_clear_array(uint64_t o, uint64_t t, uint32_t lv, uint32_t first) override { push(14, {o, t, 6, lv, first, 0, 0, 0}); }
    void cube_clear(uint64_t t, uint32_t layer) override {
        const uint32_t c[4] = {0, 0, 0, 0x3f800000u};
        std::vector<uint64_t> v{t, layer};
        addq(v, c, 0x10);
        push(15, v);
    }
    void camera_update(uint64_t c, uint64_t fn) override { push(16, {c, fn, c + 8}); }
    void depth_alloc(uint64_t t, uint32_t w2) override { push(17, {t, w2, 1}); }
    void cube_face_array(uint64_t t, uint32_t w2, uint32_t f, uint32_t a2) override { push(18, {t, w2, f, a2}); }
    void cube_face(uint64_t t, uint32_t f, uint32_t a2) override { push(19, {t, f, a2}); }
    void viewport_scissor(uint64_t vp, uint64_t t) override { push(20, {vp, t}); }
    void draw_state(const EnvCubeDrawState& s) override {
        uint8_t b[0x74];
        std::memcpy(b, kPattern, 0x74);
        std::memcpy(b, &s.h00, 2);
        uint32_t w;
        std::memcpy(&w, b + 4, 4), w |= s.w04_or, std::memcpy(b + 4, &w, 4);
        if (s.blend) {
            const uint16_t h = 0x505;
            std::memcpy(b + 0x28, &h, 2), b[0x2a] = b[0x2b] = s.blend_value;
        }
        b[0x64] = s.b64, b[0x65] = s.b65;
        std::vector<uint64_t> v;
        addq(v, b, 0x74);
        push(21, v);
    }
    void program_bind(uint64_t p) override { push(22, {p}); }
    void bind_matrix44(uint64_t p, const float m[4][4]) override {
        std::vector<uint64_t> v{p, 0};
        addq(v, m, 0x40);
        push(23, v);
    }
    void bind_matrix34(uint64_t p, const float m[3][4]) override {
        std::vector<uint64_t> v{p, 1};
        addq(v, m, 0x30);
        push(24, v);
    }
    void bind_float(uint64_t p, uint32_t s, uint32_t x) override { push(25, {p, s, x}); }
    void vertex_array(uint64_t a) override { push(26, {a}), push(27, {a}); }
    void bind_vec4(uint64_t p, const uint32_t x[4]) override {
        std::vector<uint64_t> v{p, 2};
        addq(v, x, 0x10);
        push(28, v);
    }
    void bind_block(uint64_t p, uint64_t b) override { push(29, {p, 5, b}); }
    void bind_flag(uint64_t p, uint32_t f) override { push(30, {p, 7, f}); }
    void program_lock(uint64_t p) override { push(31, {p + 0x14, p}); }
    void texture_bind(uint64_t d, uint32_t s) override { push(32, {d + 0xec, d}), push(33, {s, d + 0x68, d + 0xf2}); }
    void program_flush(uint64_t p) override { push(34, {p}); }
    void mesh_draw(uint64_t m, uint32_t n) override { push(35, {m, n, 1}); }
};

template <class T> bool rd(FILE* f, T& v) { return std::fread(&v, sizeof v, 1, f) == 1; }
}  // namespace

int main(int argc, char** argv) {
    (void)kSQuery, (void)kSListen, (void)kSEndl, (void)kSTvcall, (void)kSCamupd;
    for (int i = 0; i < 0x74; i++) kPattern[i] = (uint8_t)(i * 37 + 11);
    FILE* fi = std::fopen(argv[2], "rb");
    if (!fi) return 2;
    std::fseek(fi, 0, SEEK_END);
    g_img.resize((size_t)std::ftell(fi));
    std::fseek(fi, 0, SEEK_SET);
    if (std::fread(g_img.data(), 1, g_img.size(), fi) != g_img.size()) return 2;
    std::fclose(fi);
    FILE* f = std::fopen(argv[1], "rb");
    if (!f) return 2;
    uint32_t n = 0, differ = 0;
    if (!rd(f, n)) return 2;
    uint64_t prev_top = kData + kDsize;
    uint32_t calls = 0;
    for (uint32_t c = 0; c < n; c++) {
        std::memset(g_data.data(), 0, prev_top - kData);
        uint32_t nc;
        if (!rd(f, nc)) return 2;
        for (uint32_t k = 0; k < nc; k++) {
            uint64_t a;
            uint32_t len;
            if (!rd(f, a) || !rd(f, len)) return 2;
            Mem mm;
            uint8_t* p = mm.at(a, len);
            if (!p || std::fread(p, 1, len, f) != len) return 2;
        }
        uint64_t top, prm[6];
        uint32_t kind, nl;
        if (!rd(f, top) || !rd(f, kind) || std::fread(prm, 8, 6, f) != 6 || !rd(f, nl)) return 2;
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
        Mem m;
        Hooks h;
        h.want = &want;
        switch (kind) {
        case 0: env_cube_capture_gate(m, prm[0], prm[1], h); break;
        case 1: env_cube_capture(m, prm[0], prm[1], h); break;
        case 2: env_cube_capture_face(m, prm[0], prm[1], (uint32_t)prm[2], (uint32_t)prm[3], h); break;
        case 3: env_cube_face_end(m, prm[0], h); break;
        case 4: env_cube_camera(m, prm[0], (uint32_t)prm[1], h); break;
        default: {
            float pm[4][4], vw[3][4];
            std::memcpy(pm, m.at(prm[2], 0x40), 0x40), std::memcpy(vw, m.at(prm[3], 0x30), 0x30);
            int32_t cache;
            std::memcpy(&cache, m.at(prm[4], 4), 4);
            bake_lights_draw(m, f32_from_bits((uint32_t)prm[0]), prm[1], pm, vw, cache, h);
            std::memcpy(m.at(prm[4], 4), &cache, 4);
        }
        }
        calls += nl;
        const bool log_ok = h.got == want;
        const bool mem_ok = std::memcmp(g_data.data(), expect.data(), expect.size()) == 0;
        if ((!log_ok || !mem_ok) && differ++ < 5) {
            std::printf("case %u kind %u:", c, kind);
            if (!mem_ok)
                for (size_t k = 0, shown = 0; k < expect.size() && shown < 12; k++)
                    if (g_data[k] != expect[k]) std::printf(" +%llx %02x/%02x", (unsigned long long)(kData + k), g_data[k], expect[k]), shown++;
            if (!log_ok) {
                size_t k = 0;
                while (k < h.got.size() && k < want.size() && h.got[k] == want[k]) k++;
                std::printf(" log %zu/%zu, first differ at %zu:", h.got.size(), want.size(), k);
                if (k < h.got.size()) {
                    std::printf(" got id %u [", h.got[k].id);
                    for (uint64_t x : h.got[k].v) std::printf(" %llx", (unsigned long long)x);
                    std::printf(" ]");
                }
                if (k < want.size()) {
                    std::printf(" want id %u [", want[k].id);
                    for (uint64_t x : want[k].v) std::printf(" %llx", (unsigned long long)x);
                    std::printf(" ]");
                }
            }
            std::printf("\n");
        }
        prev_top = top;
    }
    std::printf("calls: %u\nenv_cube_capture: %u cases, %u differ\n", calls, n, differ);
    return differ ? 1 : 0;
}
