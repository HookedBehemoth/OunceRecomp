// UNVERIFIED. f_83566170, f_83566350, f_835665b0, f_835671e0, f_835673d0, f_834a87f0, f_835676d0, f_83567910,
// f_835679d0; see the header.
#include "port/shadow/shadow_body_clip.h"

#include <bit>
#include <cstring>

#include "port/math/a64_fused.h"

namespace hr::port::shadow {

namespace {

using namespace hr::port::a64;

constexpr float kFltMax = std::bit_cast<float>(0x7f7fffffu);

/// The box's corners in the stack table's order (0x835661dc.., 0x835663b8..)
void corners_of(float c[8][3], const float b[6]) {
    const float t[8][3] = {{b[0], b[1], b[2]}, {b[3], b[1], b[2]}, {b[3], b[1], b[5]}, {b[0], b[1], b[5]},
                           {b[0], b[4], b[2]}, {b[3], b[4], b[2]}, {b[3], b[4], b[5]}, {b[0], b[4], b[5]}};
    std::memcpy(c, t, sizeof t);
}

/// A corner by the record's signed index (U outside 0..7: corner 0)
const float* corner_at(const float c[8][3], int32_t k) { return c[k >= 0 && k < 8 ? k : 0]; }

/// The vertex slot an append writes (count++; an index at or past the capacity takes slot 0; smaddl)
void push_vertex(ShadowBodyPolygon& p, const float v[3]) {
    const uint32_t old = (uint32_t)p.count;
    float t[3];
    std::memcpy(t, v, sizeof t);
    p.count = (int32_t)(old + 1);
    const uint32_t i = old < p.capacity ? old : 0u;
    std::memcpy(p.vertices[(int64_t)(int32_t)i], t, sizeof t);
}

/// A list's fresh polygon: the slot `count` (or 0), its vertices zeroed, count 0; the list's count + 1
ShadowBodyPolygon* take_polygon(ShadowBodyPolygonList& list) {
    const uint32_t c = (uint32_t)list.count;
    const uint32_t i = c < list.capacity ? c : 0u;
    ShadowBodyPolygon* p = list.items[(int64_t)(int32_t)i];
    std::memset(p->vertices, 0, (uint32_t)(p->capacity * 12u));
    p->count = 0;
    list.count = list.count + 1;
    return p;
}

/// n · v - d as f_835673d0 computes it (fmul n1 v.y, fmadd n0 v.x, fmadd n2 v.z, fsub d)
float plane_distance(const float n[4], const float v[3]) {
    return fsub(fmadd(n[2], v[2], fmadd(n[0], v[0], fmul(n[1], v[1]))), n[3]);
}

/// b.le after fcmp x, #0: x <= 0 or unordered; b.hi: x > 0 or unordered
bool le0(float x) { return !(x > 0.0f); }
bool hi0(float x) { return x > 0.0f || is_nan(x); }

/// The crossing point a + (b - a) t into out and the segments' polygon (0x83567540..0x835675c4)
void push_crossing(ShadowBodyPolygon& out, ShadowBodyPolygon& cut, const float* a, const float* b, float t) {
    const float p[3] = {fadd(a[0], fmul(fsub(b[0], a[0]), t)), fadd(a[1], fmul(fsub(b[1], a[1]), t)),
                        fadd(a[2], fmul(fsub(b[2], a[2]), t))};
    push_vertex(out, p);
    push_vertex(cut, p);
}

}  // namespace

void shadow_point_project(float out[3], const float m[16], const float p[3]) {
    const float x = p[0], y = p[1], z = p[2];
    const float w = fadd(m[15], fmadd(m[14], z, fmadd(m[12], x, fmul(y, m[13]))));
    float r[3];
    for (int i = 0; i < 3; i++) {
        const float* row = m + 4 * i;
        float a = fmul(y, fdiv(row[1], w));
        a = fmadd(fdiv(row[0], w), x, a);
        a = fmadd(fdiv(row[2], w), z, a);
        r[i] = fadd(fdiv(row[3], w), a);
    }
    out[0] = r[0], out[1] = r[1], out[2] = r[2];
}

void shadow_box_light_extent(const CascadeFitRecord& r, float out[6], const float box[6]) {
    float c[8][3];
    corners_of(c, box);
    const float* v = r.light_view;
    const float* a = corner_at(c, r.corner_min[0]);
    const float* b = corner_at(c, r.corner_min[1]);
    const float* e = corner_at(c, r.corner_min[2]);
    const float* f = corner_at(c, r.corner_max[0]);
    const float* g = corner_at(c, r.corner_max[1]);
    const float* h = corner_at(c, r.corner_max[2]);
    const float o0 = fadd(fmadd(a[2], v[2], fmadd(a[0], v[0], fmul(a[1], v[1]))), v[3]);
    const float o1 = fadd(fmadd(b[2], v[6], fmadd(b[0], v[4], fmul(b[1], v[5]))), v[7]);
    const float o2 = fadd(fmadd(e[2], v[10], fmadd(e[0], v[8], fmul(e[1], v[9]))), v[11]);
    const float o3 = fadd(v[3], fmadd(f[2], v[2], fmadd(f[0], v[0], fmul(v[1], f[1]))));
    const float o4 = fadd(v[7], fmadd(g[2], v[6], fmadd(g[0], v[4], fmul(v[5], g[1]))));
    const float o5 = fadd(v[11], fmadd(h[2], v[10], fmadd(h[0], v[8], fmul(v[9], h[1]))));
    out[0] = o0, out[1] = o1, out[2] = o2, out[3] = o3, out[4] = o4, out[5] = o5;
}

void shadow_box_projected_extent(const CascadeFitRecord& r, float out[6], const float box[6]) {
    // 0x8356638c..0x83566450: VP rows = fadd((0, 0, 0, p[i][3]), fmla(fmla(fmul(view row 0, p[i][0]), view row 1,
    // p[i][1]), view row 2, p[i][2]))
    const float* v = r.light_view;
    const float* p = r.light_proj;
    float m[16];
    for (int i = 0; i < 4; i++)
        for (int l = 0; l < 4; l++) {
            float acc = fmul(v[l], p[4 * i]);
            acc = fmadd(v[4 + l], p[4 * i + 1], acc);
            acc = fmadd(v[8 + l], p[4 * i + 2], acc);
            m[4 * i + l] = fadd(l == 3 ? p[4 * i + 3] : 0.0f, acc);
        }
    float c[8][3];
    corners_of(c, box);
    out[0] = out[1] = out[2] = kFltMax;
    out[3] = out[4] = out[5] = -kFltMax;
    for (int k = 0; k < 8; k++) {
        shadow_point_project(c[k], m, c[k]);
        float q[3];
        for (int a = 0; a < 3; a++) {
            const float s = c[k][a];
            const float t = s > 1.0f ? 1.0f : s;        // fcsel gt
            q[a] = s < -1.0f ? -1.0f : t;               // fcsel mi
            c[k][a] = q[a];
        }
        for (int a = 0; a < 3; a++)
            if (out[a] > q[a]) out[a] = q[a];           // b.le skips (NaN too)
        for (int a = 0; a < 3; a++)
            if (out[3 + a] < q[a]) out[3 + a] = q[a];   // b.pl skips (NaN too)
    }
}

int32_t segment_plane_intersect(const float seg[2][3], const float plane[4], float* t) {
    const float* a = seg[0];
    const float* b = seg[1];
    const float d0 = fsub(b[0], a[0]), d1 = fsub(b[1], a[1]), d2 = fsub(b[2], a[2]);
    float s0 = fmul(plane[0], a[0]);
    s0 = fmadd(plane[1], a[1], s0);
    float s1 = fmul(plane[0], d0);
    s0 = fmadd(plane[2], a[2], s0);
    s1 = fmadd(plane[1], d1, s1);
    s1 = fmadd(plane[2], d2, s1);
    s0 = fsub(plane[3], s0);
    if (s1 == 0.0f) {                                   // b.ne takes the unordered
        if (!(s0 == 0.0f)) return 0;
        if (t) *t = 0.0f;
        return 3;
    }
    const float q = fdiv(s0, s1);
    if (!(q >= 0.0f && q <= 1.0f)) return 0;            // fccmp #2, ge; b.ls
    if (t) *t = q;
    return 1;
}

void shadow_polygon_clip(ShadowBodyPolygon& out, ShadowBodyPolygon& cut, const ShadowBodyPolygon& in, const float plane[4]) {
    int32_t count = in.count;
    if (count < 1) return;
    float dn = plane_distance(plane, in.vertices[0]);
    uint64_t i = 0;
    do {
        const uint32_t cap = in.capacity;
        const float dp = dn;
        const uint64_t ci = i < (uint64_t)cap ? i : 0;
        ++i;
        const int32_t i32 = (int32_t)(uint32_t)i;
        const int32_t q = count == 0 ? 0 : (count == -1 && i32 == INT32_MIN) ? INT32_MIN : i32 / count;   // sdiv
        const uint32_t j = (uint32_t)i32 - (uint32_t)q * (uint32_t)count;                                // msub
        const float* next = in.vertices[(uint64_t)(j < cap ? j : 0u)];
        dn = plane_distance(plane, next);
        const float* cur = in.vertices[ci];
        if (!le0(dp) && !le0(dn)) {
            // both outside
        } else if (!hi0(dp) && !hi0(dn)) {
            push_vertex(out, next);
        } else if (!le0(dp) && !hi0(dn)) {
            const float seg[2][3] = {{cur[0], cur[1], cur[2]}, {next[0], next[1], next[2]}};
            float t = 0;
            if (segment_plane_intersect(seg, plane, &t) == 1) push_crossing(out, cut, cur, next, t);
            push_vertex(out, next);
        } else if (!hi0(dp) && !le0(dn)) {
            const float seg[2][3] = {{cur[0], cur[1], cur[2]}, {next[0], next[1], next[2]}};
            float t = 0;
            if (segment_plane_intersect(seg, plane, &t) == 1) push_crossing(out, cut, cur, next, t);
        }
        count = in.count;
    } while ((int64_t)i < (int64_t)count);
}

int32_t body_point_index(const ShadowBodyPolygon& poly, const float p[3], float epsilon) {
    const int32_t n = poly.count;
    if (n < 1) return -1;
    const float neg = fneg(epsilon);
    uint32_t i = 0;
    do {
        const float* v = poly.vertices[(uint64_t)(i < poly.capacity ? i : 0u)];
        bool near = true;
        for (int a = 0; a < 3 && near; a++) {
            const float d = fsub(v[a], p[a]);
            near = d >= neg && d <= epsilon;
        }
        if (near) return (int32_t)i;
        ++i;
    } while ((uint32_t)n != i);
    return -1;
}

int32_t body_segment_take(ShadowBodyPolygonList& segments, const float p[3], float epsilon) {
    const int32_t n = segments.count;
    if (n < 1) return -1;
    const uint32_t last = (uint32_t)n - 1u;
    const uint32_t cap = segments.capacity;
    ShadowBodyPolygon** items = segments.items;
    uint32_t w = (uint32_t)n + 1u;
    while (true) {
        const uint32_t k0 = w - 2u;
        const uint32_t k = k0 < cap ? k0 : 0u;
        ShadowBodyPolygon* s = items[k];
        if (s->count == 2) {
            const int32_t r = body_point_index(*s, p, epsilon);
            if (r >= 0) {
                items[k] = items[last < cap ? last : 0u];
                segments.items[last < segments.capacity ? last : 0u] = s;
                return r;
            }
        }
        --w;
        if (w < 2u) return -1;
    }
}

bool body_cap_build(ShadowBody& body, ShadowBodyPolygonList& list, float epsilon) {
    ShadowBodyPolygonList& segs = body.segments;
    const int32_t n = segs.count;
    if (n < 3) return false;
    const uint32_t cap = segs.capacity;
    ShadowBodyPolygon** items = segs.items;
    uint32_t w = (uint32_t)n - 1u;
    while (true) {
        if ((int32_t)(w + 1u) <= 1) { segs.count = 1; return false; }
        const uint32_t k = w < cap ? w : 0u;
        --w;
        if (items[k]->count == 2) break;
    }
    segs.count = (int32_t)(w + 2u);
    if (w == 0) return false;
    if (list.count > 15) return false;
    ShadowBodyPolygon* cap_poly = take_polygon(list);
    {
        const uint32_t si = (uint32_t)segs.count - 1u;
        const ShadowBodyPolygon* s = segs.items[(int64_t)(int32_t)(si < segs.capacity ? si : 0u)];
        push_vertex(*cap_poly, s->vertices[0]);
        push_vertex(*cap_poly, s->vertices[s->capacity > 1 ? 1 : 0]);
    }
    const int32_t c0 = segs.count;
    segs.count = (int32_t)((uint32_t)c0 - 1u);
    if (c0 >= 2) {
        int32_t c;
        do {
            const uint32_t li = (uint32_t)cap_poly->count - 1u;
            const float* last = cap_poly->vertices[(int64_t)(int32_t)(li < cap_poly->capacity ? li : 0u)];
            const int32_t r = body_segment_take(segs, last, epsilon);
            if (r >= 0) {
                const uint32_t si = (uint32_t)segs.count - 1u;
                const ShadowBodyPolygon* s = segs.items[(int64_t)(int32_t)(si < segs.capacity ? si : 0u)];
                const uint32_t e = ~(uint32_t)r & 1u;
                push_vertex(*cap_poly, s->vertices[(uint64_t)(e < s->capacity ? e : 0u)]);
            }
            c = segs.count;
            segs.count = (int32_t)((uint32_t)c - 1u);
        } while ((int64_t)c - 1 > 0);
    }
    cap_poly->count = cap_poly->count - 1;
    return true;
}

void shadow_body_clip_plane(ShadowBody& body, float epsilon, const float plane[4]) {
    auto current_list = [&](uint32_t c) -> ShadowBodyPolygonList& { return c < 2 ? body.lists[c] : body.lists[0]; };
    uint32_t cur = body.current;
    body.segments.count = 0;
    if (current_list(cur).count >= 1) {
        uint64_t i = 0;
        while (true) {
            ShadowBodyPolygonList& other = body.lists[~cur & 1u];
            ShadowBodyPolygon* out = other.count > 15 ? nullptr : take_polygon(other);
            if (body.segments.count >= 16) { cur = body.current; break; }
            ShadowBodyPolygon* cut = take_polygon(body.segments);
            cur = body.current;
            if (!out) break;
            const ShadowBodyPolygonList& in = current_list(cur);
            shadow_polygon_clip(*out, *cut, *in.items[i < (uint64_t)in.capacity ? i : 0], plane);
            cur = body.current;
            if (out->count == 0) {
                body.lists[~cur & 1u].count -= 1;
                body.segments.count -= 1;
            }
            ++i;
            if (!((int64_t)i < (int64_t)current_list(cur).count)) break;
        }
    }
    const bool built = body_cap_build(body, body.lists[~cur & 1u], epsilon);
    const uint32_t c = body.current & 1u;
    uint32_t clear = c ^ 1u;
    if (built) body.current = clear, clear = c;
    body.lists[clear].count = 0;
}

}  // namespace hr::port::shadow
