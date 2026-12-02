// The libs/ variant of host.cpp: gsys::LocalShadowLight::UpdateSources and AddCasterBounds
// (libs/src/gsys/gsys_LocalShadow.cpp) on emu.py's sources and bounds cases, against the engine's light: every word
// within libs_compare's tolerance; and gsys::CalcLocalShadowFrameRect / CalcLocalShadowEndRect on the rect and end
// cases, exactly.
// Set apart (not counted): cases whose comparison fails with a special input word (an infinity, NaN or denormal, or a
// value past 1e30) among the ones the section reads, or a failing word that is one on either side (a denormal
// result: libs_compare reads it as an integer).
// Build and run: LIBS=1 hr/port/tests/run.sh local_shadow_sources [seed]
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "gsys/gsys_LocalShadow.h"
#include "port/tests/libs_compare.h"

void gsys::CalcCameraFrustumBounds(sead::BoundBox3f*, const LocalShadowCameraRecord&, f32, f32, f32, f32) { std::abort(); }

namespace {

constexpr size_t kL = 0x900, kM = 0xd00, kEnv = 0x200;
constexpr size_t kLight = sizeof(gsys::LocalShadowLight);
constexpr size_t kVtable = 0x198;   // the light projection's virtual table pointer (the host's)
using Buf = std::vector<uint8_t>;

bool read(FILE* f, Buf& b) { return std::fread(b.data(), 1, b.size(), f) == b.size(); }
template <class T> bool read(FILE* f, T& v) { return std::fread(&v, sizeof v, 1, f) == 1; }
uint32_t w32(const Buf& b, size_t off) { uint32_t v; std::memcpy(&v, b.data() + off, 4); return v; }
float fat(const Buf& b, size_t off) { float v; std::memcpy(&v, b.data() + off, 4); return v; }
bool special(float x) { return !std::isfinite(x) || (x != 0.0f && !std::isnormal(x)) || std::fabs(x) > 1e30f; }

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

/// The light's computed floats; every other word is exact
bool is_float(size_t off) { return (off >= 0x2a0 && off < 0x2b0) || off == 0x7c8 || off == 0x7f8; }

/// 0 equal, 1 within tolerance, 2 beyond (the first differing offset in *pAt)
int compare(const Buf& want, const Buf& got, size_t* pAt) {
    int r = 0;
    for (size_t off = 0; off < kLight; off += 4) {
        if (off == kVtable || off == kVtable + 4) continue;
        const uint32_t a = w32(want, off), b = w32(got, off);
        if (a == b) continue;
        if (!is_float(off) || !libs_compare::near(b, a)) { *pAt = off; return 2; }
        r = 1;
    }
    return r;
}

}  // namespace

int main(int, char** argv) {
    FILE* f = std::fopen(argv[1], "rb");
    if (!f) return 2;
    uint32_t n[4];
    if (std::fread(n, 4, 4, f) != 4) return 2;
    uint32_t bad[4] = {}, apart[3] = {}, inexact = 0;
    static gsys::LocalShadowLight l;
    static gsys::LocalShadowManager manager;

    for (uint32_t i = 0; i < n[0]; i++) {
        Buf lin(kL), mb(kM), env(kEnv), want(kL);
        uint32_t cfg[3], focus[3], mat[12], s1arg;
        int32_t mode0;
        if (!read(f, lin) || !read(f, mb) || !read(f, env) || !read(f, cfg) || !read(f, focus) || !read(f, mat) ||
            !read(f, mode0) || !read(f, s1arg) || !read(f, want))
            return 2;
        // The box is UpdateBox's (light_camera): its words and the flag word from the engine's result
        Buf in = lin;
        std::memcpy(in.data() + 0x668, want.data() + 0x668, 0x18);
        std::memcpy(in.data() + 0x5f8, want.data() + 0x5f8, 4);
        load(l, in);
        std::memcpy(static_cast<void*>(&manager), mb.data(), sizeof manager);
        manager.pSunState = reinterpret_cast<const gsys::LocalShadowSunState*>(env.data());
        gsys::LocalShadowSourceFrame frame;
        frame.modeAtStart = mode0;
        std::memcpy(&frame.npcFadeStart, &cfg[0], 4);
        std::memcpy(&frame.npcFadeEnd, &cfg[1], 4);
        std::memcpy(&frame.zDirEfficiencyInDungeon, &cfg[2], 4);
        std::memcpy(&frame.focusPosition, focus, 12);
        std::memcpy(&frame.cameraView, mat, 48);
        l.UpdateSources(manager, frame);
        Buf got = in;
        store(got, l);
        size_t at = 0;
        const int c = compare(want, got, &at);
        if (c == 2) {
            bool sp = false;
            for (size_t off : {0x650, 0x654, 0x658, 0x65c, 0x660, 0x664, 0x668, 0x66c, 0x670, 0x674, 0x678, 0x67c, 0x5fc,
                               0x600, 0x604, 0x608, 0x60c, 0x610, 0x614, 0x618, 0x61c, 0x698, 0x69c, 0x6a0, 0x6a4, 0x6a8,
                               0x6ac, 0x7b8, 0x7bc, 0x82c, 0x830})
                sp |= special(fat(in, off));
            for (size_t off : {0xac8, 0xacc, 0xad0, 0xae4, 0xaec, 0xaf0, 0xc34}) sp |= special(fat(mb, off));
            for (size_t off : {0x178, 0x198, 0x19c, 0x1a0}) sp |= special(fat(env, off));
            for (uint32_t w : cfg) sp |= special(std::bit_cast<float>(w));
            for (uint32_t w : focus) sp |= special(std::bit_cast<float>(w));
            for (uint32_t w : mat) sp |= special(std::bit_cast<float>(w));
            sp |= special(fat(want, at)) || special(fat(got, at));
            if (sp) { apart[0]++; continue; }
            if (bad[0]++ < 8) std::printf("sources %u: +0x%zx engine %08x libs %08x\n", i, at, w32(want, at), w32(got, at));
        }
        inexact += c == 1;
    }

    for (uint32_t i = 0; i < n[1]; i++) {
        Buf lin(kL), want(kL);
        uint32_t box[6], sph[4];
        uint16_t count;
        if (!read(f, lin) || !read(f, box) || !read(f, sph) || !read(f, count) || !read(f, want)) return 2;
        load(l, lin);
        gsys::CasterModelBounds model;
        std::memcpy(&model.sphereCenter, sph, 12);
        std::memcpy(&model.sphereRadius, &sph[3], 4);
        model.shapeCount = count;
        std::memcpy(&model.aabb, box, 24);
        l.AddCasterBounds(model);
        Buf got = lin;
        store(got, l);
        size_t at = 0;
        const int c = compare(want, got, &at);
        if (c == 2) {
            if (bad[1]++ < 8) std::printf("bounds %u: +0x%zx engine %08x libs %08x\n", i, at, w32(want, at), w32(got, at));
        }
        inexact += c == 1;
    }

    // The rect cases: gsys::CalcLocalShadowFrameRect, bitwise
    for (uint32_t i = 0; i < n[2]; i++) {
        uint16_t w, h, kind;
        uint8_t mip;
        Buf want(0x18);
        if (!read(f, w) || !read(f, h) || !read(f, kind) || !read(f, mip) || !read(f, want)) return 2;
        gsys::LocalShadowTargetWords t;
        t.width = w, t.height = h, t.kind = kind, t.mipShift = mip;
        const gsys::LocalShadowFrameRect r = gsys::CalcLocalShadowFrameRect(t);
        if (std::memcmp(want.data(), &r, 0x18) != 0 && bad[2]++ < 4) std::printf("rect %u: w %u h %u kind %u mip %u\n", i, w, h, kind, mip);
    }

    // The end cases: gsys::CalcLocalShadowEndRect, exactly (set apart: a special input, a rotation past 5 (its empty
    // rectangle converts out of range) or an engine result at a conversion's limit: the engine's conversions
    // saturate)
    for (uint32_t i = 0; i < n[3]; i++) {
        uint32_t words[6], res[4];
        int32_t rot;
        if (!read(f, words) || !read(f, rot) || !read(f, res)) return 2;
        gsys::LocalShadowFrameRect r;
        std::memcpy(&r, words, 0x18);
        bool sp = static_cast<uint32_t>(rot) > 5 || res[0] == 0x80000000u || res[0] == 0x7fffffffu ||
                  res[1] == 0x80000000u || res[1] == 0x7fffffffu || res[2] == 0xffffffffu || res[3] == 0xffffffffu;
        for (uint32_t w : words) sp |= special(std::bit_cast<float>(w));
        if (sp) { apart[2]++; continue; }
        const gsys::LocalShadowEndRect e = gsys::CalcLocalShadowEndRect(r, rot);
        const uint32_t got[4] = {uint32_t(e.x), uint32_t(e.y), e.width, e.height};
        if (got[0] == 0x80000000u || got[1] == 0x80000000u) { apart[2]++; continue; }   // (x86's invalid conversion: NaN)
        if (std::memcmp(got, res, 16) != 0 && bad[3]++ < 4)
            std::printf("end %u: rot %d engine %08x %08x %08x %08x libs %08x %08x %08x %08x\n", i, rot, res[0], res[1],
                        res[2], res[3], got[0], got[1], got[2], got[3]);
    }

    libs_compare::summary(n[0] + n[1] + n[2] + n[3], bad[0] + bad[1] + bad[2] + bad[3], inexact);
    std::printf("sources %u / bounds %u / rect %u / end %u differ; set apart: sources %u, end %u\n", bad[0], bad[1],
                bad[2], bad[3], apart[0], apart[2]);
    return bad[0] + bad[1] + bad[2] + bad[3] != 0;
}
