// Verified. sun_shadow_slice_body 0x807352f0 and f_80735d70 (whole); see the header.
#include "port/shadow/sun_shadow_slice_body.h"

#include <cstring>
#include <initializer_list>

#include "port/math/a64_fused.h"
#include "port/math/mtx44_inverse.h"
#include "port/shadow/sun_shadow_cascade_setup.h"

namespace hr::port::shadow {

namespace {

using namespace a64;

/// B3: an NDC point through the inverse projection M, each element over w first
void unproject(const float M[16], float x, float y, float z, float out[3]) {
    const float w = fadd(M[15], fmadd(M[14], z, fmadd(M[12], x, fmul(M[13], y))));
    for (int k = 0; k < 3; k++) {
        const float* r = M + 4 * k;
        out[k] = fadd(fdiv(r[3], w), fmadd(fdiv(r[2], w), z, fmadd(fdiv(r[0], w), x, fmul(y, fdiv(r[1], w)))));
    }
}

/// B4..B15: a squared distance, dy² first
float dist2(const float a[3], const float b[3]) {
    const float dx = fsub(a[0], b[0]), dy = fsub(a[1], b[1]), dz = fsub(a[2], b[2]);
    return fmadd(dz, dz, fmadd(dx, dx, fmul(dy, dy)));
}

/// f_80735d70's polygon append: the next polygon of the list zeroed, then the four corners
void add_face(ShadowBody& body, int c0, int c1, int c2, int c3) {
    ShadowBodyPolygonList& list = body.lists[~body.current & 1u];      // mvn; and #1; umaddl
    const uint32_t li = static_cast<uint32_t>(list.count) < list.capacity ? static_cast<uint32_t>(list.count) : 0;
    ShadowBodyPolygon* poly = list.items[static_cast<int32_t>(li)];      // ldr x, [x10, w8, sxtw #3]
    const uint32_t bytes = (poly->capacity + (poly->capacity << 1)) << 2;   // 32-bit: cap·12
    std::memset(poly->vertices, 0, bytes);
    poly->count = 0;
    list.count = static_cast<int32_t>(static_cast<uint32_t>(list.count) + 1u);   // add w8, w8, #1 (wraps)
    for (const int c : {c0, c1, c2, c3}) {
        const uint32_t vi = static_cast<uint32_t>(poly->count);
        poly->count = static_cast<int32_t>(vi + 1);
        const uint32_t j = vi < poly->capacity ? vi : 0;                // csel lo
        std::memcpy(poly->vertices[static_cast<int32_t>(j)], body.corners[c], 12);   // smaddl: signed index
    }
}

}  // namespace

void shadow_body_box_faces(ShadowBody& body) {
    add_face(body, 0, 1, 2, 3);
    add_face(body, 7, 6, 5, 4);
    add_face(body, 0, 3, 7, 4);
    add_face(body, 5, 6, 2, 1);
    add_face(body, 6, 7, 3, 2);
    add_face(body, 1, 0, 4, 5);
    const uint32_t old = body.current & 1u;                              // ldr w8, [x19, #0x48]; and #1
    body.current = old ^ 1u;                                             // str w9 (the other bits dropped)
    body.lists[old].count = 0;
}

void slice_body_build(ShadowBody& body, const float camera_view[12], const float camera_proj[16], float near_distance,
                      float far_distance, const SliceBodyFrame& frame) {
    const float* p = camera_proj;
    const float* V = camera_view;
    // B0: the NDC depths
    const float z0 = fdiv(fmsub(p[10], near_distance, p[11]), fmsub(p[14], near_distance, p[15]));
    const float z1 = fdiv(fmsub(p[10], far_distance, p[11]), fmsub(p[14], far_distance, p[15]));
    float M[16];
    std::memcpy(M, frame.proj_inverse, sizeof M);
    math::mtx44_inverse(M, camera_proj);                                 // math_mtx44_inverse(sp+0x80, x2)

    // B0 / B1: the view's 3x4 inverse into the frame's slots I[0..11] (sp+0x4c..)
    float I[12];
    std::memcpy(I, frame.view_inverse, sizeof I);
    const float c00 = fmadd(V[5], V[10], fnmul(V[6], V[9]));             // s18
    const float c01 = fmadd(V[6], V[8], fnmul(V[10], V[4]));
    const float c02 = fmadd(V[4], V[9], fnmul(V[5], V[8]));              // s16
    const float det = fmadd(V[2], c02, fmadd(V[0], c00, fmul(V[1], c01)));
    if (!(det == 0.0f)) {                                                // b.eq B43
        const float inv = fdiv(1.0f, det);
        I[6] = fnmul(fmadd(V[0], V[9], fnmul(V[1], V[8])), inv);         // s4
        I[0] = fnmul(fmadd(V[1], V[10], fnmul(V[2], V[9])), inv);        // s21
        I[4] = fmul(c00, inv);                                           // s18
        I[1] = fmul(fmadd(V[1], V[6], fnmul(V[2], V[5])), inv);          // s22
        I[2] = fmul(fmadd(V[0], V[10], fnmul(V[2], V[8])), inv);         // s3
        I[8] = fmul(c02, inv);                                           // s16
        I[7] = fnmul(fmadd(V[4], V[10], fmul(V[8], fneg(V[6]))), inv);   // s20
        I[3] = fnmul(fmadd(V[0], V[6], fnmul(V[2], V[4])), inv);         // s2
        I[5] = fmul(fmadd(V[0], V[5], fnmul(V[1], V[4])), inv);          // s1
        I[9] = fmsub(I[1], V[11], fmsub(I[4], V[3], fnmul(V[7], I[0])));
        I[10] = fmsub(I[3], V[11], fmsub(I[7], V[3], fnmul(V[7], I[2])));
        I[11] = fmsub(I[5], V[11], fmsub(I[8], V[3], fnmul(V[7], I[6])));
    }

    // B2 / B3: the corners
    static constexpr float kXY[4][2] = {{-1, -1}, {1, -1}, {1, 1}, {-1, 1}};
    for (int i = 0; i < 4; i++) {
        unproject(M, kXY[i][0], kXY[i][1], z0, body.corners[i]);
        unproject(M, kXY[i][0], kXY[i][1], z1, body.corners[i + 4]);
    }

    // B4..B41: the diameter
    const float(*c)[3] = body.corners;
    const float d01 = dist2(c[0], c[1]);
    float m = d01 > 0.0f ? d01 : 0.0f;                                   // b.le B44 (NaN: 0)
    for (int j = 2; j < 8; j++) {
        const float d = dist2(c[0], c[j]);
        if (m < d) m = d;                                                // b.pl / b.mi / fcsel mi
    }
    for (int i = 1; i < 8; i++)
        for (int j = i + 1; j < 8; j++) {
            const float d = dist2(c[i], c[j]);
            if (m < d) m = d;
        }
    body.diameter = m > 0.0f ? fsqrt(m) : m;                             // b.le B41; fsqrt (never NaN here)

    // B41: the corners through the view's inverse (r0 = I4, r1 = I0, r2 = I1, t = I9; I7 I2 I3 I10; I8 I6 I5 I11)
    const float R[3][4] = {{I[4], I[0], I[1], I[9]}, {I[7], I[2], I[3], I[10]}, {I[8], I[6], I[5], I[11]}};
    for (auto& v : body.corners) {
        const float x = v[0], y = v[1], z = v[2];
        for (int k = 0; k < 3; k++) v[k] = fadd(R[k][3], fmadd(R[k][2], z, fmadd(R[k][0], x, fmul(R[k][1], y))));
    }
    shadow_body_box_faces(body);
}

void sun_shadow_slice_body(CascadeFitRecord& record, const float camera_view[12], const float camera_proj[16],
                           float near_distance, float far_distance) {
    slice_body_build(record.body, camera_view, camera_proj, near_distance, far_distance, SliceBodyFrame{});
}

}  // namespace hr::port::shadow
