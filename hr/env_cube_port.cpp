#include "env_cube_port.h"

#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <deque>
#include <map>

#include "guest_objects.h"
#include "port/render/env_cube_capture.h"
#include "port/render/pass_key_draw.h"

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
    // (pass_key_draw on its port: the key K the caller built (0xe0 bytes at a host address of its own), the holder's
    // command buffer a scratch word; the queue's key records and jobs from the capture)
    struct KeyHooks final : pr::KeyDrawHooks {
        RecordHooks& r;
        EnvCubeOp* o = nullptr;
        explicit KeyHooks(RecordHooks& rh) : r(rh) {}
        uint32_t observer_enabled(uint64_t fn, uint64_t) override {
            r.note("key draw: the observer's enabled slot %#llx (not answered: 0)", (unsigned long long)fn);
            return 0;
        }
        void observer_notify(uint64_t, uint64_t, const pr::KeyDrawEvent&) override {}
        void call_commands(uint64_t, int32_t n, const uint64_t* handles) override {
            for (int32_t i = 0; i < n; i++) {
                const auto j = r.job_of_handle.find(handles[i]);
                if (j == r.job_of_handle.end()) r.note("key draw: a command list of no captured job");
                else o->job_starts.push_back(r.m.get<int32_t>(j->second + 0x68));
            }
        }
        void draw_inline(uint64_t, uint64_t, uint64_t, uint64_t, uint64_t, uint64_t, uint64_t) override { o->inline_path = true; }
    };
    std::map<uint64_t, uint64_t> job_of_handle;   // (a recorded job's command list [J+0x50] -> J)
    uint64_t scratch_next = 0xfffe000000000000ull;
    uint64_t scratch(size_t n) {
        const uint64_t a = scratch_next;
        scratch_next += (n + 0xff) & ~size_t(0xff);
        std::vector<uint8_t> z(n, 0);
        m.add(a, z.data(), n);
        return a;
    }
    void key_draw(uint64_t object, const pr::EnvCubeKeyArgs& a) override {
        const uint32_t which = a.key == object - 0x258 + 0x48 ? 0u : 1u;
        EnvCubeOp& o = op(EnvCubeOp::kKeyDraw);
        o.a = which, o.entry = a.key;
        // (K: the args as pass_key_draw reads them (0xe0 bytes, shadow::PassCallKey's layout))
        uint8_t kb[0xe0] = {};
        std::memcpy(kb, a.setup, 0x88), std::memcpy(kb + 0x88, &a.viewport_vtable, 8), std::memcpy(kb + 0x90, a.s90, 0x10);
        std::memcpy(kb + 0xa0, &a.a0, 8), std::memcpy(kb + 0xa8, &a.a8, 4), std::memcpy(kb + 0xb0, a.b0, 0x10);
        std::memcpy(kb + 0xc0, &a.key, 8), std::memcpy(kb + 0xc8, &a.c8, 8), std::memcpy(kb + 0xd0, &a.d0, 8), std::memcpy(kb + 0xd8, &a.d8, 4);
        const uint64_t K = scratch(0xe0);
        std::memcpy(m.at(K, 0xe0), kb, 0xe0);
        const uint64_t holder = scratch(0xe0), cmd = scratch(0x20);
        std::memcpy(m.at(holder + 0xd8, 8), &cmd, 8);
        // (the probe key it is: the setup [M+0x250] + 0xc0 k whose first 0x70 bytes are K's and whose queue is K's (the pass
        // setup cuts key k on queue M+0x48 + 0x100 (k & 1), pass_setup.h))
        const uint32_t nk = m.get<uint32_t>(manager + 0x248);
        const uint64_t setups = m.get<uint64_t>(manager + 0x250);
        for (uint32_t k = 0; k < nk && k < 0x40 && !o.key_guest; k++)
            if (const uint8_t* sb = m.find(setups + 0xc0ull * k, 0x70);
                sb && std::memcmp(sb, kb, 0x70) == 0 && a.key == manager + 0x48 + 0x100ull * (k & 1))
                o.key_guest = setups + 0xc0ull * k;
        // (the queue's recorded jobs by command list)
        job_of_handle.clear();
        const int32_t nrec = m.get<int32_t>(a.key + 0x40);
        const uint64_t recs = m.get<uint64_t>(a.key + 0x38);
        for (int32_t k = 0; k < nrec && k < 256; k++) {
            const int32_t nj = m.get<int32_t>(recs + 0xe0ull * k + 0xc8);
            const uint64_t jl = m.get<uint64_t>(recs + 0xe0ull * k + 0xd0);
            for (int32_t j = 0; j < nj && j < 255; j++)
                if (const uint64_t J = m.get<uint64_t>(jl + 8ull * j)) job_of_handle[m.get<uint64_t>(J + 0x50)] = J;
        }
        KeyHooks kh(*this);
        kh.o = &o;
        pr::pass_key_draw(m, object, holder, K, kh);
        std::string js;
        for (int32_t s0 : o.job_starts) js += " " + std::to_string(s0);
        note("key %u (pass_key_draw: key %#llx, %s; jobs at%s)", which, (unsigned long long)o.key_guest, o.inline_path ? "the inline path" : "its record",
             js.c_str());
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
    {   // (the cube pass and its queues as the gate saw them: logged)
        const uint64_t M = h.manager;
        char b[320];
        std::snprintf(b, sizeof b, "manager %#llx: pass X+0x258 view slot %u, views %u at %#llx; queues X+0x48 %d records, X+0x148 %d; face set "
                      "key lists %#llx %#llx; faces %d",
                      (unsigned long long)M, m.get<uint8_t>(M + 0x260), m.get<uint32_t>(M + 0x268), (unsigned long long)m.get<uint64_t>(M + 0x270),
                      m.get<int32_t>(M + 0x48 + 0x2c), m.get<int32_t>(M + 0x148 + 0x2c), (unsigned long long)m.get<uint64_t>(M + 0xf18 + 0x218),
                      (unsigned long long)m.get<uint64_t>(M + 0xf18 + 0x220), m.get<int32_t>(M + 0xf18));
        run.state = b;
        // (the queue M+0x48's records: their items' path flags w[SI+0x54] bit 1 (kViewList) and the item's list of the view
        // slot [SI+0x78] + 0x18 vs: its LOD byte +0x10, flags +0x11, runs +0)
        const uint8_t vs = m.get<uint8_t>(M + 0x260);
        const int32_t nr = m.get<int32_t>(M + 0x48 + 0x2c);
        const uint64_t RA = m.get<uint64_t>(M + 0x48 + 0x20);
        uint32_t viewlist = 0, have = 0, culled = 0, lod_set = 0, runs = 0;
        std::map<uint32_t, uint32_t> lods;
        for (int32_t j = 0; j < nr && j < 4096; j++) {
            const uint64_t r = m.get<uint64_t>(RA + 8ull * j), SI = m.get<uint64_t>(r + 0x10);
            if (!SI) continue;
            viewlist += m.get<uint32_t>(SI + 0x54) >> 1 & 1;
            const uint64_t L = m.get<uint64_t>(SI + 0x78);
            if (!L || !m.find(L + 0x18ull * vs, 0x18)) continue;
            have++;
            const uint8_t lod = m.get<uint8_t>(L + 0x18ull * vs + 0x10);
            (lod == 0xff ? culled : lod_set)++;
            runs += m.get<uint64_t>(L + 0x18ull * vs) != 0;
            lods[lod]++;
        }
        std::string ls;
        for (const auto& [l, c] : lods) ls += " " + std::to_string(l) + ":" + std::to_string(c);
        std::snprintf(b, sizeof b, "; queue M+0x48: %d records, %u items with kViewList, %u lists of slot %u (%u LOD 0xff, %u another, %u with runs; LODs%s)",
                      nr, viewlist, have, vs, culled, lod_set, runs, ls.c_str());
        run.state += b;
    }
    pr::env_cube_capture_gate(m, s, v, h);
    if (run.log.empty()) run.log = h.have_query ? "the gate passed, no face" : "the gate closed";
    if (h.next_flags != h.flags.size()) run.listener_mismatch += (uint32_t)(h.flags.size() - h.next_flags);
    if (run.why.empty() && !run.missing.empty()) run.why = "the hand-over lacks " + std::to_string(run.missing.size()) + " addresses the port read";
    run.ran = run.why.empty();
    return run;
}

}  // namespace hr
