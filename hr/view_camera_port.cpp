// N2: the main view's c3 camera members from hr's camera (view_camera_port.h).
#include "view_camera_port.h"

#include <cmath>
#include <cstdio>
#include <cstring>

#include "../hrhost/engine_blocks.h"
#include "agl/agl_DrawContext.h"
#include "gsys/gsys_View.h"
#include "layouts.h"
#include "sead/sead_Projection.h"

namespace hr {

namespace ctx = layout::context;

const C3Range kViewCameraMembers[5] = {{ctx::matrices, ctx::matrices_size, "m0"},
                                       {ctx::depth_params, ctx::depth_params_size, "m1"},
                                       {ctx::view_flags, 0x10, "m18"},
                                       {ctx::frustum_depth, 0x224, "m22"},
                                       {ctx::view_u64, ctx::view_u64_size, "m24"}};

bool ViewCameraInputs::parse(const uint8_t* b, size_t size) {
    if (size != sizeof(view_camera_in) + sizeof engine_view) return false;
    view_camera_in h;
    std::memcpy(&h, b, sizeof h);
    pipeline_mask = h.pipeline_mask, range_flag = h.range_flag;
    std::memcpy(static_cast<void*>(&engine_view), b + sizeof h, sizeof engine_view);
    return true;
}

void view_camera_record(const MirrorCamera& cam, const ViewCameraInputs& in, agl::ViewCamera& out) {
    out = in.engine_view;   // (the registration fields; the rest is written below)
    nn::util::MatrixRowMajor4x3f view;
    std::memcpy(view.m, cam.view, sizeof view.m);
    sead::PerspectiveProjection proj(cam.near_, cam.far_, cam.fovy, cam.aspect);
    proj.SetOffset({cam.offset[0], cam.offset[1]});
    // (the graphics system's depth mode, as the engine's frustum took it)
    agl::UpdateViewCamera(out, view, proj, view, in.engine_view.userData, in.engine_view.frustum.depthRangeZeroToOne);
}

std::vector<uint8_t> view_camera_c3(const agl::ViewCamera& view, const ViewCameraInputs& in, size_t size) {
    std::vector<uint8_t> c3(size);
    agl::UniformBlockMember entries[25] = {};
    entries[gsys::ViewBlockMatricesMember].offset = ctx::matrices;
    entries[gsys::ViewBlockDepthMember].offset = ctx::depth_params;
    entries[gsys::ViewBlockViewFlagsMember].offset = ctx::view_flags;
    entries[gsys::ViewBlockFrustumMember].offset = ctx::frustum_depth;
    entries[gsys::ViewBlockUserDataMember].offset = ctx::view_u64;
    const agl::UniformBlockLayout layout{entries};
    agl::ViewCamera camera;
    camera.viewMatrix = view.viewMatrix, camera.frustum = view.frustum, camera.viewParam = view.viewParam;
    camera.flags468 = view.flags468, camera.userData = view.userData;
    camera.viewBlock.SetLayout(&layout);
    camera.viewBlock.SetCpuAddress(c3.data());
    if (size >= ctx::view_u64 + ctx::view_u64_size) gsys::WriteViewCameraMembers(camera, in.pipeline_mask, in.range_flag != 0);
    return c3;
}

void write_view_depth_grid(const gsys::DepthGridStaging& grid, uint8_t* c3, size_t size) {
    if (size < ctx::occlusion_depth_grid + sizeof grid) return;
    agl::UniformBlockMember entries[24] = {};
    entries[gsys::ViewBlockDepthGridMember].offset = ctx::occlusion_depth_grid;
    const agl::UniformBlockLayout layout{entries};
    agl::UniformBlock block;
    block.SetLayout(&layout);
    block.SetCpuAddress(c3);
    const gsys::GridOccluder occluder;   // (the copy only tests that the view has one)
    gsys::WriteViewCameraDepthGrid(block, &occluder, &grid);
}

namespace {

/// Counts one region's words: bitwise equal, within 1e-4 (relative, 1e-3 absolute), beyond; the first beyond into `first`
void count_words(const char* name, const uint8_t* a, const uint8_t* b, size_t n, std::string& line, std::string& first, bool& bad) {
    size_t eq = 0, near = 0, far = 0;
    for (size_t o = 0; o + 4 <= n; o += 4) {
        uint32_t x, y;
        std::memcpy(&x, a + o, 4), std::memcpy(&y, b + o, 4);
        if (x == y) {
            eq++;
            continue;
        }
        float fx, fy;
        std::memcpy(&fx, &x, 4), std::memcpy(&fy, &y, 4);
        const float d = std::fabs(fx - fy), m = std::fmax(std::fabs(fx), std::fabs(fy));
        if (std::isfinite(d) && (d <= 1e-3f || d <= 1e-4f * m)) {
            near++;
            continue;
        }
        if (far++ == 0 && first.size() < 900) {
            char t[128];
            std::snprintf(t, sizeof t, " [%s +%#zx: hr %.9g, engine %.9g]", name, o, fx, fy);
            first += t;
        }
    }
    char t[96];
    std::snprintf(t, sizeof t, " %s %zu/%zu/%zu", name, eq, near, far);
    line += t;
    bad |= far != 0;
}

/// Counts planes (normal x, y, z at +0, d at +d_at; `stride` bytes apart): equal, within (normals within 0.5 degrees, d
/// within 1% of max(1, |d|, scale)), beyond. scale: the eye's distance from the origin for world planes (a normal 0.5
/// degrees off moves d by up to that times the eye's distance), else 0. The side planes come from the cross product of the near and far corners' differences
/// (far 25000 against near 0.1): their words carry the engine's rounding (fused multiply-adds) at the 1e-3 level, so they
/// are judged as planes, not word by word
void count_planes(const char* name, const uint8_t* a, const uint8_t* b, size_t count, size_t stride, size_t d_at, float scale,
                  std::string& line, std::string& first, bool& bad) {
    size_t eq = 0, near = 0, far = 0;
    for (size_t i = 0; i < count; i++) {
        float p[3], q[3], dp, dq;
        std::memcpy(p, a + stride * i, 12), std::memcpy(q, b + stride * i, 12);
        std::memcpy(&dp, a + stride * i + d_at, 4), std::memcpy(&dq, b + stride * i + d_at, 4);
        if (!std::memcmp(a + stride * i, b + stride * i, d_at + 4)) {
            eq++;
            continue;
        }
        const float dot = p[0] * q[0] + p[1] * q[1] + p[2] * q[2];
        const float lp = std::sqrt(p[0] * p[0] + p[1] * p[1] + p[2] * p[2]), lq = std::sqrt(q[0] * q[0] + q[1] * q[1] + q[2] * q[2]);
        const bool ok = lp > 0 && lq > 0 && dot / (lp * lq) >= 0.99996f && std::fabs(dp - dq) <= 0.01f * std::fmax(std::fmax(1.0f, scale), std::fabs(dq));
        if (ok) {
            near++;
            continue;
        }
        if (far++ == 0 && first.size() < 900) {
            char t[200];
            std::snprintf(t, sizeof t, " [%s %zu: hr (%.7g %.7g %.7g %.7g), engine (%.7g %.7g %.7g %.7g)]", name, i, p[0], p[1], p[2], dp, q[0], q[1], q[2], dq);
            first += t;
        }
    }
    char t[96];
    std::snprintf(t, sizeof t, " %s %zu/%zu/%zu", name, eq, near, far);
    line += t;
    bad |= far != 0;
}

}  // namespace

std::string view_camera_check(const agl::ViewCamera& hr_view, const agl::ViewCamera& engine_view, const std::vector<uint8_t>& hr_c3,
                              const std::vector<uint8_t>& engine_c3, std::string& summary) {
    std::string first;
    bool bad = false;
    summary = "record (equal / within / beyond):";
    const auto* a = reinterpret_cast<const uint8_t*>(&hr_view);
    const auto* b = reinterpret_cast<const uint8_t*>(&engine_view);
    const struct {
        const char* name;
        size_t offset, size;
    } fields[] = {{"view", 0x0, 0x30}, {"inverse", 0x30, 0x30}, {"F.corners", 0xa8, 0x60}, {"F.view", 0x108, 0xa0},
                  {"F.proj", 0x1a8, 0x80}, {"F.scalars", 0x228, 0x28}, {"F.box", 0x2b0, 0x18}, {"F.flags", 0x2c8, 0x4},
                  {"volume.box", 0x2f0, 0x20}, {"volume.count", 0x3d0, 0x8}};
    for (const auto& f : fields) count_words(f.name, a + f.offset, b + f.offset, f.size, summary, first, bad);
    const auto& iv = engine_view.inverseView.m;
    const float eye = std::sqrt(iv[0][3] * iv[0][3] + iv[1][3] * iv[1][3] + iv[2][3] * iv[2][3]);
    count_planes("F.sides", a + 0x68, b + 0x68, 4, 0x10, 0xc, 0.0f, summary, first, bad);
    count_planes("F.world", a + 0x250, b + 0x250, 6, 0x10, 0xc, eye, summary, first, bad);
    count_planes("volume.planes", a + 0x310, b + 0x310, 6, 0x20, 0x10, eye, summary, first, bad);
    summary += "; c3:";
    for (const C3Range& m : kViewCameraMembers) {
        if (engine_c3.size() < m.offset + m.size || hr_c3.size() < m.offset + m.size) continue;
        const uint8_t *h = hr_c3.data() + m.offset, *e = engine_c3.data() + m.offset;
        if (m.offset != kViewCameraMembers[3].offset) {
            count_words(m.name, h, e, m.size, summary, first, bad);
            continue;
        }
        count_words("m22", h, e, 0x1a0, summary, first, bad);   // (m22: its side planes +0x1a0 as planes)
        count_planes("m22.sides", h + 0x1a0, e + 0x1a0, 4, 0x10, 0xc, 0.0f, summary, first, bad);
        count_words("m22.tail", h + 0x1e0, e + 0x1e0, m.size - 0x1e0, summary, first, bad);
    }
    return bad ? first : std::string();
}

}  // namespace hr
