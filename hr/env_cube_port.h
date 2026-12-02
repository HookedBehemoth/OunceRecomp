// The env cube capture (W6 in hr/renderer.cpp's frame) on libs (gsys_EnvCubeCapture.h): the gate, the
// capture, its faces, the face camera and the face end run on the memory the capture hands over (GuestTag::kEnvCube,
// games/oot/patches/model_mirror.c mirror_env_cube_gate). The port is pure control: its hooks are recorded here as ops in
// the engine's call order, and the renderer draws them (Renderer::set_env_cube_port).
//
// What the hooks take from the engine: the gate's query result (kind 1 record) and the flags after each listener call
// (kind 2 records: the listener [M+0x1140] is a delegate list, f_800761f0; scene_listener_draw 0x80279e10 is one member
// and clears the flags at phase 0 when w[[E+0x160]+0x12c] == 2 (0x8027a27c), the other members are not traced).
#pragma once

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "agl/agl_ViewFrustumCluster.h"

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
        kCluster,       // view_frustum_cluster_dispatch of the face's cluster (a: the cluster index, hr's EnvCubeClusters; entry: the engine's object)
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

struct EnvCubeClusters;

/// Runs pass_env_cube_capture_gate on the frame's kEnvCube records (the last kind 0 and the kind 1 / 2 records after it);
/// the manager's clusters are hr's (clusters: env_cube_frame_run's of the same present; null or empty: closed ones, so
/// the faces dispatch none). The faces' view_frustum_cluster_dispatch calls that pass its gates become kCluster ops
EnvCubeRun env_cube_port_run(const GuestObjects* go, const std::shared_ptr<EnvCubeClusters>& clusters = nullptr);

/// One face camera of hr's agl::env::CubeManager::SetupFrame (N11): camera k's view as SetupFrame gives it to
/// view_camera_set, for the entry (its guest address) and face the camera loop was at; near / far the entry's unit's
/// (the faces' projection)
struct EnvCubeFaceCamera {
    uint64_t entry = 0;
    uint32_t face = 0, index = 0;
    float view[12] = {};   // (row-major 3x4: the face table's rows, then -(row . eye))
    float near_ = 0, far_ = 0;
    /// Where the camera stands (the view matrix undone)
    void eye(float (&out)[3]) const {
        for (int k = 0; k < 3; k++) out[k] = -(view[k] * view[3] + view[4 + k] * view[7] + view[8 + k] * view[11]);
    }
    // (gsys_context m21: ubo_view_pool_write 0x80354ac0 copies the view's cluster [view+0x2d8]'s header +0x390 into the
    // view block's member +0x100 (0x80354ff4..0x803552d4) when the view has one, over ubo_model_scene_view_write's
    // 1x1x1 default. It runs in env_cube_frame_setup, before job_phase_per_list's ubo_view_small_block_write builds this
    // frame's header, so the face draws with the header its cluster held from the previous build. cluster: hr's object
    // (EnvCubeClusters index; -1: the view has none, or not one of hr's); m21: header holds that header (else the default
    // stays: hr does not know the cluster's previous header))
    int32_t cluster = -1;
    bool m21 = false;
    agl::ViewFrustumClusterHeader header{};
};

/// N11: what one of the cube manager's clusters (one a face camera) takes from the engine: its game-logic state at the
/// capture's gate (tag 84 kind 0: after env_cube_frame_setup, the light gather and ubo_view_small_block_write), and what
/// hr computed from it and hr's frame frustum
struct EnvCubeClusterInputs {
    uint64_t guest = 0;                        // the engine's object (M+0x12b0's element)
    std::vector<uint8_t> engine;               // its bytes at the gate (0x600): the setup fields, the gather's depth range, the check values
    std::vector<uint8_t> clusterDataObject, boundingObject;   // [C+0x420] / [C+0x428] (0x90 each; empty: not handed over)
    uint64_t clusterDataGuest = 0, boundingGuest = 0, occlusionGuest = 0;   // [C+0x420], [C+0x428], [C+0x5e8]
    uint32_t types = 0;                        // w[C+0x5d8] (at most 16)
    uint32_t counters[16] = {};                // the gather's light counters [C+0x5e0]
    std::vector<uint8_t> indexList;            // the gather's index list (the +0x4b8 block's current copy, CPU [C+0x4d0])
    bool entryHeader = false;                  // the object's header is the one it held at SetupFrame's entry (the
                                               // previous present's end: hr's build, else the engine's at that gate)
    bool framed = false;                       // hr's SetupFrame began a frame on it (its frustum hr's)
    bool built = false;                        // framed with the gate's inputs: header and UBO are hr's
    agl::ViewFrustumClusterUbo ubo{};          // hr's UBO (libs agl::WriteViewFrustumClusterUbo)
};

/// N11: the cube manager's clusters as hr's objects: objects is the array SetupFrame and the capture take as the manager's
/// pClusters (one a face camera, contiguous as the engine's); each has hr's storage blocks (clusterData, boundingData: the
/// renderer gives them hr's addresses) when the engine's has them. The objects' setup fields are the engine's (the gate's
/// record), their frame frustum hr's (SetupFrame's agl::BeginViewFrustumClusterFrame, hr's definition), their header hr's
struct EnvCubeClusters {
    std::vector<agl::ViewFrustumCluster> objects;
    std::vector<agl::ShaderStorageBlock> clusterData, boundingData;
    std::vector<EnvCubeClusterInputs> inputs;
    std::string why;                           // why they are closed (no inputs from the gate's record), else empty
};

struct EnvCubeFrameRun {
    bool ran = false;          // SetupFrame ran on a complete hand-over (else why)
    std::string why;
    long long present = -1;    // the hand-over's present
    std::vector<EnvCubeFaceCamera> cameras;
    std::string log;           // the declared engine calls in order, one line
    std::string check;         // the check against the gate's record, one line (or why not checked)
    bool checked = false;      // the gate's record of the same present was there
    uint32_t differ = 0;       // checked: the compared items that differ (0: every one equal)
    uint32_t differ_other = 0; // of those, the items with words that differ past float rounding (4 ulps), NaN payloads and zeros' signs
    std::shared_ptr<EnvCubeClusters> clusters;   // hr's clusters (null: SetupFrame did not run)
};

/// N11: runs libs agl::env::CubeManager::SetupFrame on env_cube_frame_setup's entry state (engine block
/// EB_ENV_CUBE_FRAME_IN, hrhost/engine_blocks.h; model_mirror.c mirror_env_cube_frame) sent with present, and checks
/// its outputs (faceCount / cameraCount and the camera list, the entries, the face records, the face cameras, the view
/// blocks' screen members) through hr::port_check against the env cube gate's record (kEnvCube kind 0) in go, when that
/// is of the same present. The manager's clusters are hr's (EnvCubeFrameRun::clusters): their setup fields and the light
/// gather's results from that record, their frames begun by SetupFrame, their headers and UBOs libs'; checked against the
/// engine's objects there (the frame frustum, the flags, the header and the slice count)
EnvCubeFrameRun env_cube_frame_run(const uint8_t* block, size_t size, long long present, const GuestObjects* go);

}  // namespace hr
