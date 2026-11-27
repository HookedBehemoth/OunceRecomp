#include "env_cube_port.h"

#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <deque>
#include <map>

#include "guest_objects.h"
#include "port/render/env_cube_capture.h"

namespace hr {

namespace {

namespace pr = port::render;

/// The hand-over's segments as guest memory (writable: the port's own writes land in them). An address no segment holds
/// reads as zero and is listed in missing
struct SegMemory final : pr::GuestMemory {
    std::multimap<uint64_t, std::vector<uint8_t>> segs;
    size_t largest = 0;
    std::vector<uint64_t>* missing = nullptr;
    std::deque<std::vector<uint8_t>> scratch;

    void add(uint64_t a, const uint8_t* b, size_t n) {
        segs.emplace(a, std::vector<uint8_t>(b, b + n));
        if (n > largest) largest = n;
    }
    uint8_t* find(uint64_t a, size_t n) {
        for (auto it = segs.upper_bound(a); it != segs.begin();) {
            --it;
            if (a - it->first > largest) break;
            if (a + n <= it->first + it->second.size()) return it->second.data() + (a - it->first);
        }
        return nullptr;
    }
    uint8_t* at(uint64_t a, size_t n) override {
        if (uint8_t* p = find(a, n)) return p;
        if (missing && missing->size() < 64) missing->push_back(a);
        scratch.emplace_back(n < 64 ? 64 : n, 0);
        return scratch.back().data();
    }
    template <class T> T get(uint64_t a) {
        T v{};
        if (const uint8_t* p = find(a, sizeof v)) std::memcpy(&v, p, sizeof v);
        return v;
    }
};

struct Record {
    uint32_t kind = 0, nseg = 0;
    uint64_t a = 0, b = 0;
    const std::vector<uint8_t>* bytes = nullptr;
};

bool parse_segments(const Record& r, SegMemory& m) {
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

struct RecordHooks final : pr::EnvCubeHooks {
    SegMemory& m;
    EnvCubeRun& run;
    uint64_t query_result = 0;
    bool have_query = false;
    std::vector<std::pair<uint32_t, uint32_t>> flags;   // (phase, the flags after), the engine's, in order
    size_t next_flags = 0;
    uint64_t manager = 0;

    RecordHooks(SegMemory& mem, EnvCubeRun& r) : m(mem), run(r) {}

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
    /// The entry whose face target is t (T = [[E+0x150]+0x10]) and whose face counter is face
    uint64_t entry_of(uint64_t t, uint32_t face) {
        const int32_t n = m.get<int32_t>(manager + 0xee8);
        const uint64_t e0 = m.get<uint64_t>(manager + 0xef0);
        uint64_t any = 0;
        for (int32_t i = 0; i < n && i < 0x40; i++) {
            const uint64_t e = e0 + 0x1c0ull * (uint32_t)i;
            if (m.get<uint64_t>(m.get<uint64_t>(e + 0x150) + 0x10) != t) continue;
            if (m.get<uint32_t>(e + 0x18c) == face) return e;
            any = any ? any : e;
        }
        return any;
    }

    uint64_t gate_query(uint64_t fn, uint64_t object, uint64_t) override {
        note("query %#llx(%#llx) = %#llx%s", (unsigned long long)fn, (unsigned long long)object, (unsigned long long)query_result,
             have_query ? "" : " (no engine result)");
        if (!have_query) run.why = "the gate's query ran in hr, not in the engine (no kind 1 record)";
        return query_result;
    }
    void cubemap_filter(uint64_t e) override { note("filter %#llx", (unsigned long long)e), op(EnvCubeOp::kFilter).entry = e; }
    void entry_release(uint64_t e) override { note("release %#llx", (unsigned long long)e), op(EnvCubeOp::kRelease).entry = e; }
    void cluster_dispatch(uint64_t c) override { note("cluster %#llx", (unsigned long long)c), op(EnvCubeOp::kCluster).entry = c; }
    void clear(uint64_t, uint32_t w3, uint64_t x4, const pr::EnvCubeViewport& vp, uint32_t depth) override {
        EnvCubeOp& o = op(EnvCubeOp::kClear);
        o.a = w3, o.depth = depth;
        if (w3 & 1) std::memcpy(o.colour, m.at(x4, 16), 16);
        note("clear w3 %u depth %#x vp mode %d", w3, depth, vp.mode);
    }
    uint32_t listener(uint64_t, uint64_t fn, const pr::EnvCubeListenerInfo& info) override {
        op(EnvCubeOp::kListener).a = info.phase;
        uint32_t f = info.flags;
        if (next_flags < flags.size() && flags[next_flags].first == info.phase) f = flags[next_flags++].second;
        else run.listener_mismatch++;
        note("listener %#llx phase %u flags %u -> %u", (unsigned long long)fn, info.phase, info.flags, f);
        return f;
    }
    void key_draw(uint64_t object, const pr::EnvCubeKeyArgs& a) override {
        const uint32_t which = a.key == object - 0x258 + 0x48 ? 0u : 1u;
        op(EnvCubeOp::kKeyDraw).a = which;
        note("key %u", which);
    }
    void end_listener(uint64_t, uint64_t fn, uint64_t, uint32_t face) override { note("end listener %#llx face %u", (unsigned long long)fn, face); }
    void end_target(uint64_t t) override {
        const bool copy = (m.get<uint8_t>(t + 0x7a8) >> 5 & 1) && m.get<uint64_t>(t + 0x1f8) != 0;
        op(EnvCubeOp::kFaceEnd).a = copy;
        note("end target%s", copy ? " (with its copy)" : "");
    }
    void barrier(uint32_t bits) override { note("barrier %#x", bits); }
    void dta_free(uint64_t, uint64_t) override { note("dta free"); }
    void target_vcall(uint64_t, uint64_t fn, uint64_t arg) override { note("target %#llx(%#llx)", (unsigned long long)fn, (unsigned long long)arg); }
    void depth_target(uint64_t, uint32_t kind, const uint8_t*) override { note("depth target kind %u", kind); }
    void cube_clear_array(uint64_t, uint64_t, uint32_t levels, uint32_t first) override {
        op(EnvCubeOp::kCubeClear).a = first;
        note("cube clear array levels %u first %u", levels, first);
    }
    void cube_clear(uint64_t, uint32_t layer) override {
        op(EnvCubeOp::kCubeClear).a = layer;
        note("cube clear %u", layer);
    }
    void camera_update(uint64_t, uint64_t fn) override { note("camera %#llx", (unsigned long long)fn); }
    void depth_alloc(uint64_t, uint32_t w2) override { note("depth alloc %u", w2); }
    void face_op(uint64_t t, uint32_t face) {
        EnvCubeOp& o = op(EnvCubeOp::kFace);
        const uint64_t e = entry_of(t, face);
        o.face = face, o.entry = e;
        for (int k = 0; k < 3; k++) o.eye[k] = m.get<float>(e + 0x178 + 4 * k);
        o.near_ = m.get<float>(e + 0x184), o.far_ = m.get<float>(e + 0x188);
        note("face %u (entry %#llx)", face, (unsigned long long)e);
    }
    void cube_face_array(uint64_t t, uint32_t w2, uint32_t face, uint32_t) override { note("array element %u", w2), face_op(t, face); }
    void cube_face(uint64_t t, uint32_t face, uint32_t) override { face_op(t, face); }
    void viewport_scissor(uint64_t, uint64_t) override {}
    void draw_state(const pr::EnvCubeDrawState& s) override { note("bake state blend %u", s.blend_value); }
    void program_bind(uint64_t p) override { note("bake program %#llx", (unsigned long long)p); }
    void bind_matrix44(uint64_t, const float[4][4]) override {}
    void bind_matrix34(uint64_t, const float[3][4]) override {}
    void bind_float(uint64_t, uint32_t, uint32_t) override {}
    void vertex_array(uint64_t) override {}
    void bind_vec4(uint64_t, const uint32_t[4]) override {}
    void bind_block(uint64_t, uint64_t) override {}
    void bind_flag(uint64_t, uint32_t) override {}
    void program_lock(uint64_t) override {}
    void texture_bind(uint64_t, uint32_t) override {}
    void program_flush(uint64_t) override {}
    void mesh_draw(uint64_t, uint32_t count) override {
        op(EnvCubeOp::kBakeDraw).a = count;
        note("bake draw %u", count);
    }
};

}  // namespace

EnvCubeRun env_cube_port_run(const GuestObjects* go) {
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
    SegMemory m;
    m.missing = &run.missing;
    if (!parse_segments(recs[last], m)) return run.why = "a short env cube record", run;
    RecordHooks h(m, run);
    for (size_t i = last + 1; i < recs.size() && recs[i].kind != 0; i++)
        if (recs[i].kind == 1) {
            if (!parse_segments(recs[i], m)) return run.why = "a short env cube query record", run;
            h.query_result = recs[i].a, h.have_query = true;
        } else if (recs[i].kind == 2) {
            h.flags.emplace_back((uint32_t)recs[i].a, (uint32_t)recs[i].b);
        }
    const uint64_t s = recs[last].a, v = recs[last].b;
    h.manager = m.get<uint64_t>(s + 0x1f0);
    pr::env_cube_capture_gate(m, s, v, h);
    if (run.log.empty()) run.log = h.have_query ? "the gate passed, no face" : "the gate closed";
    if (h.next_flags != h.flags.size()) run.listener_mismatch += (uint32_t)(h.flags.size() - h.next_flags);
    if (run.why.empty() && !run.missing.empty()) run.why = "the hand-over lacks " + std::to_string(run.missing.size()) + " addresses the port read";
    run.ran = run.why.empty();
    return run;
}

}  // namespace hr
