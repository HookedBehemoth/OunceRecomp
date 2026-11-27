// UNVERIFIED: not yet verified line by line; see the header. Test: hr/port/tests/view_focus_smooth/.
#include "port/shadow/view_focus_smooth.h"

#include <cstring>

#include "port/math/a64_arith.h"
#include "port/math/a64_fused.h"

namespace hr::port::shadow {

using namespace hr::port::a64;

void view_focus_smooth(FocusSet& d, uint32_t view_index, const FocusOwner* owner, float step,
                       const FocusMatrixObject* default_object) {
    if (!owner) return;                                                 // cbz x2, B11
    if (!owner->transform) return;                                      // ldr x8, [x2, #0x78]; cbz x8, B10
    // B2
    const uint32_t count = d.view_count;                                // ldr w8, [x0, #8]
    FocusView* const views = d.views;                                   // ldr x9, [x0, #0x10]
    const float base = fsub(1.0f, d.smoothing);                         // fsub s0, s9, s0
    FocusView* const r = reinterpret_cast<FocusView*>(
        reinterpret_cast<uintptr_t>(views) +
        static_cast<uintptr_t>(static_cast<int64_t>(static_cast<int32_t>(view_index < count ? view_index : 0)) * 0x28));
    const float target = r->target;                                     // ldr s8, [x21, #8]
    const float p = focus_powf(base, step);                             // bl math_powf (s0, s1 = step)
    const float smoothed = r->smoothed;                                 // ldr s1, [x21, #0xc]
    const float w = fsub(1.0f, p);
    const float diff = fsub(target, smoothed);
    const float s0 = fmadd(diff, w, smoothed);                          // fmadd s0, s2, s0, s1
    r->smoothed = s0;                                                   // str s0, [x21, #0xc]
    const uint8_t mode = d.mode;                                        // ldrb w8, [x20, #0x20]
    if (mode == 0) r->focus = r->direct;                                // B3: ldr s0, [x21, #4]; B4
    else if (mode == 1) r->focus = s0;                                  // B12 -> B4
    // B5: the matrix
    const float (*m)[4];
    if (d.flags & 2) {                                                  // tbnz w8, #1, B14
        m = owner->transform->matrix;                                   // ldr x8, [x19, #0x78]; add x1, x8, #8
    } else {
        const uint16_t f = owner->flags;                                // ldrh w8, [x19, #0x8a]
        const uint8_t* att = nullptr;
        if ((f & 0x21) != 0 && (f & 2)) att = owner->attachment;        // B7 / B15: ldr x8, [x19, #0x1f0]
        if (att) {
            m = reinterpret_cast<const float (*)[4]>(att + 0x10);       // B16: add x8, x8, #8; add x1, x8, #8
        } else {                                                        // B8
            const FocusMatrixObject* o = owner->transform;              // ldr x8, [x19, #0x78]
            m = (o ? o : default_object)->matrix;                       // csel x8, x9, x8, eq
        }
    }
    float inv[3][4] = {};                                               // sp (the residue on a singular matrix: U)
    focus_mtx34_inverse(inv, m);                                        // bl mtx34_inverse
    // B9
    const float a = fmadd(fadd(inv[0][1], inv[0][0]), 0.0f, inv[0][3]);   // fadd s0, s1, s0; fmadd s0, s0, s3, s2
    const float focus = r->focus, direct = r->direct;                   // ldp s2, s4, [x21]
    const float p0 = fmsub(inv[0][2], focus, a);                        // fmsub s5, s1, s2, s0
    const float q0 = fmsub(direct, inv[0][2], a);                       // fmsub s0, s4, s1, s0
    r->focus_point[0] = p0;                                             // str s5, [x21, #0x10]
    const float b = fmadd(fadd(inv[1][1], inv[1][0]), 0.0f, inv[1][3]);   // fadd s5, s6, s5; fmadd s5, s5, s3, s7
    const float p1 = fmsub(inv[1][2], focus, b);                        // fmsub s7, s6, s2, s5
    r->focus_point[1] = p1;                                             // str s7, [x21, #0x14]
    const float c = fmadd(fadd(inv[2][1], inv[2][0]), 0.0f, inv[2][3]);   // fadd s7, s16, s7; fmadd s3, s7, s3, s17
    const float p2 = fmsub(inv[2][2], focus, c);                        // fmsub s2, s16, s2, s3
    const float q2 = fmsub(direct, inv[2][2], c);                       // fmsub s1, s4, s16, s3
    r->focus_point[2] = p2;                                             // stp s2, s0, [x21, #0x18]
    r->direct_point[0] = q0;
    const float q1 = fmsub(direct, inv[1][2], b);                       // fmsub s0, s4, s6, s5
    r->direct_point[1] = q1;                                            // stp s0, s1, [x21, #0x20]
    r->direct_point[2] = q2;
}

}  // namespace hr::port::shadow
