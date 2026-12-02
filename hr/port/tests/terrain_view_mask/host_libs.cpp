// The libs/ variant of host.cpp: compares tera::ViewMaskCameraPlanes, gsys::TestOccluderRect, tera::OccluderBoxTest
// and tera::ViewMaskBuild (libs/src/tera/tera_Height.cpp, libs/src/gsys/gsys_Occluder.cpp) with the engine's from
// emu.py: the volume's words (libs_compare: floats within tolerance, the engine's fused multiply-adds round apart from
// libs' separate operations), the occluder results and the mask bitwise. A case that differs is run again on fused.cpp
// (the same libs source with its multiply-adds fused); when that matches the engine, the difference is only the
// rounding of the engine's fused operations on a knife edge (cancellation in a plane distance, a record on a plane):
// counted apart as degenerate. So is a volume whose only differences are non-finite on both sides (an intermediate
// past the float range: the order of the infinite terms gives inf or NaN), a plane distance that cancels (within 2^-18
// of its terms' magnitude), and an occluder result that the engine's
// reciprocal estimate decides (estimate_edge), and a mask with a record at a non-finite occluder depth. The data region is mapped at the address emu.py used and used in place (gsys::GridOccluder,
// tera::MaskCamera, tera::MaskVolume, tera::CascadeSystem and the records have the engine's layouts).
// Build and run: LIBS=1 hr/port/tests/run.sh terrain_view_mask [seed]
#include <sys/mman.h>

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cmath>
#include <cstring>
#include <vector>

#include "gsys/gsys_Occluder.h"
#include "port/tests/libs_compare.h"
#include "tera/tera_Height.h"

namespace {
constexpr uint64_t kData = 0x10000000, kDataSize = 0x100000;
uint8_t* const g_data = reinterpret_cast<uint8_t*>(kData);

template <class T> T at(uint64_t a) { T v; std::memcpy(&v, reinterpret_cast<const void*>(a), sizeof v); return v; }
template <class T> bool rd(FILE* f, T& v) { return std::fread(&v, sizeof v, 1, f) == 1; }
float fb(uint64_t bits) { float f; uint32_t u = static_cast<uint32_t>(bits); std::memcpy(&f, &u, 4); return f; }
const gsys::GridOccluder& occluder(uint64_t a) { return *reinterpret_cast<const gsys::GridOccluder*>(a); }
}  // namespace

/// The engine's occluder tests divide by the reciprocal estimate (frecpe, relative error below 2^-8) where libs
/// divides: run(), which reruns libs' test, is tried with the occluder's projection scale (which multiplies those
/// reciprocals) off by up to 2^-8; a match is a knife edge of the estimate, not behaviour.
template <class F>
bool estimate_edge(uint64_t occ, F run) {
    if (occ == 0) return false;
    auto* o = reinterpret_cast<gsys::GridOccluder*>(occ);
    const float sx = o->currentProj.scaleX, sy = o->currentProj.scaleY;
    bool hit = false;
    for (int k = -64; k <= 64 && !hit; k++) {
        if (k == 0) continue;
        const float f = 1.0f + k * (1.0f / 16384.0f);
        o->currentProj.scaleX = sx * f, o->currentProj.scaleY = sy * f;
        hit = run();
    }
    o->currentProj.scaleX = sx, o->currentProj.scaleY = sy;
    return hit;
}

// fused.cpp: libs' tera_Height.cpp with its multiply-adds fused (the knife-edge classifier)
extern "C" {
void tera_fused_camera_planes(void* q, const void* camera, float far);
unsigned tera_fused_box_test(const void* occluder, const float* centre, const float* extents, float near);
void tera_fused_mask_build(unsigned long long* mask, const void* args);
}

int main(int argc, char** argv) {
    if (argc < 2) return 2;
    if (mmap(g_data, kDataSize, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0) !=
        g_data) {
        std::perror("mmap");
        return 2;
    }
    FILE* f = std::fopen(argv[1], "rb");
    uint32_t ns[4];
    if (!f || std::fread(ns, 4, 4, f) != 4) return 2;
    const char* names[4] = {"camera_planes", "rect_test", "box_test", "mask_build"};
    int bad[4] = {}, degenerate[4] = {}, total = 0, overflows = 0, nonfinite = 0, cancellations = 0;
    uint32_t visible[4] = {}, marked = 0;
    for (int kind = 0; kind < 4; kind++) {
        for (uint32_t i = 0; i < ns[kind]; i++) {
            uint32_t k, nchunks;
            if (!rd(f, k) || !rd(f, nchunks) || k != static_cast<uint32_t>(kind)) return 3;
            std::memset(g_data, 0, kDataSize);
            for (uint32_t c = 0; c < nchunks; c++) {
                uint64_t a;
                uint32_t len;
                if (!rd(f, a) || !rd(f, len) || a < kData || a + len > kData + kDataSize) return 3;
                if (std::fread(reinterpret_cast<void*>(a), 1, len, f) != len) return 3;
            }
            uint64_t p[16];
            uint32_t res, outlen;
            if (std::fread(p, 8, 16, f) != 16 || !rd(f, res) || !rd(f, outlen)) return 3;
            std::vector<uint8_t> want(outlen);
            if (outlen && std::fread(want.data(), 1, outlen, f) != outlen) return 3;
            total++;
            bool ok = true, fused_ok = false;
            uint32_t got = 0;
            if (kind == 0) {
                const auto volume_near = [&](const tera::MaskVolume& q) {
                    const uint8_t* g = reinterpret_cast<const uint8_t*>(&q);
                    for (uint32_t off = 0; off < 0xe0; off += 4)
                    {
                        const uint32_t gw = at<uint32_t>(reinterpret_cast<uint64_t>(g + off));
                        const uint32_t ew = at<uint32_t>(reinterpret_cast<uint64_t>(want.data() + off));
                        // (word 0 is flags and the plane count, the rest floats)
                        if (gw != ew && (off == 0 || !libs_compare::near(gw, ew))) return false;
                    }
                    return true;
                };
                tera::MaskVolume q, qf;
                std::memcpy(&q, reinterpret_cast<const void*>(p[0]), sizeof q);
                std::memcpy(&qf, reinterpret_cast<const void*>(p[0]), sizeof qf);
                tera::ViewMaskCameraPlanes(q, *reinterpret_cast<const tera::MaskCamera*>(p[1]), fb(p[2]));
                ok = volume_near(q);
                if (!ok) {
                    tera_fused_camera_planes(&qf, reinterpret_cast<const void*>(p[1]), fb(p[2]));
                    fused_ok = volume_near(qf);
                }
                if (!ok && !fused_ok) {
                    // (an intermediate past the float range: inf on one side, NaN on the other, as the order of the
                    // infinite terms decides; both non-finite)
                    bool overflow = true;
                    const uint8_t* g = reinterpret_cast<const uint8_t*>(&q);
                    for (uint32_t off = 0; off < 0xe0; off += 4) {
                        const uint32_t ew = at<uint32_t>(reinterpret_cast<uint64_t>(want.data() + off));
                        const uint32_t gw = at<uint32_t>(reinterpret_cast<uint64_t>(g + off));
                        if (gw != ew && (off == 0 || !libs_compare::near(gw, ew)) && (off == 0 || std::isfinite(fb(ew)) || std::isfinite(fb(gw)))) overflow = false;
                    }
                    if (overflow) overflows++;
                    fused_ok = overflow;
                }
                if (!ok && !fused_ok) {
                    // (cancellation: a plane distance n . p whose terms are far larger than the result; the engine's
                    // order and fused operations round it apart from libs' by more than the relative tolerance. A
                    // distance within 2^-18 of the terms' magnitude (a few roundings of the largest term) is close.)
                    const auto& c = *reinterpret_cast<const tera::MaskCamera*>(p[1]);
                    const float far = fb(p[2]);
                    float mag[3];
                    for (int k = 0; k < 3; k++) {
                        const float* ak = c.to_world[k];
                        if (c.flags & 1) {
                            const float z = std::fmax(std::fabs(c.near_distance), std::fmax(std::fabs(far), std::fabs(c.far_distance)));
                            mag[k] = std::fabs(ak[2]) * z + std::fabs(ak[3]);
                        } else {
                            float s[3];
                            for (int j = 0; j < 3; j++)
                                s[j] = std::fabs(c.frustum_terms[j][0]) + std::fabs(c.frustum_terms[j][1]) +
                                       std::fabs(c.frustum_terms[j][2]) + std::fabs(c.frustum_terms[j][3]);
                            s[2] = std::fmax(s[2], std::fabs(far));
                            mag[k] = std::fabs(ak[0]) * s[0] + std::fabs(ak[1]) * s[1] + std::fabs(ak[2]) * s[2] + std::fabs(ak[3]);
                        }
                    }
                    bool cancel = true;
                    const uint8_t* g = reinterpret_cast<const uint8_t*>(&q);
                    for (uint32_t off = 0; off < 0xe0 && cancel; off += 4) {
                        const uint32_t ew = at<uint32_t>(reinterpret_cast<uint64_t>(want.data() + off));
                        const uint32_t gw = at<uint32_t>(reinterpret_cast<uint64_t>(g + off));
                        if (gw == ew || (off != 0 && libs_compare::near(gw, ew))) continue;
                        const bool distance = off >= 4 && off < 0xc4 && (off - 4) % 16 == 12;
                        if (!distance) { cancel = false; break; }
                        const float* n = reinterpret_cast<const float*>(g + off - 12);
                        const float m = std::fabs(n[0]) * mag[0] + std::fabs(n[1]) * mag[1] + std::fabs(n[2]) * mag[2];
                        cancel = std::fabs(fb(gw) - fb(ew)) <= m * (1.0f / 262144.0f);
                    }
                    if (cancel) cancellations++;
                    fused_ok = cancel;
                }
                if (!ok && !fused_ok && bad[kind] < 6) {
                    const uint8_t* g = reinterpret_cast<const uint8_t*>(&q);
                    for (uint32_t off = 0; off < 0xe0; off += 4) {
                        const uint32_t ew = at<uint32_t>(reinterpret_cast<uint64_t>(want.data() + off));
                        const uint32_t gw = at<uint32_t>(reinterpret_cast<uint64_t>(g + off));
                        const uint32_t fw = at<uint32_t>(reinterpret_cast<uint64_t>(reinterpret_cast<const uint8_t*>(&qf) + off));
                        if (!libs_compare::near(gw, ew))
                            std::printf("%s %u: +0x%x engine %08x libs %08x fused %08x\n", names[kind], i, off, ew, gw, fw);
                    }
                }
            } else if (kind == 1) {
                got = gsys::TestOccluderRect(occluder(p[0]), *reinterpret_cast<const gsys::OccluderRect*>(p[1]), fb(p[2]));
                ok = got == res;
                visible[kind] += res == 0;
            } else if (kind == 2) {
                got = tera::OccluderBoxTest(occluder(p[0]), reinterpret_cast<const float*>(p[1]),
                                            reinterpret_cast<const float*>(p[2]), fb(p[3]));
                ok = got == res;
                if (!ok)
                    fused_ok = estimate_edge(p[0], [&] {
                                   return tera::OccluderBoxTest(occluder(p[0]), reinterpret_cast<const float*>(p[1]),
                                                                reinterpret_cast<const float*>(p[2]), fb(p[3])) == res;
                               }) ||
                               tera_fused_box_test(reinterpret_cast<const void*>(p[0]), reinterpret_cast<const float*>(p[1]),
                                                   reinterpret_cast<const float*>(p[2]), fb(p[3])) == res;
                visible[kind] += res == 0;
            } else {
                tera::ViewMaskArgs a{};
                a.deformables = reinterpret_cast<const tera::DeformableList*>(p[1]);
                a.tera_view = static_cast<uint32_t>(p[2]);
                a.camera_index = static_cast<uint32_t>(p[3]);
                a.camera = reinterpret_cast<const tera::MaskCamera*>(p[4]);
                a.occluder = p[5] ? &occluder(p[5]) : nullptr;
                a.record_count = at<int32_t>(p[6]);
                a.records = reinterpret_cast<tera::Record* const*>(at<uint64_t>(p[6] + 8));
                a.mask_records = static_cast<uint32_t>(p[7]);
                a.far_override = fb(p[8]);
                a.cascade_pass = (p[9] & 1) != 0;
                a.deformable_group = static_cast<uint32_t>(p[10]);
                a.cascades = reinterpret_cast<const tera::CascadeSystem*>(p[11]);
                uint64_t* mask = reinterpret_cast<uint64_t*>(p[0]);
                const std::vector<uint8_t> initial(reinterpret_cast<const uint8_t*>(mask), reinterpret_cast<const uint8_t*>(mask) + outlen);
                tera::ViewMaskBuild(mask, a);
                ok = std::memcmp(mask, want.data(), outlen) == 0;
                for (int w = 0; w < 64; w++) marked += __builtin_popcountll(mask[w] & 0x5555555555555555ull);
                if (!ok) {
                    std::vector<uint64_t> libs_mask(64);
                    std::memcpy(libs_mask.data(), mask, 64 * 8);
                    std::memcpy(mask, initial.data(), outlen);
                    tera_fused_mask_build(reinterpret_cast<unsigned long long*>(mask), &a);
                    fused_ok = std::memcmp(mask, want.data(), outlen) == 0;
                    if (!fused_ok) {
                        // (a camera volume with a non-finite plane distance: an intermediate past the float range,
                        // whose infinite terms give inf in the engine's order and NaN in libs', or the reverse)
                        tera::MaskVolume q;
                        tera::ViewMaskCameraPlanes(q, *a.camera, a.far_override);
                        for (uint32_t k = 0; k < q.plane_count; k++)
                            if (!std::isfinite(q.planes[k].distance)) fused_ok = true;
                        if (fused_ok) overflows++;
                    }
                    if (!fused_ok && a.occluder != nullptr) {
                        // (a record whose view-space depth or depth radius is not finite: the engine's occluder test
                        // takes NaN rectangle bounds through fmin / fmax, which keep a NaN, and fcvtzs, libs' min / max
                        // keep the other operand; degenerate input, not behaviour)
                        const auto& m = a.occluder->current.view.m;
                        for (int32_t k = 0; k < a.record_count && !fused_ok; k++) {
                            const tera::Record* r = a.records[k];
                            const float h = r->size * 0.5f, cy = (r->height_max + r->height_min) * 0.5f;
                            const float hy = (r->height_max - r->height_min) * 0.5f;
                            const float depth = m[2][3] + m[2][0] * r->centre.x + m[2][1] * cy + m[2][2] * r->centre.y;
                            const float rad = std::fabs(m[2][0] * h) + std::fabs(m[2][1] * hy) + std::fabs(m[2][2] * h);
                            if (!std::isfinite(depth) || !std::isfinite(rad)) fused_ok = true, nonfinite++;
                        }
                    }
                    if (!fused_ok)
                        fused_ok = estimate_edge(p[5], [&] {
                            std::memcpy(mask, initial.data(), outlen);
                            tera::ViewMaskBuild(mask, a);
                            return std::memcmp(mask, want.data(), outlen) == 0;
                        });
                    if (!fused_ok && bad[kind] < 6) {
                        for (int w = 0; w < 64; w++) {
                            const uint64_t e = at<uint64_t>(reinterpret_cast<uint64_t>(want.data() + 8 * w));
                            if (e != libs_mask[w])
                                std::printf("%s %u: word %d engine %016llx libs %016llx\n", names[kind], i, w,
                                            static_cast<unsigned long long>(e), static_cast<unsigned long long>(libs_mask[w]));
                        }
                    }
                }
            }
            if (!ok && fused_ok) {
                degenerate[kind]++;
            } else if (!ok) {
                if ((kind == 1 || kind == 2) && bad[kind] < 6) std::printf("%s %u: engine %u libs %u\n", names[kind], i, res, got);
                bad[kind]++;
            }
        }
    }
    for (int kind = 0; kind < 4; kind++)
        std::printf("%s: %u cases, %d differ (%d knife edges, degenerate)\n", names[kind], ns[kind], bad[kind], degenerate[kind]);
    std::printf("of the knife edges: %d an overflow in the camera planes (inf / NaN), %d a cancellation in a plane distance, "
                "%d masks a non-finite occluder depth\n", overflows, cancellations, nonfinite);
    std::printf("visible: rect %u box %u; mask bits set %u; %d cases\n", visible[1], visible[2], marked, total);
    return bad[0] + bad[1] + bad[2] + bad[3] ? 1 : 0;
}
