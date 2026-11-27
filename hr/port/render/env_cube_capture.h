// The env cube capture's control layer (W6 of docs/graphics/frame-passes.md): pass_env_cube_capture_gate 0x80288be0,
// pass_env_cube_capture 0x80288d10, pass_env_cube_capture_face 0x80288e50, pass_env_cube_face_end 0x802b7f70,
// pass_env_cube_camera 0x8025e740 and the bake lights f_80289240 0x80289240 (bake_lights_draw). Pure control: what
// they read and write in the game objects, and every call they make, in order (the calls are hooks). Each rule cites
// its instruction in env_cube_capture.cpp.
//
// The objects are wide (the manager M to +0x12b8, the entries E (0x1c0 bytes) at [M+0xef0], the probe source L =
// [E+0x160] to +0x2d80), so the port works on guest memory: GuestMemory maps a guest address to the captured bytes
// (reads and the engine's own writes, at their addresses). The image's constants it reads through the same view
// (guest addresses 0x8...): the face basis table 0x84ea18c0 (9 floats a face, 0x24 bytes), the format table 0x83f47b44
// (21-byte rows, byte +0xa), the table 0x84c20238 (8 bytes per E+0x168 kind), the globals named below.
//
// Order (C, the listings):
//  gate (S, holder, V): h[V+0x54dc] bit 2, [S+0x1f0] != 0, b[[S+8]+0x540] == 1; O = [V+0x5f0]: Q = [O+0x1f0] + 8 when
//    h[O+0x8a] & 0x21 and & 2 and [O+0x1f0] != 0, else [O+0x78] or [g_84cb5840] when that is 0; a3 = [[Q]](Q,
//    [g_84c9e7e8]) (the static guard g_84c9e7f0 taken as done, as view/frustum.h does); capture([S+0x1f0], holder,
//    b[V+8], a3).
//  capture (M, holder, w2, a3): a3 != 0: M+0xca0 = w[a3+0x4c], M+0xc98 = q[a3+0x44]; M+0xc88 = b[M+0xb] == 1 ? 3 : 0;
//    h[M+8] bit 2 and the count w[M+0xee8] (sxtw) != 0: per entry E with [E+0x160] != 0: faces f = sb[E+0x1b8] ..
//    min(sb[E+0x1b9], 6) - 1 (signed bytes; none when b8 >= 6 or b9 <= b8) as face(M, holder, E, i, f), i the
//    running count over all entries; then sb[E+0x1b9] > 6 and b[E+0x1a0] bit 0 clear: pass_cubemap_filter_caller(E);
//    b[E+0x1a0] == 1 and w[E+0x19c] < 1 (signed): env_cube_entry_release(E, 0); E+0x1b8 = b[E+0x1b9].
//  face (M, holder, E, i, f): cluster dispatch of [M+0x12b0] + 0x600 (i < w[M+0x12a8] ? i : 0); the listener
//    record {M, T+0x3b8, M+0x258, E, &flags (3), f, i, phase} (T = [[E+0x150]+0x10]); camera(E, holder, 0); the
//    viewport from T's size by [[g_84cb4c38]]; pass_clear_helper(T+0x3b8, w3 = 2 | h[M+8] bit 1, M+0x1c, vp, depth
//    w[M+0xcb8] bit 17 ? 0 : 1.0); the listener [M+0x1140] phase 0; flags bit 0: pass_key_draw(M+0x258, the view
//    setup [M+0x250] + 0xc0 (2i < w[M+0x248] ? 2i : 0), key M+0x48); phase 1; the face camera C = [M+0x270] + 0x480 i:
//    its 3x4 view (C+0) and an explicit projection of its 4x4 (C+0x1a8) (view/projection.h), the bake lights with
//    the ratio |row 1| / |row 0| of that projection's matrix; flags bit 1: pass_key_draw (setup 2i + 1 when
//    2i | 1 < w[M+0x248], else 0; key M+0x148); phase 2; face_end(E, holder).
//  face_end (E, holder): [[E+0x1a8]+0x460] != 0: its call {T+0x3b8, w[E+0x18c]}; f_802b80d0(T, holder, 1); b[T+0x7a8]
//    bit 3: Barrier(0x12 | 0x100 when w[[[g_84ca2d60]]+0x9cc] bit 1) when [T+0x108] != 0, dta_free [T+0x1f8] and
//    [T+0x2c0] when set, T+0x1f8 / +0x2c0 / +0x2c8 / +0x2d8 / +0x2e0 = 0, b[T+0x7a8] &= 0x87; then [L+0x180] | [L+0x188]
//    == 0: b[E+0x1a0] = 1; else w[E+0x18c] += 1 and when >= 6 (unsigned) with b[E+0x198] bit 0:
//    pass_cubemap_filter_caller(E).
//  camera (E, holder, a2): w[E+0x18c] == 0: the first face's set-up (below); w[E+0x190] != w[E+0x18c]: E's
//    perspective projection at E+0 (fovy pi / 2, aspect 1, near / far E+0x184 / +0x188, h[E+8] = 0x101, the depth
//    swap bit 17 of w[[E+0x1a8]+0x470], mode 2, rotation [[g_84cb4c38]], device scale / offset [g_84cb4c40] /
//    [g_84cb4c48]) and its view (E+0xf8: the face's basis rows from 0x84ea18c0 + 0x24 w[E+0x18c], the translation
//    -(row . eye E+0x178) fused), the camera's [[E+0xc0]+0x20](E+0xc0, E+0xc8), E+0x190 = E+0x18c;
//    pass_cubemap_depth_alloc(T, w[P+0x470] bit 0, 1) (P = [E+0x1a8]); [E+0x170] == 0 and b[P+0x472] bit 0:
//    f_8353e930(T, w[L+0x130], w[E+0x18c], a2), else pass_env_cubemap_face(T, w[E+0x18c], a2); E's viewport E+0x128
//    from T's size by its mode w[E+0x140]; draw_viewport_scissor(E+0x128, T+0x3b8).
//    The first face: with the format row's byte bit 0 clear, b[P+0x473] bit 6 and w[L+0x2998] == 0 the vcall
//    [[E+0x150]]+0x28 on the texture [L+0x10], else f_8353fd20(E+0x170, the kind test, a descriptor) and the vcall on
//    [E+0x170]; then when w[L+0x29c0] == w[L+0x29c8] and b[L+0x2d78] bit 1: f_8353c990 (the row's byte == 1) or
//    f_8353ed30.
//  bake lights (L, holder, projection m, view, ratio, cache): f_802a2bf0's state with +4 |= 1, +0 = 1, the depth func
//    7 when m's depth term (m[2][3] when m[3][2] < -0.5, else m[2][2]) > 0, else 4, cull 0; per slot k < 8 of
//    L+0x2af0 + 0x50 k with byte 1 and a light [+0x10]: the blend by the slot's mode q[+0x48] (0: 2, 1: 6, else
//    kept) when w[+0x48] differs from the cache; the program [[[[[g_84caa4a8]]+0x10]+0x3b0]+8] + 0x10 / + 0x20 (the
//    slot's +0x20 set) bound with its blocks when it changes; the light's position [[+0x10]+8] times -f[+0x40] (fnmul), 1.0;
//    the slot's scalars; the sphere PS+0x1f0.
#pragma once

#include <cstddef>
#include <cstdint>
#include <cstring>

namespace hr::port::render {

/// Guest memory: the host bytes at a guest address (n bytes readable / writable there), or nullptr
struct GuestMemory {
    virtual uint8_t* at(uint64_t address, size_t n) = 0;

protected:
    ~GuestMemory() = default;
};

/// The listener record the face passes ([M+0x1140]'s call, x2)
struct EnvCubeListenerInfo {
    uint64_t manager, target, key_object, entry;   // M, T+0x3b8, M+0x258, E
    uint32_t flags;                                 // [&flags] before the call
    uint32_t face, index, phase;
};

/// The view setup pass_key_draw gets (sp, 0xdc bytes; the gaps never written): the copy of the setup's 0x88 bytes,
/// the viewport vtable [g_84ca9cf0]+0x10, the setup's +0x90..+0xbf words, the key, -1 << 32, 0, 0
struct EnvCubeKeyArgs {
    uint8_t setup[0x88];
    uint64_t viewport_vtable;
    uint8_t s90[0x10];
    uint64_t a0;
    uint32_t a8;
    uint8_t b0[0x10];
    uint64_t key;
    uint64_t c8;
    uint64_t d0;
    uint32_t d8;
};

/// A viewport object as the engine fills it (vtable, x0, y0, x1, y1, mode, depth near, far)
struct EnvCubeViewport {
    uint64_t vtable = 0;
    uint32_t x0 = 0, y0 = 0, x1 = 0, y1 = 0;   // float bits
    int32_t mode = 0;
    uint32_t depth_near = 0, depth_far = 0;
};

/// f_802a2bf0's state edits (the state then goes to draw_state_blend whole)
struct EnvCubeDrawState {
    uint16_t h00 = 0;
    uint32_t w04_or = 0;
    uint8_t b64 = 0, b65 = 0;
    bool blend = false;            // the slot's blend edits: h[+0x28] = 0x505, b[+0x2a] = b[+0x2b] = blend_value
    uint8_t blend_value = 0;
};

struct EnvCubeHooks {
    // gate / capture
    virtual uint64_t gate_query(uint64_t fn, uint64_t object, uint64_t arg) = 0;    // [[Q]](Q, [g_84c9e7e8])
    virtual void cubemap_filter(uint64_t entry) = 0;                                 // pass_cubemap_filter_caller
    virtual void entry_release(uint64_t entry) = 0;                                  // env_cube_entry_release(E, 0)
    // face
    virtual void cluster_dispatch(uint64_t cluster) = 0;                             // view_frustum_cluster_dispatch
    virtual void clear(uint64_t target, uint32_t w3, uint64_t x4, const EnvCubeViewport& vp, uint32_t depth) = 0;   // pass_clear_helper (w2 0, w5 0, w7 1)
    virtual uint32_t listener(uint64_t object, uint64_t fn, const EnvCubeListenerInfo& info) = 0;   // returns flags after
    virtual void key_draw(uint64_t object, const EnvCubeKeyArgs& args) = 0;          // pass_key_draw
    // face end
    virtual void end_listener(uint64_t object, uint64_t fn, uint64_t target, uint32_t face) = 0;   // [[P+0x460]]
    virtual void end_target(uint64_t t) = 0;                                         // f_802b80d0(T, holder, 1)
    virtual void barrier(uint32_t bits) = 0;
    virtual void dta_free(uint64_t dta, uint64_t block) = 0;
    // camera
    virtual void target_vcall(uint64_t object, uint64_t fn, uint64_t arg) = 0;       // [[E+0x150]]+0x28
    virtual void depth_target(uint64_t slot, uint32_t kind, const uint8_t desc[0x3c]) = 0;   // f_8353fd20(E+0x170, ...)
    virtual void cube_clear_array(uint64_t object, uint64_t texture, uint32_t levels, uint32_t first) = 0;   // f_8353c990(x0, tex, 6, w4, w5, 0, 0, 0)
    virtual void cube_clear(uint64_t texture, uint32_t layer) = 0;                   // f_8353ed30(tex, w2, {0, 0, 0, 1.0})
    virtual void camera_update(uint64_t camera, uint64_t fn) = 0;                    // [[E+0xc0]+0x20](E+0xc0, E+0xc8)
    virtual void depth_alloc(uint64_t t, uint32_t w2) = 0;                           // pass_cubemap_depth_alloc(T, w2, 1)
    virtual void cube_face_array(uint64_t t, uint32_t w2, uint32_t face, uint32_t a2) = 0;   // f_8353e930
    virtual void cube_face(uint64_t t, uint32_t face, uint32_t a2) = 0;              // pass_env_cubemap_face
    virtual void viewport_scissor(uint64_t viewport, uint64_t target) = 0;           // draw_viewport_scissor
    // bake lights
    virtual void draw_state(const EnvCubeDrawState& s) = 0;                          // f_802a2bf0, the edits, draw_state_blend
    virtual void program_bind(uint64_t program) = 0;
    virtual void bind_matrix44(uint64_t program, const float m[4][4]) = 0;           // f_831e2d10(P, holder, 0, m)
    virtual void bind_matrix34(uint64_t program, const float m[3][4]) = 0;           // f_834c3b40(P, holder, 1, view)
    virtual void bind_float(uint64_t program, uint32_t slot, uint32_t value) = 0;    // f_831e2b50(s0, P, holder, slot)
    virtual void vertex_array(uint64_t array) = 0;                                   // f_809f1180, agl_vertex_array_buffers_bind
    virtual void bind_vec4(uint64_t program, const uint32_t v[4]) = 0;               // shader_uniform_block_bind(P, holder, 2, v)
    virtual void bind_block(uint64_t program, uint64_t block) = 0;                   // f_831f4600(P, holder, 5, block)
    virtual void bind_flag(uint64_t program, uint32_t flag) = 0;                     // f_83540a00(P, holder, 7, flag)
    virtual void program_lock(uint64_t program) = 0;                                 // f_80654cc0(P+0x14, P)
    virtual void texture_bind(uint64_t desc, uint32_t slot) = 0;                     // f_834c1070(D+0xec, D), f_80298a70(holder, w, D+0x68, D+0xf2)
    virtual void program_flush(uint64_t program) = 0;                                // f_809f1170(P, holder)
    virtual void mesh_draw(uint64_t mesh, uint32_t count) = 0;                       // agl_index_mesh_draw(PS+0x1f0, holder, count, 1)

protected:
    ~EnvCubeHooks() = default;
};

/// pass_env_cube_capture_gate 0x80288be0 (S, holder, V)
void env_cube_capture_gate(GuestMemory& m, uint64_t s, uint64_t view, EnvCubeHooks& h);
/// pass_env_cube_capture 0x80288d10 (M, holder, w2, a3)
void env_cube_capture(GuestMemory& m, uint64_t manager, uint64_t a3, EnvCubeHooks& h);
/// pass_env_cube_capture_face 0x80288e50 (M, holder, E, i, f)
void env_cube_capture_face(GuestMemory& m, uint64_t manager, uint64_t entry, uint32_t index, uint32_t face, EnvCubeHooks& h);
/// pass_env_cube_face_end 0x802b7f70 (E, holder)
void env_cube_face_end(GuestMemory& m, uint64_t entry, EnvCubeHooks& h);
/// pass_env_cube_camera 0x8025e740 (E, holder, a2)
void env_cube_camera(GuestMemory& m, uint64_t entry, uint32_t a2, EnvCubeHooks& h);
/// f_80289240 0x80289240 (ratio, L, holder, m, view, cache): m / view the guest addresses of the 4x4 and the 3x4
void bake_lights_draw(GuestMemory& m, float ratio, uint64_t source, const float proj[4][4], const float view[3][4], int32_t& cache,
                      EnvCubeHooks& h);

}  // namespace hr::port::render
