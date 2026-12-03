#include "env_cube_port.h"
#include "stand_in.h"

#include <algorithm>
#include <array>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <map>
#include <memory>
#include <set>

#include "agl/agl_CubeMap.h"
#include "compute_bind_sink.h"
#include "pass_draw_sink.h"
#include "agl/agl_Draw.h"
#include "agl/agl_ViewFrustumCluster.h"
#include "gsys/gsys_EnvCubeCapture.h"
#include "gsys/gsys_PassKeyDraw.h"
#include "guest_objects.h"
#include "nn/gfx/gfx_CommandBuffer.h"
#include "port_check.h"
#include "../hrhost/engine_blocks.h"

namespace hr {

namespace {

using agl::env::CubeEntry;
using agl::env::CubeManager;

/// The hand-over's segments copied to host memory (8-byte aligned), with pointer fields relocated to the copies. A
/// pointer no segment holds points at a zeroed scratch block (its guest address listed in missing), so reads past the
/// hand-over read zero as the guest-memory port did.
class SegMirror {
public:
    std::vector<uint64_t>* missing = nullptr;

    void add(uint64_t a, const uint8_t* b, size_t n) {
        Copy& c = segs_[a];
        if (c.size >= n) return;
        c.mem.reset(new uint64_t[(n + 7) / 8 + 1]());
        c.size = n;
        std::memcpy(c.data(), b, n);
        if (n > largest_) largest_ = n;
    }
    uint8_t* host(uint64_t g, size_t n) {
        if (!g) return nullptr;
        for (auto it = segs_.upper_bound(g); it != segs_.begin();) {
            --it;
            if (g - it->first > largest_) break;
            if (g + n <= it->first + it->second.size) return it->second.data() + (g - it->first);
        }
        return nullptr;
    }
    /// The host bytes of a guest address, or a zeroed scratch block standing in for them
    uint8_t* host_or_scratch(uint64_t g, size_t n) {
        if (uint8_t* p = host(g, n)) return p;
        // (an object sent in pieces, the fields that are read: put together from every piece inside it, the rest zero)
        Copy& c = scratch_.emplace_back();
        c.mem.reset(new uint64_t[(n + 7) / 8 + 8]());
        c.size = n;
        bool any = false;
        for (const auto& [at, piece] : segs_) {
            if (at >= g + n || at + piece.size <= g) continue;
            const uint64_t first = std::max(at, g), end = std::min(at + piece.size, g + n);
            std::memcpy(c.data() + (first - g), piece.data() + (first - at), end - first);
            any = true;
        }
        if (!any && missing && missing->size() < 64) missing->push_back(g);
        scratch_guest_[c.data()] = g;
        return c.data();
    }
    template <class T> T get(uint64_t g) {
        T v{};
        if (const uint8_t* p = host(g, sizeof v)) std::memcpy(&v, p, sizeof v);
        return v;
    }
    /// A host object's guest address (0: none)
    uint64_t guest(const void* p) const {
        const uint8_t* q = static_cast<const uint8_t*>(p);
        for (const auto& [g, c] : segs_)
            if (q >= c.data() && q < c.data() + c.size) return g + uint64_t(q - c.data());
        for (const auto& [base, g] : scratch_guest_)
            if (q >= base && q < base + 0x100000) return g + uint64_t(q - base);
        return 0;
    }
    /// Relocates a pointer field (n bytes at its target): to the copy, or to scratch when the hand-over lacks it
    template <class T> T* fix(T* const& field, size_t n) {
        void* at = const_cast<T**>(&field);
        if (!fixed_.insert(at).second) return field;
        uint64_t g;
        std::memcpy(&g, at, 8);
        T* h = g ? reinterpret_cast<T*>(host_or_scratch(g, n)) : nullptr;
        std::memcpy(at, &h, 8);
        return h;
    }
    /// The same for an array: an empty one has nothing to hand over
    template <class T> T* fix_array(T* const& field, size_t count) {
        if (count) return fix(field, sizeof(T) * count);
        fixed_.insert(&field);
        const_cast<T*&>(field) = nullptr;
        return nullptr;
    }
    /// A global variable holding a pointer: the variable's copy, its pointer relocated (n bytes at its target)
    template <class T> T* const* global(uint64_t var, size_t n) {
        auto* p = reinterpret_cast<T**>(host_or_scratch(var, 8));
        fix(*p, n);
        return p;
    }

private:
    struct Copy {
        std::unique_ptr<uint64_t[]> mem;
        size_t size = 0;
        uint8_t* data() const { return reinterpret_cast<uint8_t*>(mem.get()); }
    };
    std::map<uint64_t, Copy> segs_;
    std::deque<Copy> scratch_;
    std::map<const uint8_t*, uint64_t> scratch_guest_;
    std::set<const void*> fixed_;
    size_t largest_ = 0;
};

struct Record {
    uint32_t kind = 0, nseg = 0;
    uint64_t a = 0, b = 0;
    const std::vector<uint8_t>* bytes = nullptr;
};

bool parse_segments(const Record& r, SegMirror& m) {
    const std::vector<uint8_t>& b = *r.bytes;
    size_t o = 24;
    for (uint32_t k = 0; k < r.nseg; k++) {
        if (o + 16 > b.size()) return false;
        uint64_t a;
        uint32_t n;
        std::memcpy(&a, b.data() + o, 8), std::memcpy(&n, b.data() + o + 8, 4);
        const size_t need = 16 + ((size_t(n) + 7) & ~size_t(7));
        if (o + need > b.size()) return false;
        m.add(a, b.data() + o + 16, n);
        o += need;
    }
    return true;
}

/// The run the engine functions below record into (one capture at a time)
struct Recorder {
    SegMirror& m;
    EnvCubeRun& run;
    CubeManager* manager = nullptr;
    const gsys::EnvCubeQueryResult* query_result = nullptr;
    bool have_query = false;
    std::vector<std::pair<uint32_t, uint32_t>> flags;   // (phase, the flags after), the engine's, in order
    size_t next_flags = 0;
    struct Job {
        uint32_t which;               // 0: the queue M+0x48, 1: M+0x148
        int32_t order;
        const gsys::PassKeyRecord* record;
    };
    std::map<uint64_t, Job> job_of_handle;   // (a recorded job's command list -> the job)
    // (the faces' cluster dispatch: the capture's programs (variation 0 the clear, 1 / 2 the clusters'), the engine's
    // cluster array and the manager's cluster count)
    const agl::ShaderProgram* cluster_programs = nullptr;
    uint64_t clusters_guest = 0;
    uint32_t cluster_count = 0;

    Recorder(SegMirror& mem, EnvCubeRun& r) : m(mem), run(r) {}

    void note(const char* fmt, ...) __attribute__((format(printf, 2, 3))) {
        char b[192];
        va_list ap;
        va_start(ap, fmt);
        std::vsnprintf(b, sizeof b, fmt, ap);
        va_end(ap);
        if (!run.log.empty()) run.log += "; ";
        run.log += b;
    }
    EnvCubeOp& op(EnvCubeOp::Kind k) {
        run.ops.emplace_back();
        run.ops.back().kind = k;
        return run.ops.back();
    }
    /// The cluster dispatch's program activations: variation 0 (the clear) starts the face's dispatch, a kCluster op of
    /// the cluster pass_env_cube_capture_face takes (its face index, the faces before it: the dispatch comes before the
    /// face's camera; index < count, else 0)
    void cluster_program(uint32_t variation) {
        if (variation != 0) return note("cluster variation %u", variation);
        uint32_t index = 0;
        for (const EnvCubeOp& o : run.ops) index += o.kind == EnvCubeOp::kFace;
        EnvCubeOp& o = op(EnvCubeOp::kCluster);
        o.a = index < cluster_count ? index : 0u;
        o.entry = clusters_guest + uint64_t(sizeof(agl::ViewFrustumCluster)) * o.a;
        note("cluster %u (%#llx)", o.a, (unsigned long long)o.entry);
    }
    /// The probe key [M+0x250] + 0xc0 k whose first 0x70 bytes are the key's, recorded on the queue (k & 1) (the pass
    /// setup cuts key k on the queue M+0x48 + 0x100 (k & 1)); 0: none
    uint64_t probe_key(const void* key, uint32_t which) const {
        const uint32_t n = manager->keyCount;
        for (uint32_t k = which; k < n && k < 0x40; k += 2)
            if (std::memcmp(&manager->pKeys[k], key, 0x70) == 0) return m.guest(&manager->pKeys[k]);
        return 0;
    }
    gsys::RenderQueue& queue(uint32_t which) const {
        return manager->queues[which == 0 ? 0 : 1];
    }
    /// The entry whose face target is t (and whose face is face, when one is)
    const CubeEntry* entry_of(const agl::env::CubeTarget& t, int32_t face) const {
        const CubeEntry* any = nullptr;
        for (int32_t i = 0; i < manager->entryCount && i < 0x40; i++) {
            const CubeEntry& e = manager->pEntries[i];
            if (!e.pTarget || e.pTarget->pTarget != &t) continue;
            if (e.face == face) return &e;
            if (!any) any = &e;
        }
        return any;
    }
};
Recorder* g_rec = nullptr;

/// The holder's command buffer backend: records the key draws' command list calls (each a recorded job of the queues)
class KeyCallBackend final : public nn::gfx::CommandBufferBackend {
public:
    void CallCommandLists(void*, s32 n, const u64* handles) override {
        Recorder& r = *g_rec;
        EnvCubeOp& o = r.op(EnvCubeOp::kKeyDraw);
        const gsys::PassKeyRecord* record = nullptr;
        for (s32 i = 0; i < n; i++) {
            const auto j = r.job_of_handle.find(handles[i]);
            if (j == r.job_of_handle.end()) {
                r.note("key draw: a command list of no captured job");
                continue;
            }
            o.a = j->second.which;
            o.job_starts.push_back(j->second.order);
            record = j->second.record;
        }
        o.entry = r.m.guest(&r.queue(o.a));
        if (record) o.key_guest = r.probe_key(record->key, o.a);
        std::string js;
        for (int32_t s0 : o.job_starts) js += " " + std::to_string(s0);
        r.note("key %u (key %#llx; jobs at%s)", o.a, (unsigned long long)o.key_guest, js.c_str());
    }
    void Barrier(void*, u32 bits) override { g_rec->note("barrier %#x", bits); }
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

/// Relocates what the capture reads: the scene and view the gate takes, the manager, its entries (their targets,
/// units, pools), face records, views and queues (their key records and jobs), and the engine's globals
gsys::EnvCubeCaptureGlobals relocate(SegMirror& m, gsys::EnvCubeScene& s, gsys::EnvCubeView& v) {
    m.fix(s.pState, sizeof(gsys::EnvCubeSceneState));
    CubeManager* M = m.fix(s.pCubeManager, sizeof(CubeManager));
    if (gsys::EnvCubeSceneView* o = m.fix(v.pSceneView, sizeof(gsys::EnvCubeSceneView))) {
        m.fix(o->pQuery, 8);
        m.fix(o->pQueryHolder, sizeof(gsys::EnvCubeQueryHolder));
    }
    if (M) {
        const uint32_t ne = M->entryCount > 0 && M->entryCount < 0x40 ? uint32_t(M->entryCount) : 0u;
        CubeEntry* es = m.fix_array(M->pEntries, ne);
        for (uint32_t i = 0; i < ne; i++) {
            CubeEntry& e = es[i];
            if (agl::env::CubeTargetRef* ref = m.fix(e.pTarget, sizeof(agl::env::CubeTargetRef)))
                m.fix(ref->pTarget, sizeof(agl::env::CubeTarget));
            if (agl::env::CubeUnit* L = m.fix(e.pUnit, sizeof(agl::env::CubeUnit))) {
                m.fix(L->pTexture, sizeof(agl::env::CubeTextureHeader));
                for (agl::env::CubeBakeLight& b : L->bakeLights) {
                    if (const agl::env::CubeBakeLightSource* src = m.fix(b.pLight, sizeof(agl::env::CubeBakeLightSource)))
                        m.fix(src->pPosition, 12);
                    if (const agl::env::CubeBakeTextureRef* t = m.fix(b.pTexture, sizeof(agl::env::CubeBakeTextureRef)))
                        m.fix(t->pTexture, sizeof(agl::env::CubeBakeTexture));
                }
            }
            if (agl::env::CubeUnitPool* P = m.fix(e.pPool, 0x480)) m.fix(P->pFaceEndListener, 8);
            m.fix(e.pDepthTexture, sizeof(agl::env::CubeTextureHeader));
        }
        const uint32_t nr = M->keyCount < 0x40 ? M->keyCount : 0x40u;
        m.fix(M->pKeys, sizeof(gsys::RenderPassKey) * (nr ? nr : 1));
        const uint32_t nv = M->views.viewCount < 0x40 ? M->views.viewCount : 0x40u;
        // (the patch sends the views of the faces the present draws: none without a face)
        bool faces = false;
        for (uint32_t i = 0; i < ne; i++) faces |= es[i].pUnit != nullptr && es[i].faceBegin < es[i].faceEnd;
        m.fix_array(M->views.pViews, faces ? nv : 0);
        m.fix(M->pListener, 8);
        // (the clusters M+0x12b0: not relocated; env_cube_port_run gives the manager hr's)
        for (gsys::RenderQueue& queue : M->queues) {
            const int32_t nk = queue.keyRecordCount > 0 && queue.keyRecordCount < 256 ? queue.keyRecordCount : 0;
            gsys::PassKeyRecord* rs = m.fix_array(queue.pKeyRecords, size_t(nk));
            for (int32_t k = 0; k < nk; k++) {
                const int32_t nj = rs[k].jobCount > 0 && rs[k].jobCount < 256 ? rs[k].jobCount : 0;
                gsys::PassKeyJob** js = m.fix_array(rs[k].ppJobs, size_t(nj));
                for (int32_t j = 0; j < nj; j++) m.fix(js[j], sizeof(gsys::PassKeyJob));
            }
        }
    }
    gsys::EnvCubeCaptureGlobals g;
    const auto got = [&](uint64_t slot) { return m.get<uint64_t>(slot); };
    g.pDeviceRotation = reinterpret_cast<const s32*>(m.host_or_scratch(got(0x84cb4c38), 4));
    g.pDeviceZScale = reinterpret_cast<const f32*>(m.host_or_scratch(got(0x84cb4c40), 4));
    g.pDeviceZOffset = reinterpret_cast<const f32*>(m.host_or_scratch(got(0x84cb4c48), 4));
    g.viewportVtable = got(0x84ca9cf0) + 0x10;
    g.pDepthMode = reinterpret_cast<const s32*>(m.host_or_scratch(got(0x84ca5858), 4));
    g.pProjectionRotation = reinterpret_cast<const s32*>(m.host_or_scratch(0x84e9f6b8, 4));
    g.pProjectionZScale = reinterpret_cast<const f32*>(m.host_or_scratch(0x84d61fcc, 4));
    g.pProjectionZOffset = reinterpret_cast<const f32*>(m.host_or_scratch(0x84e9f6bc, 4));
    g.pFaceBasis = reinterpret_cast<const f32(*)[9]>(m.host_or_scratch(0x84ea18c0, 6 * 0x24));
    g.pDepthFormats = reinterpret_cast<const u64*>(m.host_or_scratch(0x84c20238, 8 * 8));
    g.pDefaultQuery = reinterpret_cast<gsys::EnvCubeQuery*>(m.host_or_scratch(got(0x84cb5840), 8));
    g.pQueryKey = m.host_or_scratch(got(0x84c9e7e8), 8);
    g.ppGraphics = m.global<gsys::EnvCubeGraphics>(got(0x84ca2d60), sizeof(gsys::EnvCubeGraphics));
    g.ppDta = m.global<gsys::DtaAllocator>(got(0x84ca9c68), 8);
    g.ppPrimitiveShapes = m.global<agl::PrimitiveShapeMeshes>(got(0x84ca9c30), sizeof(agl::PrimitiveShapeMeshes));
    g.ppPrimitiveVertexArrays =
        m.global<agl::PrimitiveShapeVertexArrays>(got(0x84ca9c38), sizeof(agl::PrimitiveShapeVertexArrays));
    g.ppShaderRoot = m.global<gsys::EnvCubeShaderRoot>(got(0x84caa4a8), sizeof(gsys::EnvCubeShaderRoot));
    if (gsys::EnvCubeShaderSet* set = m.fix((*g.ppShaderRoot)->pShaderSet, sizeof(gsys::EnvCubeShaderSet)))
        if (gsys::EnvCubeShaderArchive* ar = m.fix(set->pArchive, sizeof(gsys::EnvCubeShaderArchive)))
            if (gsys::EnvCubeBakePrograms* ps = m.fix(ar->pBakePrograms, sizeof(gsys::EnvCubeBakePrograms)))
                for (agl::ShaderProgram* const* pp : {&ps->pDefault, &ps->pTextured})
                    if (agl::ShaderProgram* p = m.fix(*pp, sizeof(agl::ShaderProgram))) m.fix(p->pTextureLocations, 4);
    g.ppClearContext = m.global<gsys::EnvCubeClearContext>(got(0x84ca2d50), sizeof(gsys::EnvCubeClearContext));
    g.ppBakeTextureDefaults =
        m.global<gsys::EnvCubeBakeTextureDefaults>(0x84ea1ba8, sizeof(gsys::EnvCubeBakeTextureDefaults));
    if (gsys::EnvCubeBakeTextureDefaults* d = *g.ppBakeTextureDefaults) m.fix(d->pDefault, sizeof(agl::env::CubeBakeTexture));
    return g;
}

void face_op(const agl::env::CubeTarget& t, s32 face) {
    Recorder& r = *g_rec;
    EnvCubeOp& o = r.op(EnvCubeOp::kFace);
    o.face = uint32_t(face);
    if (const CubeEntry* e = r.entry_of(t, face)) {
        o.entry = r.m.guest(e);
        for (int k = 0; k < 3; k++) o.eye[k] = e->eye[k];
        o.near_ = e->nearZ, o.far_ = e->farZ;
    }
    r.note("face %d (entry %#llx)", face, (unsigned long long)o.entry);
}

}  // namespace
}  // namespace hr

// ---- the engine's functions the capture calls: recorded as ops in the engine's call order ----

using hr::EnvCubeOp;
using hr::g_rec;
using hr::Recorder;

const gsys::EnvCubeQueryResult* gsys::EnvCubeQuery::Find(const void*) { HR_STAND_IN();
    Recorder& r = *g_rec;
    r.note("query %#llx = %#llx%s", (unsigned long long)r.m.guest(this), (unsigned long long)r.m.guest(r.query_result),
           r.have_query ? "" : " (no engine result)");
    if (!r.have_query) r.run.why = "the gate's query ran in hr, not in the engine (no kind 1 record)";
    return r.query_result;
}
void agl::env::FilterCubeEntry(CubeEntry& e) { HR_STAND_IN();
    g_rec->note("filter %#llx", (unsigned long long)g_rec->m.guest(&e));
    g_rec->op(EnvCubeOp::kFilter).entry = g_rec->m.guest(&e);
}
void agl::env::ReleaseCubeEntry(CubeEntry& e, bool) { HR_STAND_IN();
    g_rec->note("release %#llx", (unsigned long long)g_rec->m.guest(&e));
    g_rec->op(EnvCubeOp::kRelease).entry = g_rec->m.guest(&e);
}
void agl::env::ClearRenderBuffer(const CubeRenderBuffer&, JobHolder&, s32, u32 flags, const f32* pColor, s32,
                                 const Viewport& viewport, bool, f32 depth) {
    EnvCubeOp& o = g_rec->op(EnvCubeOp::kClear);
    o.a = flags;
    std::memcpy(&o.depth, &depth, 4);
    if (flags & 1) std::memcpy(o.colour, pColor, 16);
    g_rec->note("clear w3 %u depth %#x vp mode %d", flags, o.depth, viewport.bounds.mode);
}
void agl::env::CubeCaptureListener::OnCapture(JobHolder&, CubeCaptureEvent& event) { HR_STAND_IN();
    Recorder& r = *g_rec;
    r.op(EnvCubeOp::kListener).a = event.phase;
    uint32_t f = *event.pFlags;
    if (r.next_flags < r.flags.size() && r.flags[r.next_flags].first == event.phase) f = r.flags[r.next_flags++].second;
    else r.run.listener_mismatch++;
    r.note("listener phase %u flags %u -> %u", event.phase, *event.pFlags, f);
    *event.pFlags = f;
}
bool gsys::PassDrawObserver::IsEnabled() { HR_STAND_IN();
    g_rec->note("key draw: the observer's enabled slot (not answered: 0)");
    return false;
}
void gsys::PassDrawObserver::Notify(const PassDrawEvent&) { HR_STAND_IN(); }
void gsys::DrawPassInline(RenderQueue* pQueue, agl::JobHolder*, const PassCallKey* pKey, RmViewRecord*, const u64*, s32,
                          u32*, PassInlineArg*) {
    Recorder& r = *g_rec;
    EnvCubeOp& o = r.op(EnvCubeOp::kKeyDraw);
    o.a = pQueue == &r.queue(0) ? 0u : 1u;
    o.entry = r.m.guest(pQueue);
    o.key_guest = r.probe_key(pKey, o.a);
    o.inline_path = true;
    r.note("key %u (key %#llx, the inline path)", o.a, (unsigned long long)o.key_guest);
}
void agl::env::CubeFaceEndListener::OnFaceEnd(JobHolder&, const CubeFaceEndEvent& event) { HR_STAND_IN();
    g_rec->note("end listener face %d", event.face);
}
void agl::env::EndCubeTarget(CubeTarget& t, JobHolder&, bool) { HR_STAND_IN();
    const bool copy = (t.flags >> 5 & 1) && t.pFaceBuffer;
    g_rec->op(EnvCubeOp::kFaceEnd).a = copy;
    g_rec->note("end target%s", copy ? " (with its copy)" : "");
}
void gsys::FreeDta(DtaAllocator*, void*) { HR_STAND_IN(); g_rec->note("dta free"); }
void agl::env::CubeTargetRef::SetTexture(const CubeTextureHeader* pTexture) { HR_STAND_IN();
    g_rec->note("target texture %#llx", (unsigned long long)g_rec->m.guest(pTexture));
}
void agl::env::CreateCubeDepthTexture(CubeTextureHeader**, JobHolder&, bool isArray, const CubeDepthTextureDesc& desc) { HR_STAND_IN();
    g_rec->note("depth texture %u x %u%s", desc.width, desc.height, isArray ? " (array)" : "");
}
void agl::env::ClearCubeTextureLayers(CubeTextureClearer*, JobHolder&, const CubeTextureHeader&, s32, s32 levels,
                                      u32 first, s32, s32, s32) {
    g_rec->op(EnvCubeOp::kCubeClear).a = first;
    g_rec->note("cube clear array levels %d first %u", levels, first);
}
void agl::env::ClearCubeTexture(const CubeTextureHeader&, JobHolder&, u32 layer, const f32*) { HR_STAND_IN();
    g_rec->op(EnvCubeOp::kCubeClear).a = layer;
    g_rec->note("cube clear %u", layer);
}
void agl::env::CubeFaceCamera::UpdateViewMatrix() { HR_STAND_IN(); g_rec->note("camera"); }
void agl::env::AllocCubeDepthTarget(CubeTarget&, JobHolder&, bool doubleSize, bool) { HR_STAND_IN();
    g_rec->note("depth alloc %u", doubleSize);
}
void agl::env::BeginCubeArrayFace(CubeTarget& t, JobHolder&, u32 layer, s32 face, u32) { HR_STAND_IN();
    g_rec->note("array element %u", layer);
    hr::face_op(t, face);
}
void agl::env::BeginCubeFace(CubeTarget& t, JobHolder&, s32 face, u32) { HR_STAND_IN(); hr::face_op(t, face); }
void agl::env::ApplyViewportScissor(const Viewport&, JobHolder&, const CubeRenderBuffer&) { HR_STAND_IN(); }
void agl::DrawState::Apply(JobHolder&) const { HR_STAND_IN();
    if (hr::g_draw_sink) return hr::g_draw_sink->state(*this);
    g_rec->note("bake state blend %u", blend[0].dstColor);
}
void agl::ShaderProgram::Activate(JobHolder&) const { HR_STAND_IN();
    if (hr::g_program_sink) return hr::g_program_sink->activate(*this);
    if (g_rec && g_rec->cluster_programs && this >= g_rec->cluster_programs && this < g_rec->cluster_programs + 3)
        return g_rec->cluster_program(uint32_t(this - g_rec->cluster_programs));
    g_rec->note("bake program %#llx", (unsigned long long)g_rec->m.guest(this));
}
void agl::ShaderProgram::SetUniformMatrix44(JobHolder&, s32, const f32 (*)[4]) const { HR_STAND_IN(); }
void agl::ShaderProgram::SetUniformMatrix34(JobHolder&, s32, const f32 (*)[4]) const { HR_STAND_IN(); }
void agl::ShaderProgram::SetUniformFloat(JobHolder&, s32, f32) const { HR_STAND_IN(); }
void agl::ShaderProgram::SetUniformVec4(JobHolder&, s32, const f32*) const { HR_STAND_IN(); }
void agl::ShaderProgram::SetUniformBlock(JobHolder&, s32, const f32*) const { HR_STAND_IN(); }
void agl::ShaderProgram::SetUniformBool(JobHolder&, s32, bool) const { HR_STAND_IN(); }
void agl::ShaderProgram::Flush(JobHolder&) const { HR_STAND_IN(); }
void agl::ShaderProgramState::Update(const ShaderProgram&) { HR_STAND_IN(); }
void agl::env::CubeBakeTextureState::Update(CubeBakeTexture&) { HR_STAND_IN(); }
void agl::BindTexture(JobHolder&, s32, const s32*, const s16*) { HR_STAND_IN(); }
void agl::VertexArray::Validate() { HR_STAND_IN(); }
void agl::VertexArray::Bind(JobHolder&) const { HR_STAND_IN();
    if (hr::g_draw_sink) hr::g_draw_sink->vertex_array(*this, true, true);
}
void agl::IndexMesh::Draw(JobHolder&, u32 indexCount, u32) const { HR_STAND_IN();
    g_rec->op(EnvCubeOp::kBakeDraw).a = indexCount;
    g_rec->note("bake draw %u", indexCount);
}

namespace hr {

EnvCubeRun env_cube_port_run(const GuestObjects* go, const std::shared_ptr<EnvCubeClusters>& clusters) {
    EnvCubeRun run;
    if (!go) return run.why = "no guest objects", run;
    std::vector<Record> recs;
    for (const GuestObjects::Range* r : go->records(GuestTag::kEnvCube)) {
        if (r->bytes.size() < 24) continue;
        Record x;
        std::memcpy(&x.kind, r->bytes.data(), 4), std::memcpy(&x.nseg, r->bytes.data() + 4, 4);
        std::memcpy(&x.a, r->bytes.data() + 8, 8), std::memcpy(&x.b, r->bytes.data() + 16, 8);
        x.bytes = &r->bytes;
        recs.push_back(x);
    }
    size_t last = recs.size();
    for (size_t i = 0; i < recs.size(); i++)
        if (recs[i].kind == 0) last = i;
    if (last == recs.size()) return run.why = "no env cube record", run;
    SegMirror m;
    m.missing = &run.missing;
    if (!parse_segments(recs[last], m)) return run.why = "a short env cube record", run;
    Recorder rec(m, run);
    uint64_t query_guest = 0;
    for (size_t i = last + 1; i < recs.size() && recs[i].kind != 0; i++)
        if (recs[i].kind == 1) {
            if (!parse_segments(recs[i], m)) return run.why = "a short env cube query record", run;
            query_guest = recs[i].a, rec.have_query = true;
        } else if (recs[i].kind == 2) {
            rec.flags.emplace_back((uint32_t)recs[i].a, (uint32_t)recs[i].b);
        }
    auto* S = reinterpret_cast<gsys::EnvCubeScene*>(m.host_or_scratch(recs[last].a, sizeof(gsys::EnvCubeScene)));
    auto* V = reinterpret_cast<gsys::EnvCubeView*>(m.host_or_scratch(recs[last].b, sizeof(gsys::EnvCubeView)));
    const gsys::EnvCubeCaptureGlobals g = relocate(m, *S, *V);
    if (query_guest)
        rec.query_result = reinterpret_cast<const gsys::EnvCubeQueryResult*>(m.host_or_scratch(query_guest, sizeof(gsys::EnvCubeQueryResult)));
    CubeManager* M = S->pCubeManager;
    rec.manager = M;
    if (M) {   // (the cube pass and its queues as the gate saw them: logged)
        char b[320];
        std::snprintf(b, sizeof b, "manager %#llx: pass X+0x258 view slot %u, views %u at %#llx; queues X+0x48 %d records, X+0x148 %d; faces %d",
                      (unsigned long long)m.guest(M), m.get<uint8_t>(m.guest(M) + 0x260), M->views.viewCount,
                      (unsigned long long)m.guest(M->views.pViews), rec.queue(0).recordCount, rec.queue(1).recordCount, M->cameraCount);
        run.state = b;
        // (the queues' recorded jobs by command list)
        for (uint32_t which = 0; which < 2; which++) {
            const gsys::RenderQueue& q = rec.queue(which);
            for (int32_t k = 0; k < q.keyRecordCount && k < 256; k++) {
                const gsys::PassKeyRecord& r = q.pKeyRecords[k];
                for (int32_t j = 0; j < r.jobCount && j < 255; j++)
                    if (const gsys::PassKeyJob* J = r.ppJobs[j]) rec.job_of_handle[J->commandList] = {which, J->order, &r};
            }
        }
    }
    // (the faces' clusters: hr's (env_cube_frame_run's of this present: their setup fields and gather results the
    // engine's, their frames and headers hr's); none: closed ones (flags 0: the dispatch's gate), so the faces dispatch
    // none. The dispatch runs on the capture's programs here, recorded as kCluster ops; the renderer dispatches the
    // clusters at those ops)
    static agl::ViewFrustumCluster s_closed_clusters[0x40];
    if (M) {
        rec.clusters_guest = static_cast<uint64_t>(reinterpret_cast<uintptr_t>(M->pClusters));
        if (clusters && !clusters->objects.empty()) {
            M->pClusters = clusters->objects.data();
            if (M->clusterCount > clusters->objects.size()) M->clusterCount = u32(clusters->objects.size());
        } else {
            M->pClusters = s_closed_clusters;
            rec.note("clusters closed (%s)", clusters ? clusters->why.c_str() : "no hr clusters");
        }
        rec.cluster_count = M->clusterCount;
    }
    agl::ShaderLocationEntry locations[3][5] = {}, uniform_locations[3] = {};
    agl::ShaderProgram programs[3] = {};
    for (uint32_t v = 0; v < 3; v++) {
        programs[v].uniformCount = 1;
        programs[v].pUniformLocations = &uniform_locations[v];
        programs[v].storageCount = 5;
        programs[v].pStorageLocations = locations[v];
    }
    agl::ShaderProgramVariations cluster_variations{}, entry_variations{};
    cluster_variations.count = 2;
    cluster_variations.pPrograms = &programs[1];
    programs[0].pVariations = &cluster_variations;
    entry_variations.pDefault = &programs[0];
    agl::ShaderProgram entry{};
    entry.pVariations = &entry_variations;
    rec.cluster_programs = programs;
    KeyCallBackend backend;
    agl::JobHolder holder;
    holder.commandBuffer.SetBackend(&backend);
    g_rec = &rec;
    g_system_programs[agl::SystemShaderProgram::kViewFrustumCluster] = &entry;
    gsys::DrawEnvCubeCaptureGate(*S, holder, *V, g);
    g_system_programs[agl::SystemShaderProgram::kViewFrustumCluster] = nullptr;
    g_rec = nullptr;
    if (run.log.empty()) run.log = rec.have_query ? "the gate passed, no face" : "the gate closed";
    if (rec.next_flags != rec.flags.size()) run.listener_mismatch += (uint32_t)(rec.flags.size() - rec.next_flags);
    if (run.why.empty() && !run.missing.empty()) run.why = "the hand-over lacks " + std::to_string(run.missing.size()) + " addresses the port read";
    run.ran = run.why.empty();
    return run;
}

}  // namespace hr

// ---- N11: CubeManager::SetupFrame on env_cube_frame_setup's entry state (EB_ENV_CUBE_FRAME_IN) ----

namespace hr {
namespace {

static_assert(sizeof(CubeManager) == 0x12b8, "the manager as the hand-over sends it");
static_assert(sizeof(agl::env::CubeUnit) == 0x2d80 && sizeof(agl::env::CubeEntry) == 0x1c0 && sizeof(agl::ViewCamera) == 0x480);

/// The run the declared engine calls of SetupFrame record into
struct FrameRecorder {
    SegMirror& m;
    EnvCubeFrameRun& run;
    EnvCubeClusters* clusters;   // (hr's clusters, the manager's pClusters)
    std::vector<std::array<float, 12>> views;   // (view_camera_set's view per camera index, in call order)
    std::vector<uint32_t> view_index;
    std::vector<EnvCubeFaceCamera> pools;       // (ubo_view_pool_write's m21 per camera, in call order: cluster, m21, header)

    void note(const char* fmt, ...) __attribute__((format(printf, 2, 3))) {
        char b[160];
        va_list ap;
        va_start(ap, fmt);
        std::vsnprintf(b, sizeof b, fmt, ap);
        va_end(ap);
        if (!run.log.empty()) run.log += "; ";
        run.log += b;
    }
};
FrameRecorder* g_frame = nullptr;

/// The clusters SetupFrame takes when hr has none (no gate record of the present): closed (flags 0:
/// view_frustum_cluster_frame_begin's gate)
agl::ViewFrustumCluster s_closed_frame_clusters[0x40];

/// view_frustum_cluster_frame_begin's flag bits hr's definition reads and writes past ViewFrustumClusterFlag's: bit 2
/// the frame's (set there, cleared by ubo_view_small_block_write 0x80075d40), bit 3 cleared, bit 19 keeps the frustum
constexpr u32 kClusterFrameBits = 0xcu;
constexpr u32 kClusterFrameBegun = 0x4u;
constexpr u32 kClusterKeepFrustum = 0x80000u;

/// A word of the engine's cluster object bytes (the gate's copy)
uint32_t cluster_u32(const std::vector<uint8_t>& o, uint32_t at) {
    uint32_t v = 0;
    std::memcpy(&v, o.data() + at, 4);
    return v;
}
uint64_t cluster_u64(const std::vector<uint8_t>& o, uint32_t at) {
    uint64_t v = 0;
    std::memcpy(&v, o.data() + at, 8);
    return v;
}
float cluster_f32(const std::vector<uint8_t>& o, uint32_t at) {
    float v = 0.0f;
    std::memcpy(&v, o.data() + at, 4);
    return v;
}

/// hr's clusters from the gate's record g: count objects (at most 64) at guest (the engine's array, 0x600 each), each
/// with the engine's setup fields (the flags, the slice limit, the grid: view_frustum_cluster_init's, f_80c5e790) and
/// hr's storage blocks where the engine's has blocks; the inputs keep the engine's bytes and what the light gather left
/// (its counters, depth range and index list)
void build_clusters(EnvCubeClusters& c, uint32_t count, uint64_t guest, SegMirror& g) {
    const uint32_t n = count < 0x40 ? count : 0x40u;
    const uint8_t* all = n ? g.host(guest, sizeof(agl::ViewFrustumCluster) * n) : nullptr;
    if (!n) return void(c.why = "the manager has no clusters");
    if (!all) return void(c.why = "the gate's record lacks the clusters");
    c.objects.resize(n);
    c.clusterData.resize(n);
    c.boundingData.resize(n);
    c.inputs.resize(n);
    for (uint32_t k = 0; k < n; k++) {
        EnvCubeClusterInputs& in = c.inputs[k];
        in.guest = guest + uint64_t(sizeof(agl::ViewFrustumCluster)) * k;
        in.engine.assign(all + sizeof(agl::ViewFrustumCluster) * k, all + sizeof(agl::ViewFrustumCluster) * (k + 1));
        const std::vector<uint8_t>& o = in.engine;
        agl::ViewFrustumCluster& obj = c.objects[k];
        obj.flags = cluster_u32(o, 0x000);
        obj.maxZ = s32(cluster_u32(o, 0x00c));
        obj.sizeX = cluster_u32(o, 0x010);
        obj.sizeY = cluster_u32(o, 0x014);
        obj.sizeZ = cluster_u32(o, 0x018);
        in.clusterDataGuest = cluster_u64(o, 0x420);
        in.boundingGuest = cluster_u64(o, 0x428);
        in.occlusionGuest = cluster_u64(o, 0x5e8);
        if (in.clusterDataGuest) obj.pClusterData = &c.clusterData[k];
        if (in.boundingGuest) obj.pBoundingData = &c.boundingData[k];
        if (const uint8_t* b = in.clusterDataGuest ? g.host(in.clusterDataGuest, 0x90) : nullptr) in.clusterDataObject.assign(b, b + 0x90);
        if (const uint8_t* b = in.boundingGuest ? g.host(in.boundingGuest, 0x90) : nullptr) in.boundingObject.assign(b, b + 0x90);
        const uint32_t types = cluster_u32(o, 0x5d8);
        in.types = types < 16 ? types : 16u;
        if (const uint8_t* b = in.types ? g.host(cluster_u64(o, 0x5e0), 4u * in.types) : nullptr) std::memcpy(in.counters, b, 4u * in.types);
        const uint32_t index_size = std::min<uint32_t>(cluster_u32(o, 0x4b8 + 0x40), 0x1000u);
        if (const uint8_t* b = index_size ? g.host(cluster_u64(o, 0x4d0), index_size) : nullptr) in.indexList.assign(b, b + index_size);
    }
}

/// ubo_view_small_block_write 0x80075d40's part on a cluster hr's SetupFrame began a frame on (job_phase_per_list case 8
/// runs it on the manager's clusters, 0x80076a50): the frame bits cleared, the header (libs
/// agl::BuildViewFrustumClusterHeader: the setup fields and the gather's depth range from the engine's object, the
/// projection, near / far and fovy from hr's frame frustum) and the UBO (libs agl::WriteViewFrustumClusterUbo with hr's
/// frame view). The cluster's reserved header words stay the engine's
void build_cluster_header(agl::ViewFrustumCluster& obj, EnvCubeClusterInputs& in) {
    const std::vector<uint8_t>& o = in.engine;
    obj.flags = obj.flags & ~kClusterFrameBits;
    agl::ViewFrustumClusterParams p{};
    p.flags = obj.flags;
    p.maxZ = obj.maxZ;
    p.sizeX = s32(obj.sizeX);
    p.sizeY = s32(obj.sizeY);
    p.types = o[0x024];
    p.listStride = cluster_u32(o, 0x028);
    p.nearLimit = cluster_f32(o, 0x034);
    p.farLimit = cluster_f32(o, 0x038);
    p.flags3c = cluster_u32(o, 0x03c);
    p.depthMinMm = cluster_u32(o, 0x044);
    p.depthMaxMm = cluster_u32(o, 0x048);
    p.projScaleX = obj.frustum.projection.m[0][0];
    p.projScaleY = obj.frustum.projection.m[1][1];
    p.nearZ = obj.frustum.nearZ;
    p.farZ = obj.frustum.farZ;
    p.tanHalfFovy = obj.frustum.tanHalfFovy;
    agl::ViewFrustumClusterHeader h{};
    std::memcpy(&h, o.data() + 0x390, sizeof h);
    u32 lanes[16] = {};
    const bool any = agl::GatherViewFrustumClusterCounters(in.counters, s32(in.types), lanes);
    obj.sizeZ = u32(agl::BuildViewFrustumClusterHeader(p, any, h));
    obj.header = h;
    agl::WriteViewFrustumClusterUbo(h, obj.frustum.view, lanes, p.types, in.ubo);
    in.built = true;
}

/// The clusters' headers as the previous present left them (ubo_view_small_block_write's of that present: hr's where hr
/// built it, else the engine's at that present's gate), by the engine object's address: what each holds at the next
/// present's env_cube_frame_setup entry, which ubo_view_pool_write copies into the faces' m21
struct EndHeaders {
    long long present = -1;
    std::map<uint64_t, agl::ViewFrustumClusterHeader> headers;
};
EndHeaders s_end_headers;

/// The objects' headers at SetupFrame's entry, from the previous present's end (present - 1 only: else unknown)
void seed_entry_headers(EnvCubeClusters& c, long long present) {
    if (s_end_headers.present < 0 || s_end_headers.present + 1 != present) return;
    for (size_t k = 0; k < c.objects.size(); k++) {
        const auto it = s_end_headers.headers.find(c.inputs[k].guest);
        if (it == s_end_headers.headers.end()) continue;
        c.objects[k].header = it->second;
        c.inputs[k].entryHeader = true;
    }
}

/// After the present's headers: each cluster's for the next present (hr's built header, else the engine's at the gate)
void keep_end_headers(const EnvCubeClusters& c, long long present) {
    s_end_headers.present = present;
    s_end_headers.headers.clear();
    for (size_t k = 0; k < c.objects.size(); k++) {
        const EnvCubeClusterInputs& in = c.inputs[k];
        agl::ViewFrustumClusterHeader h{};
        if (in.built) h = c.objects[k].header;
        else std::memcpy(&h, in.engine.data() + 0x390, sizeof h);
        s_end_headers.headers[in.guest] = h;
    }
}

/// A pointer field as a guest address: the guest address of a relocated copy, else the value as the game held it
uint64_t guest_of(const SegMirror& m, const void* p) {
    if (!p) return 0;
    const uint64_t g = m.guest(p);
    return g ? g : static_cast<uint64_t>(reinterpret_cast<uintptr_t>(p));
}

void push64(std::vector<uint32_t>& w, uint64_t v) { w.push_back(uint32_t(v)), w.push_back(uint32_t(v >> 32)); }
template <class T> void push_bits(std::vector<uint32_t>& w, T v) {
    static_assert(sizeof(T) <= 4);
    uint32_t b = 0;
    std::memcpy(&b, &v, sizeof v);
    w.push_back(b);
}

/// The entry's words SetupFrame (and the pool's RequestUnit) write, pointers as guest addresses (to of each pointer)
std::vector<uint32_t> entry_words(const CubeEntry& e, uint64_t (*to)(const SegMirror&, const void*), const SegMirror& m) {
    std::vector<uint32_t> w;
    push64(w, to(m, e.pTarget)), push64(w, to(m, e.pTarget2)), push64(w, to(m, e.pUnit)), push64(w, to(m, e.pPool));
    push_bits(w, e.depthKind);
    for (f32 v : e.eye) push_bits(w, v);
    push_bits(w, e.nearZ), push_bits(w, e.farZ), push_bits(w, e.face), push_bits(w, e.cameraFace);
    push_bits(w, uint32_t(e.filterWhenDone)), push_bits(w, e.shPending), push_bits(w, uint32_t(e.cancelled));
    push64(w, reinterpret_cast<u64>(e.pFilter));
    push_bits(w, int32_t(e.faceBegin)), push_bits(w, int32_t(e.faceEnd));
    push_bits(w, e.viewport.bounds.x0), push_bits(w, e.viewport.bounds.y0), push_bits(w, e.viewport.bounds.x1), push_bits(w, e.viewport.bounds.y1);
    return w;
}
uint64_t raw_of(const SegMirror&, const void* p) { return static_cast<uint64_t>(reinterpret_cast<uintptr_t>(p)); }

/// A word list check: equal, or the differing words split into float rounding (within 4 ulps, the same sign), NaN
/// against NaN (the payload and sign a NaN carries depend on the float unit's operand order), a zero's sign (a sum that
/// cancels to zero: its sign depends on the order of the fused multiply-adds) and the rest
struct WordCheck {
    bool same = false;
    size_t rounding = 0, nan = 0, zero = 0, other = 0;
};

/// port_check of two word lists; when they differ, a second line gives the split (the first other words named)
WordCheck check_words(const std::string& item, long long present, const std::vector<uint32_t>& port, const std::vector<uint32_t>& engine) {
    WordCheck c;
    c.same = port_check(item.c_str(), present, port.data(), port.size() * 4, engine.data(), engine.size() * 4);
    if (c.same) return c;
    if (port.size() != engine.size()) return c.other = 1, c;
    const auto is_nan = [](uint32_t w) { return (w & 0x7f800000u) == 0x7f800000u && (w & 0x7fffffu) != 0; };
    std::string first;
    for (size_t k = 0; k < port.size(); k++) {
        const int32_t a = int32_t(port[k]), e = int32_t(engine[k]);
        if (a == e) continue;
        if ((a ^ e) >= 0 && std::abs(int64_t(a) - e) <= 4) c.rounding++;
        else if (is_nan(port[k]) && is_nan(engine[k])) c.nan++;
        else if (((port[k] | engine[k]) & 0x7fffffffu) == 0) c.zero++;
        else if (c.other++ < 6) {
            char t[56];
            std::snprintf(t, sizeof t, " word %zu (%08x, engine %08x)", k, uint32_t(a), uint32_t(e));
            first += t;
        }
    }
    std::fprintf(stderr, "hr port check: %s at present %lld: %zu words within 4 ulps, %zu NaN against NaN, %zu zeros' signs, %zu others:%s\n",
                 item.c_str(), present, c.rounding, c.nan, c.zero, c.other, first.empty() ? " none" : first.c_str());
    return c;
}

}  // namespace
}  // namespace hr

// ---- SetupFrame's declared engine calls: recorded (the engine's own effects not run unless named) ----

void agl::env::CubeUnitPoolMutex::Lock() { HR_STAND_IN(); }
void agl::env::CubeUnitPoolMutex::Unlock() { HR_STAND_IN(); }
// f_8353fd00: the entry's SH counter down by one; at zero f_8353f470 (the unit's SH update) runs, which hr does not
void agl::env::CubeEntry::UpdateSh() { HR_STAND_IN();
    const s32 before = shPending;
    shPending = before - 1;
    if (hr::g_frame)
        hr::g_frame->note("sh %#llx %d%s", (unsigned long long)hr::g_frame->m.guest(this), before,
                          shPending == 0 || before < 1 ? " (f_8353f470 not run)" : "");
}
void agl::env::CubeViewArray::WriteSceneView() { HR_STAND_IN();
    if (hr::g_frame) hr::g_frame->note("scene view");
}
void agl::env::CubeViewArray::WriteSystemTextureTable(u32) { HR_STAND_IN();
    if (hr::g_frame) hr::g_frame->note("system textures");
}
void agl::env::CubeViewArray::SetViewCamera(u32 index, const nn::util::MatrixRowMajor4x3f& view, sead::Projection&,
                                            const nn::util::MatrixRowMajor4x3f&, const u64*) {
    if (!hr::g_frame) return;
    std::array<float, 12> v;
    std::memcpy(v.data(), &view, sizeof v);
    hr::g_frame->views.push_back(v);
    hr::g_frame->view_index.push_back(index);
    hr::g_frame->note("camera %u", index);
}
// ubo_view_pool_write 0x80354ac0's part hr's faces take: the view's cluster header into the block's m21 (+0x100,
// 0x80354ff4..0x803552d4), the header the cluster holds now (SetupFrame's entry: the previous build's)
void agl::env::CubeViewArray::WriteViewPool(u32 index, ViewCamera* pView, const nn::util::MatrixRowMajor4x4f&, const sead::Frustum&, u32, u32) { HR_STAND_IN();
    if (!hr::g_frame) return;
    hr::EnvCubeFaceCamera pool;
    hr::EnvCubeClusters* cs = hr::g_frame->clusters;
    const ViewFrustumCluster* cluster = pView ? pView->pCluster : nullptr;
    if (cluster && cs && !cs->objects.empty()) {
        pool.cluster = s32(cluster - cs->objects.data());
        const hr::EnvCubeClusterInputs& in = cs->inputs[size_t(pool.cluster)];
        pool.m21 = in.entryHeader;
        if (pool.m21) pool.header = cluster->header;
    }
    hr::g_frame->pools.push_back(pool);
    hr::g_frame->note("view pool %u (cluster %d%s)", index, pool.cluster, pool.cluster >= 0 && !pool.m21 ? ", header unknown" : "");
}
// view_frustum_cluster_frame_begin 0x80365cf0 on hr's clusters: past its gate ((flags & 9) == 1) the grid bit 1 from the
// frustum's perspective flag (else bits 1 and 3 cleared), the frustum (its +0x08..+0x26a) copied unless bit 19, the
// frame bit 2 set. What else it does (the light counters cleared, the depth range reset, the index list's copy flipped) is
// the light gather's state, which hr takes from the gate's record
void agl::BeginViewFrustumClusterFrame(ViewFrustumCluster& cluster, const sead::Frustum& frustum) { HR_STAND_IN();
    hr::EnvCubeClusters* cs = hr::g_frame ? hr::g_frame->clusters : nullptr;
    const ptrdiff_t k = cs && !cs->objects.empty() ? &cluster - cs->objects.data() : -1;
    if (hr::g_frame) hr::g_frame->note("cluster %td", k);
    if ((cluster.flags & ViewFrustumClusterFlag::kGateMask) != ViewFrustumClusterFlag::kGateEnabled) return;
    const u32 flags = cluster.flags;
    u32 next = flags & ~(ViewFrustumClusterFlag::kGridEnabled | 0x8u);
    if ((frustum.flags & sead::Frustum::Flag_Perspective) != 0) next = flags | ViewFrustumClusterFlag::kGridEnabled;
    cluster.flags = next;
    const bool copy = (next & hr::kClusterKeepFrustum) == 0;
    if (copy) {
        const u64 engineVtable = cluster.frustum.engineVtable;
        cluster.frustum = frustum;
        cluster.frustum.engineVtable = engineVtable;
    }
    cluster.flags = cluster.flags | hr::kClusterFrameBegun;
    if (k >= 0 && size_t(k) < cs->inputs.size()) cs->inputs[size_t(k)].framed = copy;
}

namespace hr {

EnvCubeFrameRun env_cube_frame_run(const uint8_t* b, size_t n, long long present, const GuestObjects* go) {
    EnvCubeFrameRun run;
    run.present = present;
    ecf_header h;
    if (!b || n < sizeof h) return run.why = "a short hand-over", run;
    std::memcpy(&h, b, sizeof h);
    if (h.version != ECF_VERSION) return run.why = "hand-over version " + std::to_string(h.version), run;
    SegMirror m;
    std::vector<uint64_t> missing;
    m.missing = &missing;
    size_t o = sizeof h;
    for (uint32_t k = 0; k < h.segments; k++) {
        ecf_segment s;
        if (o + sizeof s > n) return run.why = "a short segment", run;
        std::memcpy(&s, b + o, sizeof s);
        const size_t need = sizeof s + ((size_t(s.size) + 7) & ~size_t(7));
        if (o + need > n) return run.why = "a short segment", run;
        m.add(s.address, b + o + sizeof s, s.size);
        o += need;
    }
    CubeManager* M = reinterpret_cast<CubeManager*>(m.host(h.manager, sizeof(CubeManager)));
    if (!M) return run.why = "no manager", run;

    // (the objects SetupFrame follows, each pointer relocated by its field)
    if (M->entryCount < 0 || M->entryCount > 0x40 || M->views.viewCount > 0x40 || M->keyCount > 0x40)
        return run.why = "counts past the hand-over's (entries " + std::to_string(M->entryCount) + ", views " +
                         std::to_string(M->views.viewCount) + ", records " + std::to_string(M->keyCount) + ")", run;
    const uint32_t ne = uint32_t(M->entryCount);
    agl::env::CubeUnitPool& P = M->pool;
    const auto fix_ref = [&m](agl::env::CubeTargetRef& ref) {
        if (agl::env::CubeTarget* t = m.fix(ref.pTarget, sizeof(agl::env::CubeTarget)))
            for (const agl::env::CubeSurface* const& s : t->renderBuffer.pSurfaces) m.fix(s, sizeof(agl::env::CubeSurface));
    };
    const auto fix_target = [&m, &fix_ref](agl::env::CubeTargetRef* const& field) {
        if (agl::env::CubeTargetRef* r = m.fix(field, sizeof(agl::env::CubeTargetRef))) fix_ref(*r);
    };
    const auto fix_unit = [&m](agl::env::CubeUnit* const& unit) {
        if (agl::env::CubeUnit* u = m.fix(unit, sizeof(agl::env::CubeUnit))) m.fix(u->pTexture, sizeof(agl::env::CubeTextureHeader));
    };
    if (const uint32_t nt = P.targetCount < ne ? P.targetCount : ne) {
        if (u8* targets = m.fix(P.pTargets, 0x420u * nt))
            for (uint32_t i = 0; i < nt; i++) {
                fix_ref(*reinterpret_cast<agl::env::CubeTargetRef*>(targets + 0x420u * i));
            }
    }
    CubeEntry* es = ne ? m.fix(M->pEntries, sizeof(CubeEntry) * ne) : nullptr;
    for (uint32_t i = 0; i < ne; i++) {
        fix_unit(es[i].pUnit);
        fix_target(es[i].pTarget);
        if (es[i].pUnit && (!es[i].pTarget || !es[i].pTarget->pTarget)) return run.why = "an entry with a unit and no target", run;
    }
    if (P.requestCount > 0) {   // (the request ring: the nodes RequestUnit pops, each in its unit)
        if (P.requestCount > 0x40) return run.why = "requests past the hand-over's", run;
        agl::env::CubeListNode* node = &P.requests;
        for (s32 k = 0; k <= P.requestCount; k++) {
            m.fix(node->pPrev, sizeof(agl::env::CubeListNode));
            agl::env::CubeListNode* next = m.fix(node->pNext, sizeof(agl::env::CubeListNode));
            if (!next || next == &P.requests) break;
            const uint64_t unit_guest = m.guest(next) - uint64_t(int64_t(P.requestNodeOffset));
            auto* unit = reinterpret_cast<agl::env::CubeUnit*>(reinterpret_cast<u8*>(next) - P.requestNodeOffset);
            if (m.host(unit_guest, sizeof(agl::env::CubeUnit)) != reinterpret_cast<u8*>(unit)) return run.why = "a request node outside its unit", run;
            m.fix(unit->pTexture, sizeof(agl::env::CubeTextureHeader));
            node = next;
        }
    }
    const uint32_t nv = M->views.viewCount;
    agl::ViewCamera* views = nv ? m.fix(M->views.pViews, sizeof(agl::ViewCamera) * nv) : nullptr;
    // (the view blocks' screen members: SetupFrame writes them into the current CPU copy, here into hr's; their guest
    // addresses for the check)
    static const agl::UniformBlockMember kNoMembers[3] = {};
    static const agl::UniformBlockLayout kNoLayout{kNoMembers};
    std::vector<agl::env::CubeViewScreen> screens(nv ? nv : 1);
    std::vector<uint64_t> screen_guest(nv, 0);
    for (uint32_t i = 0; i < nv; i++) {
        agl::UniformBlock& blk = views[i].viewBlock;
        const agl::UniformBlockLayout*& field = blk.GetLayoutRef();
        const agl::UniformBlockLayout* layout = m.fix(field, sizeof *field);
        const bool has = layout && m.fix(layout->pMembers, 3 * sizeof(agl::UniformBlockMember));
        if (!has) blk.SetLayout(&kNoLayout);
        const u32 offset = blk.GetLayout()->pMembers[agl::env::kCubeViewMemberScreen].offset;
        if (blk.GetCpuAddress() && has) screen_guest[i] = reinterpret_cast<uintptr_t>(blk.GetCpuAddress()) + offset;
        blk.SetCpuAddress(reinterpret_cast<u8*>(&screens[i]) - offset);
    }
    const uint32_t nr = M->keyCount;
    m.fix(M->pKeys, sizeof(gsys::RenderPassKey) * (nr ? nr : 1));   // (a record past the count is record 0)
    const uint64_t clusters_guest = guest_of(m, M->pClusters);
    if (!missing.empty()) {
        char t[64];
        std::snprintf(t, sizeof t, "the hand-over lacks %zu addresses (the first %#llx)", missing.size(), (unsigned long long)missing[0]);
        return run.why = t, run;
    }

    // (the gate's record of the same present, unrelocated (its pointers the game's): the check values, and the clusters'
    // game-logic state as the faces' dispatch reads it)
    const GuestObjects::Range* gate = nullptr;
    if (go)
        for (const GuestObjects::Range* r : go->records(GuestTag::kEnvCube)) {
            uint32_t kind = 1;
            if (r->bytes.size() >= 24) std::memcpy(&kind, r->bytes.data(), 4);
            if (kind == 0) gate = r;
        }
    SegMirror g;
    Record gr;
    const CubeManager* GM = nullptr;
    std::string gate_why;
    if (!go || go->present != present || !gate) {
        gate_why = !go ? "no guest objects" : go->present != present ? "the guest objects are of present " + std::to_string(go->present)
                                                                    : "no gate record (kEnvCube kind 0)";
    } else {
        gr.kind = 0;
        std::memcpy(&gr.nseg, gate->bytes.data() + 4, 4), std::memcpy(&gr.a, gate->bytes.data() + 8, 8);
        gr.bytes = &gate->bytes;
        if (!parse_segments(gr, g)) {
            gate_why = "a short gate record";
        } else {
            const uint64_t gm = g.get<uint64_t>(gr.a + 0x1f0);
            GM = reinterpret_cast<const CubeManager*>(g.host(gm, sizeof(CubeManager)));
            if (gm != h.manager || !GM) {
                char t[96];
                std::snprintf(t, sizeof t, "the gate's manager %#llx is not the hand-over's %#llx", (unsigned long long)gm, (unsigned long long)h.manager);
                gate_why = t, GM = nullptr;
            }
        }
    }
    // (the manager's clusters: hr's, from the gate's record; without one closed ones)
    auto clusters = std::make_shared<EnvCubeClusters>();
    if (GM) build_clusters(*clusters, M->clusterCount, clusters_guest, g);
    else clusters->why = gate_why;
    if (!clusters->objects.empty()) {
        M->pClusters = clusters->objects.data();
        M->clusterCount = u32(clusters->objects.size());
    } else {
        for (agl::ViewFrustumCluster& c : s_closed_frame_clusters) c = agl::ViewFrustumCluster{};
        M->pClusters = s_closed_frame_clusters;
        if (M->clusterCount > 0x40) M->clusterCount = 0x40;
    }
    run.clusters = clusters;
    seed_entry_headers(*clusters, present);
    // (the views' clusters [view+0x2d8] (f_80c5e790 0x80c5ea64: view k's is cluster k when the cluster parameters enable
    // them): hr's objects, else none (WriteViewPool then leaves the default m21))
    for (uint32_t i = 0; i < nv; i++) {
        const uint64_t c = guest_of(m, views[i].pCluster);
        const uint64_t at = c - clusters_guest;
        const size_t index = size_t(at / sizeof(agl::ViewFrustumCluster));
        views[i].pCluster = nullptr;
        if (c && c >= clusters_guest && at % sizeof(agl::ViewFrustumCluster) == 0 && index < clusters->inputs.size()) {
            views[i].pCluster = &clusters->objects[index];
        } else if (c) {
            char t[96];
            std::snprintf(t, sizeof t, "view %u: cluster %#llx not hr's (m21 default)", i, (unsigned long long)c);
            run.log += run.log.empty() ? t : std::string("; ") + t;
        }
    }

    agl::env::CubeFrameConstants k;
    k.rotation = h.rotation;
    k.zScale = h.z_scale;
    k.zOffset = h.z_offset;
    k.depthMode = h.depth_mode;
    k.pUnk470Source = reinterpret_cast<const u64*>(static_cast<uintptr_t>(h.unk470_source));
    k.pFaceTable = h.face_table;
    FrameRecorder rec{m, run, clusters.get(), {}, {}, {}};
    g_frame = &rec;
    M->SetupFrame(k);
    g_frame = nullptr;
    for (size_t i = 0; i < clusters->objects.size(); i++)
        if (clusters->inputs[i].framed) build_cluster_header(clusters->objects[i], clusters->inputs[i]);
    keep_end_headers(*clusters, present);

    // (the face cameras: camera k is the k-th face of the entries with a unit, from faceBegin to faceEnd (at most 6), as
    // SetupFrame's camera loop walks them when it gave any face)
    uint32_t camera = 0;
    if (M->faceCount != 0)
        for (uint32_t i = 0; i < ne; i++) {
            const CubeEntry& e = es[i];
            if (!e.pUnit) continue;
            for (s32 face = e.faceBegin; face < (e.faceEnd < 6 ? e.faceEnd : 6); face++, camera++) {
                if (camera >= rec.views.size()) break;
                EnvCubeFaceCamera c;
                c.entry = m.guest(&e), c.face = uint32_t(face), c.index = rec.view_index[camera];
                std::memcpy(c.view, rec.views[camera].data(), sizeof c.view);
                c.near_ = e.pUnit->nearZ, c.far_ = e.pUnit->farZ;
                if (camera < rec.pools.size()) c.cluster = rec.pools[camera].cluster, c.m21 = rec.pools[camera].m21, c.header = rec.pools[camera].header;
                run.cameras.push_back(c);
            }
        }
    if (camera != rec.views.size()) {
        run.why = "the camera loop's faces (" + std::to_string(camera) + ") are not the cameras set (" + std::to_string(rec.views.size()) + ")";
        run.cameras.clear();
        return run;
    }
    run.ran = true;

    // (the check: the gate's record of the same present, read before SetupFrame (gate_why: why there is none))
    if (!GM) return run.check = gate_why, run;
    run.checked = true;
    std::string summary;
    const auto item = [&](const char* what, const std::vector<uint32_t>& port, const std::vector<uint32_t>& engine) {
        const WordCheck c = check_words(std::string("env cube frame: ") + what, present, port, engine);
        run.differ += !c.same;
        run.differ_other += c.other != 0;
        char t[96] = " equal";
        if (!c.same) std::snprintf(t, sizeof t, " DIFFER (%zu within 4 ulps, %zu NaN, %zu zero signs, %zu other)", c.rounding, c.nan, c.zero, c.other);
        summary += std::string(summary.empty() ? "" : ", ") + what + t;
    };
    {   // (faceCount, cameraCount, the LOD, the active flag, the camera list as guest addresses)
        std::vector<uint32_t> pw, ew;
        for (const CubeManager* x : {static_cast<const CubeManager*>(M), GM}) {
            std::vector<uint32_t>& w = x == M ? pw : ew;
            push_bits(w, int32_t(x->faceCount)), push_bits(w, x->cameraCount), push_bits(w, x->cameraLod);
            push_bits(w, uint32_t(x->flags & agl::env::CubeManagerFlag::kActive));
            for (s32 i = 0; i < x->cameraCount && i < 64; i++) push64(w, x == M ? guest_of(m, x->cameraFrustums[i]) : raw_of(m, x->cameraFrustums[i]));
        }
        item("faces and cameras", pw, ew);
    }
    {   // (the entries)
        std::vector<uint32_t> pw, ew;
        const auto* GE = GM->entryCount == M->entryCount && ne ? reinterpret_cast<const CubeEntry*>(g.host(guest_of(m, es), sizeof(CubeEntry) * ne)) : nullptr;
        for (uint32_t i = 0; i < ne && GE; i++) {
            const std::vector<uint32_t> a = entry_words(es[i], guest_of, m), e = entry_words(GE[i], raw_of, g);
            pw.insert(pw.end(), a.begin(), a.end()), ew.insert(ew.end(), e.begin(), e.end());
        }
        if (ne && !GE) summary += std::string(summary.empty() ? "" : ", ") + "entries not in the gate's record";
        else item("entries", pw, ew);
    }
    const uint32_t cams = M->cameraCount > 0 ? uint32_t(M->cameraCount) : 0u;
    {   // (the face records SetupFrame writes: +0x78..+0xbf of records 0 .. 2 x cameras)
        const uint32_t nrec = std::min(2 * cams, nr);
        const auto* GR = nrec ? reinterpret_cast<const uint8_t*>(g.host(guest_of(m, M->pKeys), sizeof(gsys::RenderPassKey) * nrec)) : nullptr;
        std::vector<uint32_t> pw, ew;
        const auto* PR = reinterpret_cast<const uint8_t*>(M->pKeys);
        for (uint32_t r = 0; r < nrec && GR; r++)
            for (uint32_t at = 0x78; at < 0xc0; at += 4) {
                uint32_t a, e;
                std::memcpy(&a, PR + 0xc0 * r + at, 4), std::memcpy(&e, GR + 0xc0 * r + at, 4);
                pw.push_back(a), ew.push_back(e);
            }
        if (nrec && !GR) summary += std::string(summary.empty() ? "" : ", ") + "records not in the gate's record";
        else item("face records", pw, ew);
    }
    {   // (the face cameras: the view view_camera_set copies to the view k's +0x00; the screen members)
        std::vector<uint32_t> pv, ev, ps, es2;
        uint32_t unchecked = 0;
        for (const EnvCubeFaceCamera& c : run.cameras) {
            const uint32_t vi = c.index < nv ? c.index : 0u;
            const uint8_t* gv = g.host(guest_of(m, views) + sizeof(agl::ViewCamera) * vi, 0x30);
            if (!gv) {
                unchecked++;
                continue;
            }
            for (uint32_t w = 0; w < 12; w++) {
                uint32_t a, e;
                std::memcpy(&a, &c.view[w], 4), std::memcpy(&e, gv + 4 * w, 4);
                pv.push_back(a), ev.push_back(e);
            }
            const uint8_t* gs = screen_guest.size() > vi && screen_guest[vi] ? g.host(screen_guest[vi], 0x20) : nullptr;
            if (!gs) {
                unchecked++;
                continue;
            }
            for (uint32_t w = 0; w < 8; w++) {
                uint32_t a, e;
                std::memcpy(&a, reinterpret_cast<const uint8_t*>(&screens[vi]) + 4 * w, 4), std::memcpy(&e, gs + 4 * w, 4);
                ps.push_back(a), es2.push_back(e);
            }
        }
        item("face cameras", pv, ev);
        item("view screens", ps, es2);
        if (unchecked) summary += ", " + std::to_string(unchecked) + " camera / screen members not in the gate's record";
    }
    // (the clusters hr began a frame on and built a header for, against the engine's objects at the gate: the frame
    // frustum (+0x78..+0x2d9: view_frustum_cluster_frame_begin's copy), then the flags, the slice count +0x18 and the
    // header +0x390 (ubo_view_small_block_write's). Not checked here: the light gather's results (the engine's, inputs)
    // and the dispatch's ClusterData (the GPU's; the engine's is not read back for the faces))
    uint32_t framed = 0, built = 0, occlusion = 0;
    {
        std::vector<uint32_t> pf, ef, ph, eh;
        for (size_t i = 0; i < clusters->objects.size(); i++) {
            const EnvCubeClusterInputs& in = clusters->inputs[i];
            framed += in.framed, occlusion += in.occlusionGuest != 0;
            if (!in.built) continue;
            built++;
            const agl::ViewFrustumCluster& obj = clusters->objects[i];
            const auto* fr = reinterpret_cast<const uint8_t*>(&obj.frustum);
            for (uint32_t at = 0x08; at < 0x26c; at += 4) {
                uint32_t a = 0, e = 0;
                std::memcpy(&a, fr + at, at + 4 <= 0x26a ? 4 : 2), std::memcpy(&e, in.engine.data() + 0x70 + at, at + 4 <= 0x26a ? 4 : 2);
                pf.push_back(a), ef.push_back(e);
            }
            ph.push_back(obj.flags), eh.push_back(cluster_u32(in.engine, 0x000));
            ph.push_back(obj.sizeZ), eh.push_back(cluster_u32(in.engine, 0x018));
            const auto* hb = reinterpret_cast<const uint8_t*>(&obj.header);
            for (uint32_t at = 0; at < sizeof(agl::ViewFrustumClusterHeader); at += 4) {
                uint32_t a = 0;
                std::memcpy(&a, hb + at, 4);
                ph.push_back(a), eh.push_back(cluster_u32(in.engine, 0x390 + at));
            }
        }
        if (built) {
            item("cluster frames", pf, ef);
            item("cluster headers", ph, eh);
        }
    }
    char t[256];
    std::snprintf(t, sizeof t, " (faces %d, cameras %d, %zu face cameras; clusters at %#llx: %zu hr's, %u framed, %u built, %u with an occlusion depth hr lacks%s%s)",
                  int(M->faceCount), M->cameraCount, run.cameras.size(), (unsigned long long)clusters_guest, clusters->objects.size(), framed, built,
                  occlusion, clusters->why.empty() ? "" : "; ", clusters->why.c_str());
    run.check = summary + t;
    return run;
}

}  // namespace hr
