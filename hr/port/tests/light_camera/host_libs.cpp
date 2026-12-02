// The libs/ variant of host.cpp: gsys::LocalShadowLight::UpdateBox and UpdateCamera (libs/src/gsys/gsys_LocalShadow.cpp)
// on the cases emu.py wrote, against the engine's light: every word of the light (0x870 bytes, the projection's
// virtual table pointer aside) within libs_compare's tolerance (the camera's eye and target doubles as floats).
// Not compared: the cases where emu.py gave the projection another class's getNear / getFar (its stubs near + 1,
// far - 1): the libs light's projection is a sead::OrthoProjection.
// Set apart (not counted): cases whose comparison fails with a special input (an infinity, NaN or denormal in the
// box, the bounds, the pad, the direction, the min depth, the device scale / offset or the fallback rows; a value
// past 1e30, or a device scale / offset past 1e3: it amplifies the rounding of P's z row), a failing word that is
// infinite or NaN on either side (an overflow summed in another order), or an ill-conditioned case (camera_apart). Matrix entries and bounds are compared within the tolerance
// relative to their row's (their bounds') largest engine value.
// Also set apart (counted): an eye whose last bits are past the tolerance of the direction's length (it turns the view).
// Build and run: LIBS=1 hr/port/tests/run.sh light_camera [seed]
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "gsys/gsys_LocalShadow.h"
#include "port/tests/libs_compare.h"

namespace {

constexpr size_t kSize = 0x900;
constexpr size_t kLight = sizeof(gsys::LocalShadowLight);
constexpr size_t kVtable = 0x198;   // the projection's virtual table pointer (the host's)
using Buf = std::vector<uint8_t>;

void load(gsys::LocalShadowLight& l, const Buf& b) {
    uint8_t* p = reinterpret_cast<uint8_t*>(&l);
    std::memcpy(p, b.data(), kVtable);
    std::memcpy(p + kVtable + 8, b.data() + kVtable + 8, kLight - kVtable - 8);
}
void store(Buf& b, const gsys::LocalShadowLight& l) {
    const uint8_t* p = reinterpret_cast<const uint8_t*>(&l);
    std::memcpy(b.data(), p, kVtable);
    std::memcpy(b.data() + kVtable + 8, p + kVtable + 8, kLight - kVtable - 8);
}
uint32_t w32(const Buf& b, size_t off) { uint32_t v; std::memcpy(&v, b.data() + off, 4); return v; }
float f32at(const Buf& b, size_t off) { float v; std::memcpy(&v, b.data() + off, 4); return v; }
bool special(float x) { return !std::isfinite(x) || (x != 0.0f && !std::isnormal(x)) || std::fabs(x) > 1e30f; }
bool is_double(size_t off) { return off >= 0x168 && off < 0x198; }

/// The group of a float word: its matrix row, or the bounds it belongs to; its tolerance is relative to the group's
/// largest engine value (a matrix row of a rotation has entries that cancel to about 0 in one order and not the other)
/// largest engine value, or at least its floor: 1 for the projection's and the shadow matrix's rows (their
/// translations are ratios of bounds), the eye's largest coordinate for V, the box matrix and its world bounds (their
/// translations cancel the eye's).
enum class Floor { None, One, Eye };
struct Group { size_t begin, end; Floor floor; };
Group group_of(size_t off) {
    static const Group kGroups[] = {
        {0x110, 0x120, Floor::Eye}, {0x120, 0x130, Floor::Eye}, {0x130, 0x140, Floor::Eye},    // V
        {0x140, 0x158, Floor::None},                                                           // eye, at
        {0x1a4, 0x1b4, Floor::One}, {0x1b4, 0x1c4, Floor::One}, {0x1c4, 0x1d4, Floor::One},    // P
        {0x1d4, 0x1e4, Floor::One},
        {0x1e4, 0x1f4, Floor::One}, {0x1f4, 0x204, Floor::One}, {0x204, 0x214, Floor::One},    // the device P
        {0x214, 0x224, Floor::One},
        {0x230, 0x248, Floor::None},                                       // near, far, top, bottom, left, right
        {0x248, 0x258, Floor::One}, {0x258, 0x268, Floor::One}, {0x268, 0x278, Floor::One},    // the shadow matrix
        {0x278, 0x288, Floor::One},
        {0x620, 0x630, Floor::Eye}, {0x630, 0x640, Floor::Eye}, {0x640, 0x650, Floor::Eye},    // the box matrix
        {0x680, 0x698, Floor::Eye},                                                            // its world bounds
    };
    for (const Group& g : kGroups)
        if (off >= g.begin && off < g.end) return g;
    return {off, off + 4, Floor::None};
}
bool near_in_group(const Buf& want, const Buf& got, size_t off) {
    const uint32_t a = w32(want, off), b = w32(got, off);
    const Group g = group_of(off);
    if (g.end - g.begin == 4) return false;   // (no float the code computes: exact)
    if (libs_compare::near(b, a)) return true;
    const float x = std::bit_cast<float>(a), y = std::bit_cast<float>(b);
    if (!std::isfinite(x) || !std::isfinite(y)) return false;
    float scale = g.floor == Floor::One ? 1.0f : 0.0f;
    if (g.floor == Floor::Eye)
        for (size_t o = 0x140; o < 0x14c; o += 4) scale = std::fmax(scale, std::fabs(f32at(want, o)));
    for (size_t o = g.begin; o < g.end; o += 4) {
        const float v = std::fabs(f32at(want, o));
        if (std::isfinite(v) && v > scale) scale = v;
    }
    return std::fabs(x - y) <= libs_compare::tolerance * scale;
}

/// 0 equal, 1 within tolerance, 2 beyond (the first differing offset in *pAt)
int compare(const Buf& want, const Buf& got, size_t* pAt) {
    int r = 0;
    for (size_t off = 0; off < kLight;) {
        if (off == kVtable) { off += 8; continue; }
        if (is_double(off)) {
            double a, b;
            std::memcpy(&a, want.data() + off, 8), std::memcpy(&b, got.data() + off, 8);
            if (std::memcmp(&a, &b, 8) != 0) {
                float scale = 0.0f;   // relative to the eye's and the target's largest coordinate
                for (size_t o = 0x140; o < 0x158; o += 4) scale = std::fmax(scale, std::fabs(f32at(want, o)));
                const bool near = libs_compare::near(std::bit_cast<uint32_t>(float(b)), std::bit_cast<uint32_t>(float(a))) ||
                                  std::fabs(a - b) <= libs_compare::tolerance * scale;
                if (!near) { *pAt = off; return 2; }
                r = 1;
            }
            off += 8;
            continue;
        }
        const uint32_t a = w32(want, off), b = w32(got, off);
        if (a != b) {
            if (!near_in_group(want, got, off)) { *pAt = off; return 2; }
            r = 1;
        }
        off += 4;
    }
    return r;
}

uint32_t thinBoxes, farEyes;

/// The ill-conditioned camera cases: V kept from before (the eye is the target) and nearly singular (|det| below 1e-3
/// times the product of its rows' norms: its inverse amplifies the order of rounding); the engine's projection not
/// finite (a flat box: 2 / 0); a box so thin that its bounds' rounding is past the tolerance of its extent (counted); or a projection axis whose bounds are close relative to their offset (|max + min| past
/// 1e3 times max - min: P's translation amplifies the bounds' rounding).
bool camera_apart(const Buf& want) {
    float v[3][4];
    std::memcpy(v, want.data() + 0x110, sizeof v);
    const float det = v[0][0] * (v[1][1] * v[2][2] - v[1][2] * v[2][1]) - v[0][1] * (v[1][0] * v[2][2] - v[1][2] * v[2][0]) +
                      v[0][2] * (v[1][0] * v[2][1] - v[1][1] * v[2][0]);
    float norms = 1.0f;
    for (auto& r : v) norms *= std::sqrt(r[0] * r[0] + r[1] * r[1] + r[2] * r[2]);
    if (!(std::fabs(det) >= 1e-3f * norms)) return true;
    for (size_t off = 0x1a4; off < 0x224; off += 4)
        if (!std::isfinite(f32at(want, off))) return true;
    // (an axis whose extent the bounds' own rounding changes by more than the tolerance: a bound is a sum of four terms,
    // each product and sum off by at most 2^-24 of the terms' size, so 8 * 2^-24 of it; an extent takes two)
    for (int axis = 0; axis < 3; axis++) {
        double terms = std::fabs(v[axis][3]);
        for (int k = 0; k < 3; k++) {
            const double corner = std::fmax(std::fabs(f32at(want, 0x668 + 4 * k)), std::fabs(f32at(want, 0x674 + 4 * k)));
            terms += std::fabs(v[axis][k]) * corner;
        }
        const size_t off = axis == 0 ? 0x240 : axis == 1 ? 0x238 : 0x230;
        const double extent = std::fabs(double(f32at(want, off)) - f32at(want, off + 4));
        if (2 * 8 * 0x1p-24 * terms > libs_compare::tolerance * extent) { thinBoxes++; return true; }
    }
    for (size_t off = 0x230; off < 0x248; off += 8) {
        const double a = f32at(want, off), b = f32at(want, off + 4);
        if (std::fabs(a + b) > 1e3 * std::fabs(a - b)) return true;
    }
    return false;
}

}  // namespace

int main(int, char** argv) {
    FILE* f = std::fopen(argv[1], "rb");
    if (!f) return 2;
    uint32_t n[2];
    if (std::fread(n, 4, 2, f) != 2) return 2;
    uint32_t bad[2] = {}, inexact = 0, apart[2] = {}, other_class = 0;
    static gsys::LocalShadowLight l;
    for (uint32_t i = 0; i < n[0]; i++) {
        Buf in(kSize), want(kSize);
        uint32_t res;
        if (std::fread(in.data(), 1, kSize, f) != kSize || std::fread(&res, 4, 1, f) != 1 ||
            std::fread(want.data(), 1, kSize, f) != kSize)
            return 2;
        load(l, in);
        const bool r = l.UpdateBox();
        Buf got = in;
        store(got, l);
        size_t at = 0;
        int c = compare(want, got, &at);
        if (r != (res != 0)) c = 2;
        if (c == 2) {
            bool sp = false;
            for (size_t off : {0x650, 0x654, 0x658, 0x65c, 0x660, 0x664, 0x6c4, 0x6c8, 0x6cc}) sp |= special(f32at(in, off));
            if (sp && r == (res != 0)) { apart[0]++; continue; }
            if (bad[0]++ < 5) std::printf("box %u: returned %u / %d, +0x%zx engine %08x libs %08x\n", i, res, r, at, w32(want, at), w32(got, at));
        }
        inexact += c == 1;
    }
    for (uint32_t i = 0; i < n[1]; i++) {
        Buf in(kSize), want(kSize);
        int32_t gmode;
        uint64_t near_fn, far_fn;
        uint32_t prev[12];
        if (std::fread(in.data(), 1, kSize, f) != kSize || std::fread(&gmode, 4, 1, f) != 1 ||
            std::fread(&near_fn, 8, 1, f) != 1 || std::fread(&far_fn, 8, 1, f) != 1 ||
            std::fread(prev, 4, 12, f) != 12 || std::fread(want.data(), 1, kSize, f) != kSize)
            return 2;
        if ((near_fn >= 0x300000 && near_fn < 0x310000) || (far_fn >= 0x300000 && far_fn < 0x310000)) {
            other_class++;
            continue;
        }
        load(l, in);
        l.minDepth = f32at(in, 0x7b8);                 // the caller's minDepth = length
        nn::util::MatrixRowMajor4x3f fallback;
        std::memcpy(&fallback, prev, sizeof fallback);
        l.UpdateCamera(gmode, fallback);
        Buf got = in;
        store(got, l);
        std::memcpy(got.data() + 0x2a0, &l.minDepth, 4);
        size_t at = 0;
        const int c = compare(want, got, &at);
        if (c == 2) {
            bool sp = special(f32at(in, 0x7b8));
            for (size_t off : {0x228, 0x22c}) sp |= special(f32at(in, off)) || std::fabs(f32at(in, off)) > 1e3f;
            for (size_t off = 0x668; off < 0x680; off += 4) sp |= special(f32at(in, off));
            for (size_t off = 0x2a4; off < 0x2b0; off += 4) sp |= special(f32at(in, off));
            for (uint32_t w : prev) sp |= special(std::bit_cast<float>(w));
            // (an eye so far out that its last bits turn the view: libs' eye and target are within 8 of their last bits of
            // the engine's, and that difference is past the tolerance of the direction's length)
            double moved = 0, far = 0, length = 0;
            for (size_t off = 0x140; off < 0x158; off += 4) {
                moved = std::fmax(moved, std::fabs(double(f32at(want, off)) - f32at(got, off)));
                far = std::fmax(far, std::fabs(double(f32at(want, off))));
            }
            for (size_t off = 0x2a4; off < 0x2b0; off += 4) length += double(f32at(in, off)) * f32at(in, off);
            if (moved <= 8 * 0x1p-23 * far && moved > libs_compare::tolerance * std::sqrt(length)) { apart[1]++, farEyes++; continue; }
            const bool inf_result = !std::isfinite(f32at(want, at)) || !std::isfinite(f32at(got, at));
            if (sp || inf_result || camera_apart(want)) { apart[1]++; continue; }
            if (bad[1]++ < 8) std::printf("camera %u: +0x%zx engine %08x libs %08x\n", i, at, w32(want, at), w32(got, at));
        }
        inexact += c == 1;
    }
    libs_compare::summary(n[0] + n[1], bad[0] + bad[1], inexact);
    std::printf("cameras set apart for a box thin against its distance: %u, for an eye too far out for its direction: %u\n", thinBoxes, farEyes);
    std::printf("box %u / camera %u differ; set apart: box %u, camera %u; another projection class: %u\n", bad[0],
                bad[1], apart[0], apart[1], other_class);
    return bad[0] + bad[1] != 0;
}
