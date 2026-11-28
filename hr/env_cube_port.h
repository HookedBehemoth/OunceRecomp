// The env cube capture (W6 in hr/renderer.cpp's frame) on its port, hr/port/render/env_cube_capture.h: the gate, the
// capture, its faces, the face camera and the face end run on the memory the capture hands over (GuestTag::kEnvCube,
// games/oot/patches/model_mirror.c mirror_env_cube_gate). The port is pure control: its hooks are recorded here as ops in
// the engine's call order, and the renderer draws them (Renderer::set_env_cube_port).
//
// What the hooks take from the engine: the gate's query result (kind 1 record) and the flags after each listener call
// (kind 2 records: the listener [M+0x1140] is a delegate list, f_800761f0; scene_listener_draw 0x80279e10 is one member
// and clears the flags at phase 0 when w[[E+0x160]+0x12c] == 2 (0x8027a27c), the other members are not traced).
#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace hr {

struct GuestObjects;

struct EnvCubeOp {
    enum Kind : uint8_t {
        kCubeClear,     // f_8353ed30 / f_8353c990 (the first face's set-up): the raw cube's faces, every mip, to (0, 0, 0, 1)
        kFace,          // pass_env_cubemap_face: the face's rendering starts (face, eye, near, far: the entry's after the camera)
        kClear,         // pass_clear_helper: depth to `depth` (bits), the colour to `colour` when w3 bit 0
        kListener,      // [M+0x1140] phase a (scene_listener_draw: 0 the lists, 1 the cube sky and the vfx, 2 the bake lights)
        kKeyDraw,       // pass_key_draw, key a (0: M+0x48 after phase 0, 1: M+0x148 after the bake lights)
        kBakeDraw,      // f_80289240's agl_index_mesh_draw (a: the slot's program, its guest address in `entry`)
        kFaceEnd,       // pass_env_cube_face_end's f_802b80d0 (the rendering ends; a: [T+0x1f8] != 0, a copy hr does not make)
        kFilter,        // pass_cubemap_filter_caller (the raw cube's mips)
        kRelease,       // env_cube_entry_release
        kCluster,       // view_frustum_cluster_dispatch of the face's cluster object (`entry`: its guest address)
    };
    Kind kind{};
    uint32_t face = 0, a = 0;
    uint64_t entry = 0;
    float eye[3] = {}, near_ = 0, far_ = 0;
    float colour[4] = {};
    uint32_t depth = 0;   // (float bits)
    // (kKeyDraw: pass_key_draw on its port (render/pass_key_draw.h): the queue K+0xc0 (entry), the probe key [M+0x250] +
    // 0xc0 k it matched (key_guest; 0: none), the called jobs' orders (their range starts) in call order; inline_path:
    // no key record (pass_draw_inline: not drawn by hr))
    uint64_t key_guest = 0;
    std::vector<int32_t> job_starts;
    bool inline_path = false;
};

struct EnvCubeRun {
    bool ran = false;      // the gate ran on a complete hand-over (else why)
    std::string why;
    std::vector<EnvCubeOp> ops;
    std::string log;       // the calls in order, one line
    std::string state;     // the cube pass and queues as at the gate (logged)
    std::vector<uint64_t> missing;   // addresses the port read that the hand-over does not hold (read as zero)
    uint32_t listener_mismatch = 0;  // listener calls with no engine flags record of their phase
};

/// Runs pass_env_cube_capture_gate on the frame's kEnvCube records (the last kind 0 and the kind 1 / 2 records after it)
EnvCubeRun env_cube_port_run(const GuestObjects* go);

}  // namespace hr
