// The libs/ variant of host.cpp: gsys::SunShadowModule::BindCascadeCameras (libs/src/gsys/gsys_SunShadowCameras.cpp)
// and sead::DirectProjection::SetDirectMatrix (mtx, flip) (libs/src/sead/sead_Projection.cpp) on the case's bytes
// mapped at the engine's addresses: the module, sun shadows, records, camera and projection slots and the pipeline
// are the libs engine-layout types used in place (the camera slots take the virtual table of a logging
// sead::DirectCamera, as the engine's take a stub's). The hooks the engine logs are the host's definitions:
// SunShadow::FitCascades (libs/src/gsys/gsys_SunShadow.cpp, not linked), the cameras' doUpdateMatrix and
// SetCameraView. Every hook call in order with its arguments and every output compared bitwise (copies and sign
// flips only). No masks.
// Build and run: LIBS=1 hr/port/tests/run.sh cascade_cameras_bind [seed]
#include <sys/mman.h>

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "gsys/gsys_SunShadow.h"
#include "gsys/gsys_View.h"

namespace {

constexpr uintptr_t kData = 0x10000000, kDataSize = 0x20000;
constexpr uintptr_t A = 0x10000000, F = 0x10003000, CAMS = 0x10008000;
constexpr uintptr_t PROJS = 0x1000e000, PIPE = 0x1001b000, P2 = 0x1001b400, M2 = 0x1001b500;
constexpr uint32_t kCams = 200;
constexpr uintptr_t kUnk470 = 0x83f0e464;

FILE* fin;
void rd(void* p, size_t n) {
    if (std::fread(p, n, 1, fin) != 1) { std::puts("short read"); std::exit(2); }
}
uint32_t rd32() { uint32_t v; rd(&v, 4); return v; }
template <class T> T at(uintptr_t a) { T v; std::memcpy(&v, reinterpret_cast<const void*>(a), sizeof v); return v; }

std::vector<std::vector<uint32_t>> g_ev;

uint32_t off(const void* p) { return static_cast<uint32_t>(reinterpret_cast<uintptr_t>(p) - kData); }

/// The cascade cameras' class here: its doUpdateMatrix logged (the engine's stub does nothing)
struct LogCamera : sead::DirectCamera {
    void doUpdateMatrix(nn::util::MatrixRowMajor4x3f* pDst) const override {
        g_ev.push_back({2, off(this), static_cast<uint32_t>(reinterpret_cast<uintptr_t>(pDst) - reinterpret_cast<uintptr_t>(this))});
    }
};

}  // namespace

namespace gsys {
void SunShadow::FitCascades() { g_ev.push_back({1, static_cast<uint32_t>(reinterpret_cast<uintptr_t>(this) - F)}); }
void SetCameraView(SunShadowViewElement& element, u32 index, const nn::util::MatrixRowMajor4x3f& view,
                      sead::Projection& projection, const nn::util::MatrixRowMajor4x3f& cullView, const u64* pUserData) {
    g_ev.push_back({3, static_cast<uint32_t>(reinterpret_cast<uintptr_t>(&element) - PIPE), index, off(&view),
                    off(&projection), off(&cullView), static_cast<uint32_t>(reinterpret_cast<uintptr_t>(pUserData))});
}
const u64* GetCameraViewUserData() { return reinterpret_cast<const u64*>(kUnk470); }
}  // namespace gsys

int main(int argc, char** argv) {
    if (argc < 2) return 2;
    if (mmap(reinterpret_cast<void*>(kData), kDataSize, PROT_READ | PROT_WRITE,
             MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0) != reinterpret_cast<void*>(kData)) {
        std::puts("mmap failed");
        return 2;
    }
    fin = std::fopen(argv[1], "rb");
    if (!fin) return 2;
    uint64_t camera_vtable = 0;
    {
        const LogCamera c;
        std::memcpy(&camera_vtable, static_cast<const void*>(&c), 8);
    }
    const uint32_t n = rd32();
    uint32_t bad = 0, shown = 0;
    for (uint32_t c = 0; c < n; c++) {
        std::memset(reinterpret_cast<void*>(kData), 0, kDataSize);
        const uint32_t nb = rd32();
        for (uint32_t b = 0; b < nb; b++) {
            const uint32_t addr = rd32(), len = rd32();
            rd(reinterpret_cast<void*>(static_cast<uintptr_t>(addr)), len);
        }
        const int32_t rot = static_cast<int32_t>(rd32());
        std::vector<std::vector<uint32_t>> want(rd32());
        for (auto& e : want) { e.resize(rd32()); rd(e.data(), 4 * e.size()); }
        std::vector<uint32_t> want_out(rd32());
        rd(want_out.data(), 4 * want_out.size());

        for (uint32_t i = 0; i < kCams; i++) std::memcpy(reinterpret_cast<void*>(CAMS + 0x68 * i), &camera_vtable, 8);
        g_ev.clear();
        reinterpret_cast<gsys::SunShadowModule*>(A)->BindCascadeCameras(*reinterpret_cast<gsys::SunShadowViewElement*>(PIPE));
        nn::util::MatrixRowMajor4x4f m2;
        std::memcpy(&m2, reinterpret_cast<void*>(M2), 64);
        reinterpret_cast<sead::DirectProjection*>(P2)->SetDirectMatrix(m2, rot);

        std::vector<uint32_t> out;
        for (uint32_t i = 0; i < kCams; i++)
            for (int j = 0; j < 12; j++) out.push_back(at<uint32_t>(CAMS + 0x68 * i + 0x38 + 4 * j));
        auto proj = [&](uintptr_t b) {
            for (int j = 0; j < 16; j++) out.push_back(at<uint32_t>(b + 0x98 + 4 * j));
            out.push_back(at<uint8_t>(b + 8)), out.push_back(at<uint8_t>(b + 0xf0));
        };
        for (uint32_t i = 0; i < kCams; i++) proj(PROJS + 0xf8 * i);
        proj(P2);

        const bool ev_bad = g_ev != want, out_bad = out != want_out;
        if (ev_bad || out_bad) {
            bad++;
            if (shown++ < 8) {
                std::printf("case %u:%s%s\n", c, ev_bad ? " events" : "", out_bad ? " outputs" : "");
                if (ev_bad) {
                    std::printf("  events libs %zu engine %zu\n", g_ev.size(), want.size());
                    for (size_t i = 0; i < g_ev.size() || i < want.size(); i++) {
                        if (i < g_ev.size() && i < want.size() && g_ev[i] == want[i]) continue;
                        std::printf("  #%zu port:", i);
                        if (i < g_ev.size()) for (uint32_t x : g_ev[i]) std::printf(" %x", x);
                        std::printf("\n  #%zu engine:", i);
                        if (i < want.size()) for (uint32_t x : want[i]) std::printf(" %x", x);
                        std::printf("\n");
                        break;
                    }
                }
                if (out_bad)
                    for (size_t i = 0, k = 0; i < out.size() && i < want_out.size() && k < 8; i++)
                        if (out[i] != want_out[i]) std::printf("  out[%zu] libs %08x engine %08x\n", i, out[i], want_out[i]), k++;
            }
        }
    }
    std::printf("%u cases, %u differ\n", n, bad);
    return bad != 0;
}
