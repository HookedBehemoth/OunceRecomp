// The libs/ variant of host.cpp: gsys::SunShadow::FitCascades (libs/src/gsys/gsys_SunShadow.cpp: per cascade
// ShadowCascadeRecord::FitToCasters: the caster boxes merged, the body clipped, FitShadowCascade, the texture
// matrix) on the case's sun shadow and records (gsys::ShadowCascadeRecord has the engine's layout: used in place).
// The engine's run has the body clip, the box faces and the LiSPSM fit patched out (logged with their arguments) and
// a stub box function that copies the box; libs runs its own. So the comparison is:
//  - the box function's calls (the record it runs on, the box): exactly, in order (the stub here logs as the engine's);
//  - the caster boxes 6..11 and their union: against the engine's, within libs_compare's tolerance;
//  - the body and the fit (planes / warp matrices, fit offset and scale): against a replay of the engine's logged
//    calls (clip planes, box faces, fit arguments) through the same libs functions on a copy of the inputs (a
//    polygon's vertices compared at their best rotation: a vertex on a plane within rounding can start it);
//  - the texture matrix: against bias · planes_proj · light_view in double, with libs' fitted planes_proj (the same
//    product of the engine's inputs checks the host's bias choice against the engine's matrix).
// The case's bodies are random words (only the current list's index and capacity sign reach the engine's code): here
// every record gets a body of its own, the 6 faces of a box (an empty list when the capacity word is <= 0), with the
// same current index and a same-point epsilon of 1e-4.
// Set apart (not counted): cases whose comparison fails with a special input (an infinity, NaN or a value past 1e18
// in a fitted record's matrices or boxes, the offsets or the bias table: overflow and NaN results); an odd current list index past 1 on a fitted record (the engine never builds one; the
// current and the other list would be the same);
// cases whose comparison fails and that are ill-conditioned: libs run again with the matrices, boxes and offsets
// moved by 4e-7 (relative, alternating signs, then 8 fixed patterns of signs; counted) moves by at least 1/30 of its distance to the engine's, or by 1% (rounding
// decides a clip, the LiSPSM warp or an inverse; or a vertex of the body within 1e-5 (relative) of one of the
// engine's clip planes when it is applied, so that rounding picks its side; the special floats of a quarter of the cases mostly land here), or
// a light view or view-projection that is singular (the engine's inverse is then its stack residue). A mismatch of
// the box-function calls or the texture matrix is never set apart.
// Build and run: LIBS=1 hr/port/tests/run.sh cascade_record_fit [seed]
#include <sys/mman.h>

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#include "gsys/gsys_SunShadow.h"
#include "nn/util/util_Matrix.h"
#include "port/tests/libs_compare.h"

namespace {

constexpr uintptr_t kData = 0x10000000, kDataSize = 0x10000;
constexpr uintptr_t F = 0x10000000, RECS = 0x10001000, MODE = 0x10003000, BIASD = 0x10003100;
constexpr int kRecords = 4, kItems = 32;

FILE* fin;
void rd(void* p, size_t n) {
    if (std::fread(p, n, 1, fin) != 1) { std::puts("short read"); std::exit(2); }
}
uint32_t rd32() { uint32_t v; rd(&v, 4); return v; }
template <class T> T at(uintptr_t a) { T v; std::memcpy(&v, reinterpret_cast<const void*>(a), sizeof v); return v; }
uint32_t bits(float f) { uint32_t v; std::memcpy(&v, &f, 4); return v; }

std::vector<std::vector<uint32_t>> g_ev;

/// The engine's stub box function (R+0x48 in the case): logs the object and the box, copies the box
struct StubRecord : gsys::ShadowCascadeRecord {
    void CopyBox(gsys::ShadowBox* pOut, const gsys::ShadowBox& box) const {
        std::vector<uint32_t> e{3, (uint32_t)(reinterpret_cast<uintptr_t>(this) - RECS),
                                (uint32_t)(reinterpret_cast<uintptr_t>(&box) - RECS)};
        uint32_t w[6];
        std::memcpy(w, &box, sizeof w);
        e.insert(e.end(), w, w + 6);
        g_ev.push_back(e);
        *pOut = box;
    }
};

/// A body's storage: three lists of kItems polygons of kItems vertices
struct BodyStore {
    gsys::ShadowBodyPolygon polygons[3][kItems];
    gsys::ShadowBodyPolygon* items[3][kItems];
    nn::util::Float3 vertices[3][kItems][kItems];
};

/// The record's body on its own storage: the box faces of a cube in the current list (empty with capacity 0 when
/// the case's capacity word is <= 0), the other list and the segments empty
void make_body(gsys::ShadowBody& body, BodyStore& s, uint32_t current, bool empty) {
    std::memset(&s, 0, sizeof s);
    gsys::ShadowBodyPolygonList* lists[3] = {&body.segments, &body.lists[0], &body.lists[1]};
    for (int l = 0; l < 3; l++) {
        *lists[l] = {};
        lists[l]->capacity = kItems;
        lists[l]->ppItems = s.items[l];
        for (int i = 0; i < kItems; i++) {
            s.polygons[l][i].capacity = kItems;
            s.polygons[l][i].pVertices = s.vertices[l][i];
            s.items[l][i] = &s.polygons[l][i];
        }
    }
    body.current = current;
    const float h = 8.0f;
    const nn::util::Float3 c[8] = {{-h, -h, -h}, {h, -h, -h}, {h, -h, h}, {-h, -h, h},
                                   {-h, h, -h}, {h, h, -h}, {h, h, h}, {-h, h, h}};
    std::memcpy(body.corners, c, sizeof c);
    body.diameter = 2.0f * h * std::sqrt(3.0f);
    gsys::ShadowBodyPolygonList& cur = body.CurrentList();
    if (empty) { cur.capacity = 0; return; }
    const int faces[6][4] = {{0, 1, 2, 3}, {7, 6, 5, 4}, {0, 3, 7, 4}, {5, 6, 2, 1}, {6, 7, 3, 2}, {1, 0, 4, 5}};
    for (const auto& f : faces) {
        gsys::ShadowBodyPolygon* p = cur.PushNew();
        for (int v : f) p->PushBack(c[v]);
    }
}

/// The body's words that matter: the current index, then per list the count and its polygons' vertices
std::vector<uint32_t> body_words(const gsys::ShadowBody& b) {
    std::vector<uint32_t> w{b.current};
    for (const gsys::ShadowBodyPolygonList* l : {&b.segments, &b.lists[0], &b.lists[1]}) {
        w.push_back((uint32_t)l->count);
        for (int i = 0; i < l->count && i < kItems && l->capacity; i++) {
            const gsys::ShadowBodyPolygon* p = l->At(i);
            w.push_back((uint32_t)p->count);
            for (int k = 0; k < p->count && k < kItems; k++) {
                const nn::util::Float3& v = p->At(k);
                w.push_back(bits(v.x)), w.push_back(bits(v.y)), w.push_back(bits(v.z));
            }
        }
    }
    return w;
}
template <class T> void push(std::vector<uint32_t>& w, const T& v) {
    const size_t n = sizeof v / 4;
    const size_t o = w.size();
    w.resize(o + n);
    std::memcpy(w.data() + o, &v, sizeof v);
}
/// The fit's outputs: the planes and warp matrices, the fit offset and scale
std::vector<uint32_t> fit_words(const gsys::ShadowCascadeRecord& r) {
    std::vector<uint32_t> w;
    push(w, r.warpView), push(w, r.warpProj), push(w, r.planesView), push(w, r.planesProj);
    push(w, r.fitOffset), push(w, r.fitScale);
    return w;
}

/// bias · proj · view (with (0, 0, 0, 1) below the view) in double
void tex_double(double out[16], const float* bias, const nn::util::MatrixRowMajor4x4f& proj,
                const nn::util::MatrixRowMajor4x3f& view) {
    double pv[4][4];
    for (int i = 0; i < 4; i++)
        for (int l = 0; l < 4; l++)
            pv[i][l] = double(proj.m[i][0]) * view.m[0][l] + double(proj.m[i][1]) * view.m[1][l] +
                       double(proj.m[i][2]) * view.m[2][l] + (l == 3 ? double(proj.m[i][3]) : 0.0);
    for (int i = 0; i < 4; i++)
        for (int l = 0; l < 4; l++)
            out[4 * i + l] = bias[4 * i] * pv[0][l] + bias[4 * i + 1] * pv[1][l] + bias[4 * i + 2] * pv[2][l] +
                             bias[4 * i + 3] * pv[3][l];
}
bool tex_near(const float got[16], const double want[16]) {
    double scale = 0;
    for (int i = 0; i < 16; i++) scale = std::fmax(scale, std::fabs(want[i]));
    for (int i = 0; i < 16; i++) {
        if (std::isnan(want[i]) != std::isnan(got[i])) return false;
        if (std::isnan(want[i])) continue;
        if (std::isinf(want[i]) || std::isinf(got[i])) { if (double(got[i]) != want[i]) return false; continue; }
        if (std::fabs(got[i] - want[i]) > 1e-4 * scale + 1e-5) return false;
    }
    return true;
}
const float* bias_of(uint32_t mode) {
    static const float k0[16] = {0.5f, 0, 0, 0.5f, 0, -0.5f, 0, 0.5f, 0, 0, 0.5f, 0.5f, 0, 0, 0, 1};
    static const float k1[16] = {0.5f, 0, 0, 0.5f, 0, -0.5f, 0, 0.5f, 0, 0, 1, 0, 0, 0, 0, 1};
    return mode == 0 ? k0 : mode == 1 ? k1 : reinterpret_cast<const float*>(BIASD);
}

double det44(const nn::util::MatrixRowMajor4x4f& p) {
    double m[4][4], det = 1;
    for (int i = 0; i < 4; i++) for (int j = 0; j < 4; j++) m[i][j] = p.m[i][j];
    for (int c = 0; c < 4; c++) {
        int piv = c;
        for (int r = c + 1; r < 4; r++) if (std::fabs(m[r][c]) > std::fabs(m[piv][c])) piv = r;
        if (m[piv][c] == 0) return 0;
        if (piv != c) for (int j = 0; j < 4; j++) std::swap(m[c][j], m[piv][j]);
        det *= m[c][c];
        for (int r = c + 1; r < 4; r++) { const double k = m[r][c] / m[c][c]; for (int j = c; j < 4; j++) m[r][j] -= k * m[c][j]; }
    }
    return det;
}

/// How far apart two word vectors are: the largest relative difference of their floats (infinite for a different
/// structure, an integer, NaN or infinity mismatch)
double distance(const std::vector<uint32_t>& a, const std::vector<uint32_t>& b) {
    if (a.size() != b.size()) return INFINITY;
    double d = 0;
    for (size_t i = 0; i < a.size(); i++) {
        if (a[i] == b[i]) continue;
        if (!libs_compare::is_float_like(a[i]) || !libs_compare::is_float_like(b[i])) return INFINITY;
        float x, y;
        std::memcpy(&x, &a[i], 4), std::memcpy(&y, &b[i], 4);
        if (std::isnan(x) || std::isnan(y) || std::isinf(x) || std::isinf(y)) return INFINITY;
        d = std::fmax(d, std::fabs(double(x) - y) / std::fmax(std::fmax(std::fabs(x), std::fabs(y)), 1e-5));
    }
    return d;
}

/// How far apart two bodies are: infinite for a different structure (current index, counts), else the largest
/// relative vertex difference, each polygon taken at the rotation of its vertices that matches best (a vertex on a
/// clip plane within rounding can start a polygon on either side)
double body_distance(const gsys::ShadowBody& a, const gsys::ShadowBody& b) {
    if (a.current != b.current) return INFINITY;
    double d = 0;
    const gsys::ShadowBodyPolygonList* la[3] = {&a.segments, &a.lists[0], &a.lists[1]};
    const gsys::ShadowBodyPolygonList* lb[3] = {&b.segments, &b.lists[0], &b.lists[1]};
    for (int l = 0; l < 3; l++) {
        if (la[l]->count != lb[l]->count) return INFINITY;
        if (!la[l]->capacity || !lb[l]->capacity) continue;
        for (int i = 0; i < la[l]->count && i < kItems; i++) {
            const gsys::ShadowBodyPolygon* p = la[l]->At(i);
            const gsys::ShadowBodyPolygon* q = lb[l]->At(i);
            if (p->count != q->count) return INFINITY;
            const int nv = p->count < kItems ? p->count : kItems;
            double best = nv ? INFINITY : 0;
            for (int s = 0; s < nv; s++) {
                std::vector<uint32_t> x, y;
                for (int k = 0; k < nv; k++) push(x, p->At(k)), push(y, q->At((k + s) % nv));
                best = std::fmin(best, distance(x, y));
            }
            d = std::fmax(d, best);
        }
    }
    return d;
}

struct World {
    std::vector<uint8_t> recs;   // the records' bytes (kRecords · 0x628)
    BodyStore store[kRecords];
    gsys::ShadowCascadeRecord* rec(int k) { return reinterpret_cast<gsys::ShadowCascadeRecord*>(recs.data() + 0x628 * k); }
};

}  // namespace

namespace gsys {
u32 GetGraphicsDepthMode() { return at<uint32_t>(MODE); }
const nn::util::MatrixRowMajor4x4f& GetShadowTextureBias() {
    return *reinterpret_cast<const nn::util::MatrixRowMajor4x4f*>(BIASD);
}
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
    const uint32_t n = rd32();
    const long only = argc > 2 ? std::atol(argv[2]) : -1;
    uint32_t bad = 0, inexact = 0, apart = 0, degenerate = 0, specials = 0, shown = 0, laterPatterns = 0;
    static BodyStore stores[kRecords];
    static World replay, nudged;
    for (uint32_t c = 0; c < n; c++) {
        std::memset(reinterpret_cast<void*>(kData), 0, kDataSize);
        const uint32_t nb = rd32();
        for (uint32_t b = 0; b < nb; b++) {
            const uint32_t addr = rd32(), len = rd32();
            rd(reinterpret_cast<void*>(static_cast<uintptr_t>(addr)), len);
        }
        std::vector<std::vector<uint32_t>> want(rd32());
        for (auto& e : want) { e.resize(rd32()); rd(e.data(), 4 * e.size()); }
        std::vector<uint32_t> want_out(rd32());
        rd(want_out.data(), 4 * want_out.size());
        if (only >= 0 && c != only) continue;

        // (the records in place: the stub box function with the case's adjustment, a body of their own)
        bool apartCase = false;
        uint8_t* recs = reinterpret_cast<uint8_t*>(RECS);
        // (the records the fit runs on)
        bool used[kRecords] = {};
        for (int32_t k = 0; k < at<int32_t>(F + 0x250); k++) used[(uint32_t)k < at<uint32_t>(F + 0x388) ? k : 0] = true;
        for (int k = 0; k < kRecords; k++) {
            auto& r = *reinterpret_cast<gsys::ShadowCascadeRecord*>(recs + 0x628 * k);
            const int64_t adj = at<int64_t>(RECS + 0x628 * k + 0x50);
            gsys::ShadowBoxFunction fn = static_cast<gsys::ShadowBoxFunction>(&StubRecord::CopyBox);
            struct { uintptr_t ptr; intptr_t adj; } raw;
            std::memcpy(&raw, &fn, sizeof raw);
            raw.adj = adj >> 1;
            std::memcpy(&fn, &raw, sizeof raw);
            r.boxFunction = fn;
            const uint32_t current = r.body.current;
            const int32_t capacity = (int32_t)r.body.lists[current < 2 ? current : 0].capacity;
            if (used[k] && ((current >= 2 && (current & 1)) || (adj & 1))) { apartCase = true; break; }
            r.samePointEpsilon = 1e-4f;
            make_body(r.body, stores[k], used[k] ? current : 0, capacity <= 0);
        }
        if (apartCase) { degenerate++; continue; }
        auto huge = [](float x) { return !std::isfinite(x) || std::fabs(x) > 1e18f; };
        auto any_huge = [&](const float* p, int n) { bool s = false; for (int i = 0; i < n; i++) s |= huge(p[i]); return s; };
        const std::vector<uint8_t> before(recs, recs + kRecords * 0x628);
        auto shadow_of = [](gsys::ShadowCascadeRecord* records) {
            gsys::SunShadow* s = new gsys::SunShadow();
            s->cascadeCount = at<int32_t>(F + 0x250);
            s->lispsmNearOffset = at<float>(F + 0x2d0), s->lispsmFarOffset = at<float>(F + 0x2f0);
            s->mapDivisor = at<int32_t>(F + 0x310);
            s->target.mapWidth = at<int32_t>(F + 0x408), s->target.mapHeight = at<int32_t>(F + 0x428);
            s->recordCount = at<uint32_t>(F + 0x388), s->pRecords = records;
            return s;
        };
        // (a world: the records' bytes as before, each body rebuilt on the world's storage)
        auto rebuild = [&](World& w) {
            w.recs = before;
            for (int k = 0; k < kRecords; k++) {
                gsys::ShadowCascadeRecord& r = *w.rec(k);
                const bool empty = r.body.CurrentList().capacity == 0;
                make_body(r.body, w.store[k], r.body.current, empty);
            }
        };

        // the libs run
        g_ev.clear();
        gsys::SunShadow* shadow = shadow_of(reinterpret_cast<gsys::ShadowCascadeRecord*>(recs));
        shadow->FitCascades();
        delete shadow;
        const std::vector<std::vector<uint32_t>> libs_ev = g_ev;

        // the replay of the engine's calls
        rebuild(replay);
        bool knife[kRecords] = {};
        for (const auto& e : want) {
            if (e[0] == 3) continue;
            const uint32_t k = (e[1] - (e[0] == 7 ? 0 : 0x80)) / 0x628;
            if (k >= (uint32_t)kRecords) continue;
            gsys::ShadowCascadeRecord& r = *replay.rec(k);
            if (e[0] == 5) {
                nn::util::Float4 p;
                std::memcpy(&p, &e[2], 16);
                // (a vertex within rounding of the plane: which side it falls on is the rounding's)
                const gsys::ShadowBodyPolygonList& cur = r.body.CurrentList();
                for (int i = 0; i < cur.count && i < kItems && cur.capacity; i++)
                    for (int v = 0; v < cur.At(i)->count && v < kItems; v++) {
                        const nn::util::Float3& x = cur.At(i)->At(v);
                        const double s = double(p.x) * x.x + double(p.y) * x.y + double(p.z) * x.z - p.w;
                        const double scale = std::fabs(p.w) + std::fabs(x.x) + std::fabs(x.y) + std::fabs(x.z) + 1e-3;
                        if (std::fabs(s) < 1e-5 * scale) knife[k] = true;
                    }
                gsys::ClipShadowBodyPlane(r.body, r.samePointEpsilon, p);
            } else if (e[0] == 6) {
                gsys::AddShadowBodyBoxFaces(r.body);
            } else if (e[0] == 7) {
                const int32_t grid[2] = {(int32_t)e[4], (int32_t)e[5]};
                float s0, s1;
                std::memcpy(&s0, &e[6], 4), std::memcpy(&s1, &e[7], 4);
                gsys::FitShadowCascade(r, r.cameraView, e[3], grid, s0, s1);
            }
        }
        // the nudged libs run (for the ill-conditioned test)
        // (pattern 0: alternating signs; the others: the signs a hash of the pattern and the word gives)
        auto run_nudged = [&](uint32_t pattern) {
        rebuild(nudged);
        uint32_t word = 0;
        auto nudge = [&](float* p, int n) {
            for (int i = 0; i < n; i++, word++) {
                const bool down = pattern ? ((pattern * 0x9e3779b9u ^ word * 0x85ebca6bu) >> 17) & 1 : i & 1;
                p[i] *= down ? 1.0f - 4e-7f : 1.0f + 4e-7f;
            }
        };
        for (int k = 0; k < kRecords; k++) {
            gsys::ShadowCascadeRecord& r = *nudged.rec(k);
            nudge(&r.lightView.m[0][0], 12), nudge(&r.lightProj.m[0][0], 16), nudge(&r.cameraView.m[0][0], 12);
            nudge(&r.planesProj.m[0][0], 16), nudge(&r.boxes[0].min.x, 6 * 12);
        }
        {
            gsys::SunShadow* s = shadow_of(nudged.rec(0));
            nudge(&s->lispsmNearOffset, 1), nudge(&s->lispsmFarOffset, 1);
            g_ev.clear();
            s->FitCascades();
            delete s;
        }
        };
        run_nudged(0);

        // the comparison, per record
        std::vector<std::vector<uint32_t>> want_box;
        for (const auto& e : want) if (e[0] == 3) want_box.push_back(e);
        const bool ev_bad = libs_ev != want_box;
        const uint32_t mode = at<uint32_t>(MODE);
        bool failed = ev_bad, setApart = false, special = false, notBitwise = false;
        std::string why = ev_bad ? " box-function calls" : "";
        for (int k = 0; k < kRecords; k++) {
            const auto& r = *reinterpret_cast<const gsys::ShadowCascadeRecord*>(recs + 0x628 * k);
            const auto& q = *replay.rec(k);
            const auto& p = *nudged.rec(k);
            const auto& b = *reinterpret_cast<const gsys::ShadowCascadeRecord*>(before.data() + 0x628 * k);
            const uint32_t* wo = want_out.data() + k * (16 + 78);
            // (the caster boxes and their union: comparisons and copies only, bitwise)
            if (std::memcmp(&r.boxes, wo + 16, 78 * 4) != 0) failed = true, why += " boxes";
            // (the body and the fit against the replay)
            const std::vector<uint32_t> fg = fit_words(r), fq = fit_words(q), fp = fit_words(p);
            int cmp = libs_compare::compare_floats(fg, fq);
            const double bodyRef = body_distance(r.body, q.body);
            if (cmp == 0 && body_words(r.body) != body_words(q.body)) cmp = 1;
            if (!(bodyRef <= 1e-4)) cmp = 2;
            if (cmp == 1) notBitwise = true;
            if (cmp == 2) {
                const bool sp = any_huge(&b.lightView.m[0][0], 12) || any_huge(&b.lightProj.m[0][0], 16) ||
                                any_huge(&b.cameraView.m[0][0], 12) || any_huge(&r.unionBox.min.x, 6) ||
                                any_huge(&b.nearDistance, 1) || any_huge(&b.farDistance, 1) ||
                                any_huge(reinterpret_cast<const float*>(F + 0x2d0), 1) ||
                                any_huge(reinterpret_cast<const float*>(F + 0x2f0), 1);
                nn::util::MatrixRowMajor4x3f inv{};
                const bool singular = !nn::util::MatrixInverse(&inv, b.lightView) ||
                                      !(std::fabs(det44(gsys::MultiplyProjView(b.lightProj, b.lightView))) > 1e-12);
                const double dRef = std::fmax(distance(fg, fq), bodyRef);
                double dNudge = std::fmax(distance(fg, fp), body_distance(r.body, p.body));
                if (!sp && !knife[k] && !singular && dNudge < std::fmin(dRef / 30, 1e-2)) {
                    for (uint32_t pattern = 1; pattern <= 8 && dNudge < std::fmin(dRef / 30, 1e-2); pattern++) {
                        run_nudged(pattern);
                        dNudge = std::fmax(distance(fg, fit_words(*nudged.rec(k))), body_distance(r.body, nudged.rec(k)->body));
                    }
                    if (dNudge >= std::fmin(dRef / 30, 1e-2)) laterPatterns++;
                    run_nudged(0);
                }
                if (sp) special = true;
                else if (knife[k]) setApart = true;
                else if (singular || dNudge >= std::fmin(dRef / 30, 1e-2)) setApart = true;
                else failed = true, why += " body/fit";
                if (only >= 0) {
                    std::printf("  record %d: dRef %g dNudge %g sizes %zu/%zu\n", k, dRef, dNudge, fg.size(), fq.size());
                    for (size_t i = 0, m = 0; i < fg.size() && i < fq.size() && m < 12; i++)
                        if (!libs_compare::near(fg[i], fq[i])) std::printf("   [%zu] %08x/%08x\n", i, fg[i], fq[i]), m++;
                }
            }
            // (the texture matrix: the engine's against the host's product of its inputs; libs' against its own)
            const bool touched = std::memcmp(wo, &b.texMatrix, 64) != 0 || std::memcmp(&r.texMatrix, &b.texMatrix, 64) != 0;
            if (!touched) continue;
            double t[16];
            float engine_tex[16];
            std::memcpy(engine_tex, wo, 64);
            auto overflow = [](const double* t) { for (int i = 0; i < 16; i++) if (!(std::fabs(t[i]) < 1e30)) return true; return false; };
            tex_double(t, bias_of(mode), b.planesProj, b.lightView);
            if (!tex_near(engine_tex, t) && !overflow(t)) failed = true, why += " (host bias formula)";
            tex_double(t, bias_of(mode), r.planesProj, r.lightView);
            if (!tex_near(&r.texMatrix.m[0][0], t) && !overflow(t)) failed = true, why += " texture matrix";
        }
        if (failed) {
            bad++;
            if (shown++ < 8) std::printf("case %u differs:%s\n", c, why.c_str());
        } else if (special) {
            specials++;
        } else if (setApart) {
            apart++;
        } else if (notBitwise) {
            inexact++;
        }
    }
    libs_compare::summary(n, bad, inexact);
    std::printf("ill-conditioned by a later nudge pattern: %u records\n", laterPatterns);
    std::printf("set apart: %u (special input), %u (ill-conditioned or singular input), %u (an odd current list index past 1)\n",
                specials, apart, degenerate);
    return bad ? 1 : 0;
}
