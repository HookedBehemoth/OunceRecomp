// Compares hr/port/env/cube_frame_setup.cpp (env_cube_frame_setup and env_cube_unit_request, with math/mtx34_inverse.cpp) with the engine's
// results from emu.py: every hook call in order with its arguments (F, P1, P2 and the face view as bytes; the stack
// objects' identity as flags) and a crc32 of the whole data region afterwards. The case's bytes are mapped at the
// engine's addresses and used in place. F's pad bytes +0x26a..+0x26f and P's +0xbc.. (not written by the engine) are
// not compared. No other masks.
// Build and run: hr/port/tests/run.sh env_cube_frame_setup [seed]
#include <sys/mman.h>

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "port/env/cube_frame_setup.h"

using namespace hr::port::env;

namespace {

constexpr uintptr_t kData = 0x10000000, kSize = 0x40000, M = 0x10000000, MAT = 0x1000b300;

FILE* fin;
void rd(void* p, size_t n) {
    if (n == 0) return;
    if (std::fread(p, n, 1, fin) != 1) { std::puts("short read"); std::exit(2); }
}
uint32_t rd32() { uint32_t v; rd(&v, 4); return v; }

uint32_t crc32(const uint8_t* p, size_t n) {
    static uint32_t t[256];
    if (!t[1])
        for (uint32_t i = 0; i < 256; i++) {
            uint32_t c = i;
            for (int k = 0; k < 8; k++) c = c & 1 ? 0xedb88320u ^ (c >> 1) : c >> 1;
            t[i] = c;
        }
    uint32_t c = 0xffffffffu;
    for (size_t i = 0; i < n; i++) c = t[(c ^ p[i]) & 0xff] ^ (c >> 8);
    return c ^ 0xffffffffu;
}

std::vector<std::vector<uint32_t>> g_ev;
const Frustum* g_f = nullptr;

uint32_t rel(const void* p) { return static_cast<uint32_t>(reinterpret_cast<uintptr_t>(p) - kData); }
void words(std::vector<uint32_t>& e, const void* p, size_t n) {
    for (size_t i = 0; i < n; i++) { uint32_t w; std::memcpy(&w, static_cast<const uint8_t*>(p) + 4 * i, 4); e.push_back(w); }
}
void fbytes(std::vector<uint32_t>& e, const Frustum& f) {
    words(e, &f, 0x268 / 4);
    const auto* b = reinterpret_cast<const uint8_t*>(&f);
    e.push_back(b[0x268]), e.push_back(b[0x269]);
}
void pbytes(std::vector<uint32_t>& e, const SeadProjection& p) { words(e, &p, 0xbc / 4); }

}  // namespace

namespace hr::port::env {
void env_cube_pool_lock(EnvCubeUnitPool& p) { g_ev.push_back({1, rel(&p)}); }
void env_cube_pool_unlock(EnvCubeUnitPool& p) { g_ev.push_back({12, rel(&p)}); }
void env_cube_entry_sh_update(EnvCubeEntry& e) { g_ev.push_back({2, rel(&e)}); }
void env_cube_scene_view_write(EnvCubeViewArray& v) { g_ev.push_back({3, rel(&v)}); }
void env_cube_system_texture_table_write(EnvCubeViewArray& v, uint32_t a1) { g_ev.push_back({4, rel(&v), a1}); }
void env_cube_frustum_projection(Frustum& f, SeadProjection& p1) {
    g_f = &f;
    std::vector<uint32_t> e{5};
    fbytes(e, f), pbytes(e, p1);
    g_ev.push_back(e);
}
void env_cube_frustum_world(Frustum& f) {
    std::vector<uint32_t> e{6, &f == g_f ? 1u : 0u};
    fbytes(e, f);
    g_ev.push_back(e);
}
void env_cube_gpu_record_set(uint8_t* record, Frustum& f) { g_ev.push_back({7, rel(record), &f == g_f ? 1u : 0u}); }
void env_cube_view_camera_set(EnvCubeViewArray& v, uint32_t index, const float view[3][4], SeadProjection& p2,
                              const float frustum_camera[3][4], const uint64_t* unk_470_source) {
    std::vector<uint32_t> e{8, rel(&v), index, view == frustum_camera ? 1u : 0u,
                            static_cast<uint32_t>(reinterpret_cast<uintptr_t>(unk_470_source))};
    words(e, view, 12);
    pbytes(e, p2);
    g_ev.push_back(e);
}
void env_cube_block_alignment(uint64_t, EnvCubeViewBlock& b) { g_ev.push_back({9, rel(&b)}); }
const void* env_cube_projection_matrix(SeadProjection& p1) {
    std::vector<uint32_t> e{10};
    pbytes(e, p1);
    g_ev.push_back(e);
    return reinterpret_cast<const void*>(MAT);
}
void env_cube_view_pool_write(EnvCubeViewArray& v, uint32_t index, EnvCubeView* view, const void* matrix, Frustum& f,
                              uint32_t a5, uint32_t a6) {
    g_ev.push_back({11, rel(&v), index, rel(view), rel(matrix), &f == g_f ? 1u : 0u, a5, a6});
}
}  // namespace hr::port::env

int main(int argc, char** argv) {
    if (argc < 2) return 2;
    if (mmap(reinterpret_cast<void*>(kData), kSize, PROT_READ | PROT_WRITE,
             MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0) != reinterpret_cast<void*>(kData)) {
        std::puts("mmap failed");
        return 2;
    }
    fin = std::fopen(argv[1], "rb");
    if (!fin) return 2;
    static const uint64_t unk470 = 0;
    const uint32_t n = rd32();
    uint32_t bad = 0, shown = 0, faces = 0;
    for (uint32_t c = 0; c < n; c++) {
        std::memset(reinterpret_cast<void*>(kData), 0, kSize);
        const uint32_t nb = rd32();
        for (uint32_t b = 0; b < nb; b++) {
            const uint32_t addr = rd32(), len = rd32();
            rd(reinterpret_cast<void*>(static_cast<uintptr_t>(addr)), len);
        }
        uint32_t g[4];
        rd(g, 16);
        float face[6][9];
        rd(face, sizeof face);
        std::vector<std::vector<uint32_t>> want(rd32());
        for (auto& e : want) { e.resize(rd32()); rd(e.data(), 4 * e.size()); }
        const uint32_t want_crc = rd32();

        EnvCubeFrameConstants k;
        k.projection_vtable = 0x84c18c70, k.frustum_vtable = 0x84b4a8f8, k.camera_vtable = 0x84c18b30;
        k.rotation = g[0];
        std::memcpy(&k.z_scale, &g[1], 4), std::memcpy(&k.z_offset, &g[2], 4);
        k.depth_mode = g[3];
        // [g_84c9e7d8] (0x83f05210), [g_84c9dee0] (0x83f04fc4), [g_84ca7930] (0x83f1ba58): read from the image below
        static uint32_t img_plane[3], img_id34[12], img_id44[16];
        static bool loaded = false;
        if (!loaded) {
            FILE* im = std::fopen("work/re/oot/export/image.bin", "rb");
            if (!im) { std::puts("no image"); return 2; }
            auto at = [&](uint32_t a, void* p, size_t n_) {
                std::fseek(im, static_cast<long>(a - 0x80000000u), SEEK_SET);
                if (std::fread(p, n_, 1, im) != 1) std::exit(2);
            };
            at(0x83f05210, img_plane, 12), at(0x83f04fc4, img_id34, 48), at(0x83f1ba58, img_id44, 64);
            std::fclose(im);
            loaded = true;
        }
        std::memcpy(k.plane_init, img_plane, 12), std::memcpy(k.identity34, img_id34, 48);
        std::memcpy(k.identity44, img_id44, 64);
        k.unk_470_source = reinterpret_cast<const uint64_t*>(0x83f0e464);
        (void)unk470;
        k.alignment_default = 0x8002a580;
        k.face_table = face;

        g_ev.clear();
        g_f = nullptr;
        env_cube_frame_setup(*reinterpret_cast<EnvCubeManager*>(M), k);
        for (auto& e : g_ev) faces += e[0] == 8;
        const uint32_t crc = crc32(reinterpret_cast<const uint8_t*>(kData), kSize);
        const bool ev_bad = g_ev != want;
        if (ev_bad || crc != want_crc) {
            bad++;
            if (shown++ < 8) {
                std::printf("case %u:%s%s (events port %zu engine %zu)\n", c, ev_bad ? " events" : "",
                            crc != want_crc ? " memory" : "", g_ev.size(), want.size());
                for (size_t i = 0; i < g_ev.size() && i < want.size(); i++) {
                    if (g_ev[i] == want[i]) continue;
                    std::printf("  #%zu kind %u/%u:", i, g_ev[i][0], want[i][0]);
                    for (size_t j = 0, s = 0; j < g_ev[i].size() && j < want[i].size() && s < 6; j++)
                        if (g_ev[i][j] != want[i][j]) std::printf(" [%zu] %x/%x", j, g_ev[i][j], want[i][j]), s++;
                    std::printf("\n");
                    break;
                }
            }
        }
    }
    std::printf("faces: %u\n", faces);
    std::printf("%u cases, %u differ\n", n, bad);
    return bad != 0;
}
