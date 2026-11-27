// Runs hr/port/shadow/cascade_light_basis.cpp's cascade_light_basis (f_80733620), cascade_light_basis_type2
// (f_8356a8f0) and light_view_look_at (f_80730ec0) and hr/port/math/look_at.cpp's look_at_camera_update (f_807339c0) on the cases emu.py wrote and compares the outputs bitwise (the untouched 0xa5
// fill and the LookAt's unchanged matrix included).
// Build: g++ -std=c++20 -O2 -ffp-contract=off -fno-fast-math -Ihr hr/port/tests/cascade_light_basis/host.cpp
//        hr/port/shadow/cascade_light_basis.cpp hr/port/math/look_at.cpp -o <scratch>/clb
// Run: <scratch>/clb <cases.bin>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "port/math/look_at.h"
#include "port/shadow/cascade_light_basis.h"

using namespace hr::port;

namespace {
template <class T> void rd(FILE* f, T* v, size_t n = 1) {
    if (std::fread(v, sizeof(T), n, f) != n) { std::puts("short read"); std::exit(2); }
}
}  // namespace

int main(int argc, char** argv) {
    if (argc < 2) return 2;
    FILE* f = std::fopen(argv[1], "rb");
    if (!f) return 2;
    uint32_t n;
    rd(f, &n);
    uint32_t bad[2] = {}, count[2] = {};
    for (uint32_t c = 0; c < n; c++) {
        uint32_t kind;
        rd(f, &kind);
        if (kind == 3) {
            float in[9], ev[12], v[12];
            rd(f, in, 9);
            rd(f, ev, 12);
            std::memset(v, 0xa5, sizeof v);
            shadow::light_view_look_at(v, in, in + 3, in + 6);
            count[1]++;
            if (std::memcmp(v, ev, sizeof v) && bad[1]++ < 5) std::printf("light_view_look_at case %u differs\n", c);
        } else if (kind == 0 || kind == 2) {
            shadow::CascadeFitState st;
            rd(f, st.view, 12);
            rd(f, st.proj, 16);
            uint8_t b[3];
            rd(f, b, 3);
            st.fit_type = b[0];
            float cam[12], ev[12], ep[16];
            rd(f, cam, 12);
            rd(f, ev, 12);
            rd(f, ep, 16);
            float ov[12], op[16];
            std::memset(ov, 0xa5, sizeof ov);
            std::memset(op, 0xa5, sizeof op);
            if (kind == 0)
                shadow::cascade_light_basis(st, b[1] ? nullptr : ov, b[2] ? nullptr : op, cam);
            else
                shadow::cascade_light_basis_type2(st, b[1] ? nullptr : ov, b[2] ? nullptr : op,
                                                  reinterpret_cast<uint64_t>(cam + 8));
            count[0]++;
            if (std::memcmp(ov, ev, sizeof ov) || std::memcmp(op, ep, sizeof op)) {
                if (bad[0]++ < 5) {
                    std::printf("basis case %u kind %u differs (fit %u):\n", c, kind, b[0]);
                    for (int i = 0; i < 12; i++) {
                        uint32_t a, e;
                        std::memcpy(&a, &ov[i], 4), std::memcpy(&e, &ev[i], 4);
                        if (a != e) std::printf("  view[%d] %08x engine %08x\n", i, a, e);
                    }
                }
            }
        } else {
            math::LookAtInput in;
            rd(f, in.up, 3);
            rd(f, in.eye, 3);
            rd(f, in.at, 3);
            float v[12], ev[12];
            rd(f, v, 12);
            rd(f, ev, 12);
            math::look_at_camera_update(in, v);
            count[1]++;
            if (std::memcmp(v, ev, sizeof v)) {
                if (bad[1]++ < 5) {
                    std::printf("look_at case %u differs:\n", c);
                    for (int i = 0; i < 12; i++) {
                        uint32_t a, e;
                        std::memcpy(&a, &v[i], 4), std::memcpy(&e, &ev[i], 4);
                        if (a != e) std::printf("  view[%d] %08x engine %08x\n", i, a, e);
                    }
                }
            }
        }
    }
    std::printf("bases %u cases, %u differ; look_at / light_view_look_at %u cases, %u differ\n", count[0], bad[0], count[1], bad[1]);
    return bad[0] + bad[1] != 0;
}
