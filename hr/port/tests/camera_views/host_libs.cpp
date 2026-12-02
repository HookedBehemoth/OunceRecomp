// Compares gsys::UpdateMainCameraViews and gsys::SetCameraView (libs/src/gsys/gsys_CameraViews.cpp, with sead's frustum and
// projection) with the engine's view_main_records_set 0x8035a240 and view_camera_set 0x8035a410 from emu.py: the four
// view records and the projections afterwards (flags and integers exactly, floats with libs_compare's tolerance) and the
// cluster's frame begin.
// The frustum's and the cull volume's planes come from cross products that cancel: their words, and the world box's, may
// also differ within 2^-19 * far / near (and for distances times the scene's size). An orthographic frustum's corners
// cancel too: within 1e-6 of the scene's size. Those cases are counted as planes.
// Set apart: a case whose camera has a row of zeros (singular): the world planes are then 0 / 0.
// Build and run: LIBS=1 hr/port/tests/run.sh camera_views [seed]
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <vector>

#include "agl/agl_ViewFrustumCluster.h"
#include "gsys/gsys_Env.h"
#include "gsys/gsys_SunShadow.h"
#include "gsys/gsys_View.h"
#include "port/tests/libs_compare.h"

namespace {

FILE* fin;
void rd(void* p, size_t n) {
    if (std::fread(p, 1, n, fin) != n) std::puts("short read"), std::exit(2);
}
uint32_t word(const uint8_t* p, size_t off) {
    uint32_t w;
    std::memcpy(&w, p + off, 4);
    return w;
}
float num(const uint8_t* p, size_t off) { return std::bit_cast<float>(word(p, off)); }

struct Frame {
    agl::ViewFrustumCluster* pCluster;
    const sead::Frustum* pFrustum;
};
std::vector<Frame> g_frames;
uint32_t g_mode;
sead::Camera* g_camera;
sead::Projection* g_projection;

/// One projection of the case, of either class
struct CaseProjection {
    uint32_t kind;
    sead::PerspectiveProjection perspective;
    sead::OrthoProjection ortho;

    sead::Projection& Get() { return kind ? static_cast<sead::Projection&>(ortho) : perspective; }
    void Load(const uint8_t* b) {
        if (kind) std::memcpy(reinterpret_cast<uint8_t*>(&ortho) + 8, b + 8, sizeof ortho - 8);
        else std::memcpy(reinterpret_cast<uint8_t*>(&perspective) + 8, b + 8, sizeof perspective - 8);
    }
    void Store(uint8_t* b) const {
        if (kind) std::memcpy(b + 8, reinterpret_cast<const uint8_t*>(&ortho) + 8, sizeof ortho - 8);
        else std::memcpy(b + 8, reinterpret_cast<const uint8_t*>(&perspective) + 8, sizeof perspective - 8);
    }
};

sead::DirectCamera camera_of(const float* m) {
    sead::DirectCamera c;
    nn::util::MatrixRowMajor4x3f v;
    std::memcpy(&v, m, sizeof v);
    c.setByMatrix(v);
    c.updateViewMatrix();
    return c;
}

/// 0 equal, 1 within tolerance, 2 within the planes' bound, 3 beyond
int compare_view(const uint8_t* got, const uint8_t* want, size_t* at) {
    const uint8_t* F = want + 0x60;
    const float ratio = std::fabs(num(F, 0x1cc) / num(F, 0x1c8));
    float extent = std::fabs(num(F, 0x1cc));
    for (size_t o = 0x250; o < 0x268; o += 4) extent = std::fmax(extent, std::fabs(num(F, o)));
    for (size_t o : {size_t(0xe4), size_t(0xf4), size_t(0x104)}) extent = std::fmax(extent, std::fabs(num(F, o)));
    const float bound = std::fmax(1e-4f, ratio / (1 << 19));
    int r = 0;
    for (size_t o = 0; o < 0x480; o += 4) {
        const uint32_t a = word(got, o), b = word(want, o);
        if (a == b) continue;
        const bool flag = o == 0x60 + 0x268 || o == 0x3d0 || o == 0x3d4 || o >= 0x468 || !(o < 0x60 || (o >= 0x68 && o < 0x2c8) || (o >= 0x2f0 && o < 0x3d0));   // (no float)
        if (!flag && libs_compare::near(a, b)) {
            r = std::max(r, 1);
            continue;
        }
        const size_t f = o - 0x60;
        const bool side = o >= 0x68 && o < 0xa8, world = o >= 0x60 + 0x1f0 && o < 0x60 + 0x250;
        const bool volume = o >= 0x310 && o < 0x3d0;
        const bool box = (o >= 0x60 + 0x250 && o < 0x60 + 0x268) || (o >= 0x2f0 && o < 0x310);
        const bool position = o == 0x3c || o == 0x4c || o == 0x5c || f == 0xe4 || f == 0xf4 || f == 0x104;
        const bool distance = (side && (o - 0x68) % 16 == 12) || (world && (f - 0x1f0) % 16 == 12) ||
                              (volume && (o - 0x310) % 32 == 16);
        const float d = std::fabs(std::bit_cast<float>(a) - std::bit_cast<float>(b));
        const bool corner = f >= 0x48 && f < 0xa8;
        const float limit = corner ? 1e-6f * extent : box || position ? 1e-4f * extent : side || world || volume ? bound * (distance ? extent : 1.0f) : 0.0f;
        if (!flag && d <= limit) {
            r = std::max(r, 2);
            continue;
        }
        *at = o;
        return 3;
    }
    return r;
}

}  // namespace

namespace agl {
void BeginViewFrustumClusterFrame(ViewFrustumCluster& cluster, const sead::Frustum& frustum) {
    g_frames.push_back({&cluster, &frustum});
}
}  // namespace agl
namespace gsys {
u32 GetGraphicsDepthMode() { return g_mode; }
const sead::Camera& GetDefaultCamera() { return *g_camera; }
sead::Projection& GetDefaultProjection() { return *g_projection; }
}  // namespace gsys

int main(int argc, char** argv) {
    if (argc < 2 || !(fin = std::fopen(argv[1], "rb"))) return 2;
    uint32_t n, bad = 0, inexact = 0, planes = 0, singular = 0;
    rd(&n, 4);
    for (uint32_t c = 0; c < n; c++) {
        struct {
            uint32_t kind, index, arg, viewCount, flags, hasCamera, hasProjection, hasAttachment, mode;
        } k;
        uint64_t user;
        float cams[4][12];
        CaseProjection proj[3];
        uint8_t projBytes[3][0xf0], projWant[3][0xf0];
        std::vector<uint8_t> before(4 * 0x480), want(4 * 0x480);
        rd(&k, sizeof k), rd(&user, 8), rd(cams, sizeof cams);
        for (int i = 0; i < 3; i++) rd(&proj[i].kind, 4), rd(projBytes[i], 0xf0), proj[i].Load(projBytes[i]);
        rd(before.data(), before.size()), rd(want.data(), want.size()), rd(projWant, sizeof projWant);
        uint32_t frames;
        rd(&frames, 4);
        std::vector<uint32_t> frameWords(2 * frames);
        rd(frameWords.data(), 8 * frames);

        auto views = std::make_unique<agl::ViewCamera[]>(4);
        std::memcpy(static_cast<void*>(views.get()), before.data(), before.size());
        sead::DirectCamera main = camera_of(cams[0]), fallback = camera_of(cams[1]);
        gsys::ViewCameraAttachment attachment;
        std::memcpy(&attachment.view, cams[2], 0x30);
        attachment.pProjection = &proj[2].Get();
        auto holder = std::make_unique<gsys::ViewCameraHolder>();
        holder->pCamera = k.hasCamera ? &main : nullptr;
        holder->pProjection = k.hasProjection ? &proj[0].Get() : nullptr;
        holder->flags = static_cast<u16>(k.flags);
        holder->pAttachment = k.hasAttachment ? &attachment : nullptr;
        auto element = std::make_unique<gsys::RmViewRecord>();
        element->cameraCount = k.viewCount;
        element->pCameras = views.get();
        element->pCameraHolder = holder.get();
        g_camera = &fallback, g_projection = &proj[1].Get(), g_mode = k.mode;
        g_frames.clear();
        // (only its address is used)
        alignas(16) static uint8_t clusterStorage[sizeof(agl::ViewFrustumCluster)];
        auto* pCluster = reinterpret_cast<agl::ViewFrustumCluster*>(clusterStorage);
        if (k.kind == 0) {
            gsys::UpdateMainCameraViews(*element, (k.arg & 1) != 0, *pCluster, &user);
        } else {
            nn::util::MatrixRowMajor4x3f cull;
            std::memcpy(&cull, cams[3], 0x30);
            gsys::SetCameraView(*element, k.index, main.getViewMatrix(), proj[0].Get(), cull, &user);
        }

        int r = 0;
        size_t at = 0, atView = 0;
        for (int v = 0; v < 4 && r < 3; v++) {
            r = std::max(r, compare_view(reinterpret_cast<const uint8_t*>(&views[v]), want.data() + 0x480 * v, &at));
            atView = static_cast<size_t>(v);
        }
        for (int i = 0; i < 3; i++) {
            proj[i].Store(projBytes[i]);
            for (size_t o = 8; o < 0xf0; o += 4) {
                const uint32_t a = word(projBytes[i], o), b = word(projWant[i], o);
                if (a != b && (o == 8 || o == 0x8c || !libs_compare::near(a, b))) r = 3, at = 0x1000 + o;
            }
        }
        if (g_frames.size() != frames) r = 3, at = 0x2000;
        for (uint32_t i = 0; i < frames && r < 3; i++)
            if (g_frames[i].pCluster != pCluster || frameWords[2 * i] != 0x3160 || frameWords[2 * i + 1] != 0x60 ||
                g_frames[i].pFrustum != &views[0].frustum)
                r = 3, at = 0x2001;
        bool zeroRow = false;
        for (const auto& m : cams)
            for (int row = 0; row < 3; row++) zeroRow |= m[4 * row] == 0 && m[4 * row + 1] == 0 && m[4 * row + 2] == 0;
        if (r == 3 && zeroRow) {
            singular++;
            continue;
        }
        inexact += r > 0, planes += r == 2;
        if (r == 3 && bad++ < 8) {
            std::printf("case %u kind %u: view %zu +%zx", c, k.kind, atView, at);
            if (at < 0x480) std::printf(" %g / %g (%x / %x)", num(reinterpret_cast<const uint8_t*>(&views[atView]), at), num(want.data() + 0x480 * atView, at), word(reinterpret_cast<const uint8_t*>(&views[atView]), at), word(want.data() + 0x480 * atView, at));
            std::puts("");
        }
    }
    std::printf("planes within their bound: %u; set apart: %u singular cameras\n", planes, singular);
    libs_compare::summary(n - singular, bad, inexact);
    return bad != 0;
}
