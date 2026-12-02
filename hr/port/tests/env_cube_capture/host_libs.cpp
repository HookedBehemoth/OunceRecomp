// The libs/ variant of host.cpp: compares gsys's env cube capture (libs/src/gsys/gsys_EnvCubeCapture.cpp: the gate,
// the capture, a face, the face end, the camera and the bake lights) with the engine's from emu.py: the call log and
// the data region's bytes after. The data region and the image are mapped at the engine's addresses and used in place;
// the globals are read through the image's GOT entries as emu.py set them. The engine functions gsys declares are
// defined here as logging stubs that log what emu.py's stubs log (gsys::DrawPassByKey is one of them: the key K as
// built; DrawState's constructor writes emu.py's pattern). The job holder is a host one whose command buffer backend
// logs the barrier. Words compare with libs_compare's tolerance (the entry's projection: sin / cos / tan of pi / 4 as
// sead computes them; the bake lights' projection matrix).
// Degenerate inputs, counted apart when they differ: a texture format byte past the format table (the engine reads
// the bytes after the table; tera's table ends there), NaN target sizes (the viewport bounds' max of NaN and 0).
// Build and run: LIBS=1 hr/port/tests/run.sh env_cube_capture [seed]
#include <fcntl.h>
#include <sys/mman.h>
#include <unistd.h>

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <vector>

#include "gsys/gsys_EnvCubeCapture.h"
#include "agl/agl_ViewFrustumCluster.h"
#include "gsys/gsys_PassKeyDraw.h"
#include "port/tests/libs_compare.h"
#include "tera/tera_Node.h"

namespace {
constexpr uint64_t kImg = 0x80000000, kData = 0x10000000, kDsize = 0x80000;
uint8_t* const g_data = reinterpret_cast<uint8_t*>(kData);
uint8_t kPattern[0x74];

struct Entry {
    uint32_t id;
    std::vector<uint64_t> v;
    uint64_t ret;
};
const std::vector<Entry>* g_want;
std::vector<Entry> g_got;
uint64_t push(uint32_t id, std::vector<uint64_t> v) {
    const size_t i = g_got.size();
    g_got.push_back({id, std::move(v), 0});
    return i < g_want->size() ? (*g_want)[i].ret : 0;
}
uint64_t A(const void* p) { return reinterpret_cast<uint64_t>(p); }
uint64_t q(uint64_t a) { uint64_t v; std::memcpy(&v, reinterpret_cast<const void*>(a), 8); return v; }
uint32_t fbits(f32 f) { uint32_t u; std::memcpy(&u, &f, 4); return u; }
void addq(std::vector<uint64_t>& v, const void* p, size_t n) {
    uint8_t b[0x100] = {};
    std::memcpy(b, p, n);
    for (size_t k = 0; k < (n + 7) / 8; k++) {
        uint64_t x;
        std::memcpy(&x, b + 8 * k, 8);
        v.push_back(x);
    }
}

class Backend final : public nn::gfx::CommandBufferBackend {
public:
    void Barrier(void*, u32 bits) override { push(10, {bits}); }
    void BindBlendState(void*, const nn::gfx::BlendTargetState*) override {}
    void BindChannelMaskState(void*, const void*) override {}
    void BindColorState(void*, const void*) override {}
    void SetBlendColor(void*, const f32*) override {}
    void BindDepthStencilState(void*, const void*) override {}
    void SetStencilValueMask(void*, u32, u32) override {}
    void SetStencilMask(void*, u32, u32) override {}
    void SetStencilRef(void*, u32, u32) override {}
    void SetDepthBounds(void*, bool, f32, f32) override {}
    void BindPolygonState(void*, const void*) override {}
    void SetPolygonOffsetClamp(void*, f32, f32, f32) override {}
    void BindMultisampleState(void*, const void*) override {}
    void SetSampleMask(void*, u32) override {}
    void SetDepthClamp(void*, bool) override {}
    void SetRasterizerDiscard(void*, bool) override {}
    void SetConservativeRasterEnable(void*, bool) override {}
    void BindProgram(void*, const void*, u32) override {}
    void BindVertexAttribState(void*, s32, const void*) override {}
    void BindVertexStreamState(void*, s32, const void*) override {}
    void BindVertexBuffer(void*, s32, u64, usize) override {}
    void BindUniformBuffer(void*, u32, s32, u64, usize) override {}
    void BindStorageBuffer(void*, u32, s32, u64, usize) override {}
    u64 GetTextureHandle(void*, u32, u32) override { return 0; }
    void BindTexture(void*, u32, s32, u64) override {}
    void DrawElementsInstanced(void*, u32, u32, u64, s32, s32, s32, s32) override {}
};

template <class T> bool rd(FILE* f, T& v) { return std::fread(&v, sizeof v, 1, f) == 1; }

gsys::EnvCubeCaptureGlobals ReadGlobals() {
    gsys::EnvCubeCaptureGlobals g;
    g.pDeviceRotation = reinterpret_cast<const s32*>(q(0x84cb4c38));
    g.pDeviceZScale = reinterpret_cast<const f32*>(q(0x84cb4c40));
    g.pDeviceZOffset = reinterpret_cast<const f32*>(q(0x84cb4c48));
    g.viewportVtable = q(0x84ca9cf0) + 0x10;
    g.pDepthMode = reinterpret_cast<const s32*>(q(0x84ca5858));
    g.pProjectionRotation = reinterpret_cast<const s32*>(0x84e9f6b8);
    g.pProjectionZScale = reinterpret_cast<const f32*>(0x84d61fcc);
    g.pProjectionZOffset = reinterpret_cast<const f32*>(0x84e9f6bc);
    g.pFaceBasis = reinterpret_cast<const f32(*)[9]>(0x84ea18c0);
    g.pDepthFormats = reinterpret_cast<const u64*>(0x84c20238);
    g.pDefaultQuery = reinterpret_cast<gsys::EnvCubeQuery*>(q(0x84cb5840));
    g.pQueryKey = reinterpret_cast<const void*>(q(0x84c9e7e8));
    g.ppGraphics = reinterpret_cast<gsys::EnvCubeGraphics* const*>(q(0x84ca2d60));
    g.ppDta = reinterpret_cast<gsys::DtaAllocator* const*>(q(0x84ca9c68));
    g.ppPrimitiveShapes = reinterpret_cast<agl::PrimitiveShapeMeshes* const*>(q(0x84ca9c30));
    g.ppPrimitiveVertexArrays = reinterpret_cast<agl::PrimitiveShapeVertexArrays* const*>(q(0x84ca9c38));
    g.ppShaderRoot = reinterpret_cast<gsys::EnvCubeShaderRoot* const*>(q(0x84caa4a8));
    g.ppClearContext = reinterpret_cast<gsys::EnvCubeClearContext* const*>(q(0x84ca2d50));
    g.ppBakeTextureDefaults = reinterpret_cast<gsys::EnvCubeBakeTextureDefaults* const*>(0x84ea1ba8);
    return g;
}

/// Whether a call's 32-bit word (two to a logged value) is a float: ClearRenderBuffer's depth and viewport bounds, the
/// uniforms' matrices, floats and vectors
bool IsCallFloat(uint32_t id, size_t w) {
    switch (id) {
    case 5: return w == 12 || (w >= 16 && w < 20);
    case 23: case 24: case 28: return w >= 4;
    case 25: return w == 4;
    default: return false;
    }
}
/// An entry's floats the code computes: the camera's two matrices and the viewport's bounds
bool IsEntryFloat(uint64_t at, const agl::env::CubeEntry* pEntries, int32_t count) {
    for (int32_t i = 0; i < count; i++) {
        const uint64_t o = at - A(&pEntries[i]);
        if (o < sizeof *pEntries) return (o >= 0xc8 && o < 0x128) || (o >= 0x130 && o < 0x140);
    }
    return false;
}

/// Two calls: the same id and value count, values equal (a float of IsCallFloat: within tolerance)
int CompareEntry(const Entry& got, const Entry& want) {
    if (got.id != want.id || got.v.size() != want.v.size()) return 2;
    std::vector<uint32_t> a, b;
    for (uint64_t x : got.v) a.push_back(uint32_t(x)), a.push_back(uint32_t(x >> 32));
    for (uint64_t x : want.v) b.push_back(uint32_t(x)), b.push_back(uint32_t(x >> 32));
    if (got.id == 7)   // (a key copied from an overlapped camera matrix in one random case: its column's zeros' signs)
        for (size_t w : {19, 23, 27})
            if ((a[w] & 0x7fffffff) == 0 && (b[w] & 0x7fffffff) == 0) a[w] = b[w];
    return libs_compare::compare(a, b, [&](size_t w) { return IsCallFloat(got.id, w); });
}
int CompareLogs(const std::vector<Entry>& got, const std::vector<Entry>& want) {
    if (got.size() != want.size()) return 2;
    int r = 0;
    for (size_t i = 0; i < got.size(); i++) {
        const int c = CompareEntry(got[i], want[i]);
        if (c > r) r = c;
    }
    return r;
}

/// A texture format byte past the table, or a NaN target size, among the case's entries
bool Degenerate(const agl::env::CubeEntry* pEntries, int32_t count) {
    for (int32_t i = 0; i < count && i < 8; i++) {
        const agl::env::CubeEntry& e = pEntries[i];
        if (e.pUnit && e.pUnit->pTexture && e.pUnit->pTexture->format >= tera::kTextureFormatCount) return true;
        if (e.pTarget && e.pTarget->pTarget) {
            const agl::env::CubeRenderBuffer& rb = e.pTarget->pTarget->renderBuffer;
            if (std::isnan(rb.width) || std::isnan(rb.height)) return true;
        }
    }
    return false;
}
}  // namespace

// ---- the engine's functions: logging stubs as emu.py's ----
const gsys::EnvCubeQueryResult* gsys::EnvCubeQuery::Find(const void* pKey) {
    return reinterpret_cast<const EnvCubeQueryResult*>(push(1, {q(q(A(this))), A(this), A(pKey)}));
}
void agl::env::FilterCubeEntry(CubeEntry& e) { push(2, {A(&e)}); }
void agl::env::ReleaseCubeEntry(CubeEntry& e, bool a) { push(3, {A(&e), a}); }
void agl::DispatchViewFrustumCluster(ViewFrustumCluster& c, JobHolder&) { push(4, {A(&c)}); }
void agl::env::ClearRenderBuffer(const CubeRenderBuffer& b, JobHolder&, s32 a2, u32 flags, const f32* pColor, s32 a5,
                                 const Viewport& vp, bool a7, f32 depth) {
    std::vector<uint64_t> v{A(&b), uint32_t(a2), flags, A(pColor), uint32_t(a5), a7, fbits(depth)};
    addq(v, &vp, 0x24);
    push(5, v);
}
void agl::env::CubeCaptureListener::OnCapture(JobHolder&, CubeCaptureEvent& e) {
    const uint64_t r = push(6, {A(this), q(q(A(this))), A(e.pManager), A(e.pBuffer), A(e.pViews), A(e.pEntry), *e.pFlags,
                                uint32_t(e.face), e.index, e.phase});
    *e.pFlags = uint32_t(r);
}
void gsys::DrawPassByKey(RmViewRecord& pass, agl::JobHolder&, const PassCallKey& key) {
    uint8_t b[0xdc];
    std::memcpy(b, &key, 0xdc);
    std::memset(b + 0xac, 0, 4);
    std::vector<uint64_t> v{A(&pass)};
    addq(v, b, 0xdc);
    push(7, v);
}
void agl::env::CubeFaceEndListener::OnFaceEnd(JobHolder&, const CubeFaceEndEvent& e) {
    push(8, {A(this), q(q(A(this))), A(e.pBuffer), uint32_t(e.face)});
}
void agl::env::EndCubeTarget(CubeTarget& t, JobHolder&, bool a) { push(9, {A(&t), a}); }
void gsys::FreeDta(DtaAllocator* p, void* b) { push(11, {A(p), A(b)}); }
void agl::env::CubeTargetRef::SetTexture(const CubeTextureHeader* t) { push(12, {A(this), q(q(A(this)) + 0x28), A(t)}); }
void agl::env::CreateCubeDepthTexture(CubeTextureHeader** pp, JobHolder&, bool isArray, const CubeDepthTextureDesc& d) {
    std::vector<uint64_t> v{A(pp), isArray};
    addq(v, &d, 0x34);
    push(13, v);
}
void agl::env::ClearCubeTextureLayers(CubeTextureClearer* c, JobHolder&, const CubeTextureHeader& t, s32 faces,
                                      s32 levels, u32 first, s32 a6, s32 a7, s32 a8) {
    push(14, {A(c), A(&t), uint32_t(faces), uint32_t(levels), first, uint32_t(a6), uint32_t(a7), uint32_t(a8)});
}
void agl::env::ClearCubeTexture(const CubeTextureHeader& t, JobHolder&, u32 layer, const f32 color[4]) {
    std::vector<uint64_t> v{A(&t), layer};
    addq(v, color, 0x10);
    push(15, v);
}
void agl::env::CubeFaceCamera::UpdateViewMatrix() { push(16, {A(this), q(q(A(this)) + 0x20), A(this) + 8}); }
void agl::env::AllocCubeDepthTarget(CubeTarget& t, JobHolder&, bool d, bool a) { push(17, {A(&t), d, a}); }
void agl::env::BeginCubeArrayFace(CubeTarget& t, JobHolder&, u32 layer, s32 face, u32 a) {
    push(18, {A(&t), layer, uint32_t(face), a});
}
void agl::env::BeginCubeFace(CubeTarget& t, JobHolder&, s32 face, u32 a) { push(19, {A(&t), uint32_t(face), a}); }
void agl::env::ApplyViewportScissor(const Viewport& vp, JobHolder&, const CubeRenderBuffer& b) { push(20, {A(&vp), A(&b)}); }
agl::DrawState::DrawState() { std::memcpy(static_cast<void*>(this), kPattern, 0x74); }
void agl::DrawState::Apply(JobHolder&) const {
    std::vector<uint64_t> v;
    addq(v, this, 0x74);
    push(21, v);
}
void agl::ShaderProgram::Activate(JobHolder&) const { push(22, {A(this)}); }
void agl::ShaderProgram::SetUniformMatrix44(JobHolder&, s32 loc, const f32 (*m)[4]) const {
    std::vector<uint64_t> v{A(this), uint32_t(loc)};
    addq(v, m, 0x40);
    push(23, v);
}
void agl::ShaderProgram::SetUniformMatrix34(JobHolder&, s32 loc, const f32 (*m)[4]) const {
    std::vector<uint64_t> v{A(this), uint32_t(loc)};
    addq(v, m, 0x30);
    push(24, v);
}
void agl::ShaderProgram::SetUniformFloat(JobHolder&, s32 loc, f32 x) const { push(25, {A(this), uint32_t(loc), fbits(x)}); }
void agl::VertexArray::Validate() { push(26, {A(this)}); }
void agl::VertexArray::Bind(JobHolder&) const { push(27, {A(this)}); }
void agl::ShaderProgram::SetUniformVec4(JobHolder&, s32 loc, const f32 x[4]) const {
    std::vector<uint64_t> v{A(this), uint32_t(loc)};
    addq(v, x, 0x10);
    push(28, v);
}
void agl::ShaderProgram::SetUniformBlock(JobHolder&, s32 loc, const f32 x[4]) const { push(29, {A(this), uint32_t(loc), A(x)}); }
void agl::ShaderProgram::SetUniformBool(JobHolder&, s32 loc, bool x) const { push(30, {A(this), uint32_t(loc), x}); }
void agl::ShaderProgramState::Update(const ShaderProgram& p) { push(31, {A(this), A(&p)}); }
void agl::env::CubeBakeTextureState::Update(CubeBakeTexture& t) { push(32, {A(this), A(&t)}); }
void agl::BindTexture(JobHolder&, s32 loc, const s32* d, const s16* m) { push(33, {uint32_t(loc), A(d), A(m)}); }
void agl::ShaderProgram::Flush(JobHolder&) const { push(34, {A(this)}); }
void agl::IndexMesh::Draw(JobHolder&, u32 n, u32 inst) const { push(35, {A(this), n, inst}); }

int main(int argc, char** argv) {
    if (argc < 3) return 2;
    for (int i = 0; i < 0x74; i++) kPattern[i] = uint8_t(i * 37 + 11);
    const int fd = open(argv[2], O_RDONLY);
    if (fd < 0) return 2;
    const off_t isz = lseek(fd, 0, SEEK_END);
    if (mmap(reinterpret_cast<void*>(kImg), size_t(isz), PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_FIXED_NOREPLACE, fd, 0) !=
        reinterpret_cast<void*>(kImg)) {
        std::puts("image mmap failed");
        return 2;
    }
    if (mmap(g_data, kDsize, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0) != g_data)
        return 2;
    FILE* f = std::fopen(argv[1], "rb");
    if (!f) return 2;
    uint32_t n = 0, differ = 0, inexact = 0, degenerate = 0, calls = 0;
    if (!rd(f, n)) return 2;
    Backend backend;
    agl::JobHolder holder;
    holder.commandBuffer.SetBackend(&backend);
    uint64_t prev_top = kData + kDsize;
    for (uint32_t c = 0; c < n; c++) {
        std::memset(g_data, 0, prev_top - kData);
        uint32_t nc;
        if (!rd(f, nc)) return 2;
        for (uint32_t k = 0; k < nc; k++) {
            uint64_t a;
            uint32_t len;
            if (!rd(f, a) || !rd(f, len)) return 2;
            const bool inData = a >= kData && a + len <= kData + kDsize;
            const bool inImage = a >= kImg && a + len <= kImg + uint64_t(isz);
            if (!inData && !inImage) { std::printf("chunk %llx outside\n", (unsigned long long)a); return 2; }
            if (std::fread(reinterpret_cast<void*>(a), 1, len, f) != len) return 2;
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
        std::vector<uint8_t> expect(g_data, g_data + (top - kData));
        uint32_t nr;
        if (!rd(f, nr)) return 2;
        for (uint32_t k = 0; k < nr; k++) {
            uint64_t a;
            uint32_t len;
            if (!rd(f, a) || !rd(f, len) || std::fread(expect.data() + (a - kData), 1, len, f) != len) return 2;
        }
        g_want = &want;
        g_got.clear();
        const gsys::EnvCubeCaptureGlobals g = ReadGlobals();
        // (the case's entries, for the degenerate check, before the run changes them)
        bool degen = false;
        const agl::env::CubeEntry* pEntries = nullptr;
        int32_t entryCount = 0;
        switch (kind) {
        case 0: {
            auto* s = reinterpret_cast<gsys::EnvCubeScene*>(prm[0]);
            if (s->pCubeManager) pEntries = s->pCubeManager->pEntries, entryCount = s->pCubeManager->entryCount;
            degen = Degenerate(pEntries, entryCount);
            gsys::DrawEnvCubeCaptureGate(*s, holder, *reinterpret_cast<gsys::EnvCubeView*>(prm[1]), g);
            break;
        }
        case 1: {
            auto* m = reinterpret_cast<agl::env::CubeManager*>(prm[0]);
            pEntries = m->pEntries, entryCount = m->entryCount;
            degen = Degenerate(pEntries, entryCount);
            gsys::CaptureEnvCubes(*m, holder, reinterpret_cast<const gsys::EnvCubeQueryResult*>(prm[1]), g);
            break;
        }
        case 2:
            pEntries = reinterpret_cast<agl::env::CubeEntry*>(prm[1]), entryCount = 1;
            degen = Degenerate(pEntries, 1);
            gsys::CaptureEnvCubeFace(*reinterpret_cast<agl::env::CubeManager*>(prm[0]), holder,
                                     *reinterpret_cast<agl::env::CubeEntry*>(prm[1]), uint32_t(prm[2]), int32_t(prm[3]), g);
            break;
        case 3: gsys::EndEnvCubeFace(*reinterpret_cast<agl::env::CubeEntry*>(prm[0]), holder, g); break;
        case 4:
            pEntries = reinterpret_cast<agl::env::CubeEntry*>(prm[0]), entryCount = 1;
            degen = Degenerate(pEntries, 1);
            gsys::SetupEnvCubeCamera(*reinterpret_cast<agl::env::CubeEntry*>(prm[0]), holder, uint32_t(prm[1]), g);
            break;
        default: {
            f32 ratio;
            const uint32_t bits = uint32_t(prm[0]);
            std::memcpy(&ratio, &bits, 4);
            gsys::DrawEnvCubeBakeLights(ratio, *reinterpret_cast<agl::env::CubeUnit*>(prm[1]), holder,
                                        *reinterpret_cast<const nn::util::MatrixRowMajor4x4f*>(prm[2]),
                                        *reinterpret_cast<const nn::util::MatrixRowMajor4x3f*>(prm[3]),
                                        *reinterpret_cast<s32*>(prm[4]), g);
        }
        }
        calls += nl;
        std::vector<uint32_t> gotWords((top - kData) / 4), wantWords((top - kData) / 4);
        std::memcpy(gotWords.data(), g_data, gotWords.size() * 4);
        std::memcpy(wantWords.data(), expect.data(), wantWords.size() * 4);
        const int mc = libs_compare::compare(gotWords, wantWords, [&](size_t w) { return IsEntryFloat(kData + 4 * w, pEntries, entryCount); }), lc = CompareLogs(g_got, want);
        const int r = mc > lc ? mc : lc;
        if (r == 1) inexact++;
        prev_top = top;
        if (r == 2 && degen && degenerate++ >= 3) continue;
        if (r == 2 && (degen || differ++ < 5)) {
            std::printf("case %u kind %u%s:", c, kind, degen ? " (degenerate)" : "");
            if (mc == 2)
                for (size_t k = 0, shown = 0; k < expect.size() && shown < 12; k++)
                    if (g_data[k] != expect[k]) std::printf(" +%llx %02x/%02x", (unsigned long long)(kData + k), g_data[k], expect[k]), shown++;
            if (lc == 2) {
                size_t k = 0;
                while (k < g_got.size() && k < want.size() && CompareEntry(g_got[k], want[k]) < 2) k++;
                std::printf(" log %zu/%zu, first differ at %zu:", g_got.size(), want.size(), k);
                if (k < g_got.size()) {
                    std::printf(" got id %u [", g_got[k].id);
                    for (uint64_t x : g_got[k].v) std::printf(" %llx", (unsigned long long)x);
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
    }
    std::printf("calls: %u\ndegenerate (format past the table, NaN size): %u\nenv_cube_capture: ", calls, degenerate);
    libs_compare::summary(n, differ, inexact);
    return differ ? 1 : 0;
}
