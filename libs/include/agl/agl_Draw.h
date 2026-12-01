#pragma once

#include "nn/types.h"

// agl's draw objects as the engine's code uses them: a draw state, a shader program and its uniforms, a vertex array
// and an index mesh. Their methods are the engine's (not ported); the callers record or replay them.
namespace agl {

struct JobHolder;

// A draw state (blend, depth, cull), built by its constructor and applied whole
struct DrawState {
    u16 unk00 = 0;                // +0x00
    u16 unk02 = 0;
    u32 flags = 0;                // +0x04
    u8 unk08[0x28 - 0x08] = {};
    u16 unk28 = 0;                // +0x28 (0x505 with a blend set)
    u8 unk2a = 0;                 // +0x2a (the blend)
    u8 unk2b = 0;                 // +0x2b (the blend)
    u8 unk2c[0x64 - 0x2c] = {};
    u8 depthFunc = 0;             // +0x64
    u8 cullMode = 0;              // +0x65
    u8 unk66[0x74 - 0x66] = {};

    // The engine's (f_802a2bf0)
    DrawState();
    // The engine's (draw_state_blend)
    void Apply(JobHolder& holder) const;
};
static_assert(NN_OFFSETOF(DrawState, flags) == 0x04);
static_assert(NN_OFFSETOF(DrawState, unk28) == 0x28);
static_assert(NN_OFFSETOF(DrawState, depthFunc) == 0x64);
static_assert(sizeof(DrawState) == 0x74);

struct ShaderProgram;

// A program's per-draw state (+0x14)
struct ShaderProgramState {
    u8 unk00[0x5c] = {};

    // The engine's (f_80654cc0): brings the state up to date for the program
    void Update(const ShaderProgram& program);
};

struct ShaderProgram {
    u8 unk00[0x14] = {};
    ShaderProgramState state{};               // +0x14
    const s32* pTextureLocation = nullptr;    // +0x70 (-1: no texture)

    // The engine's (not ported)
    void Activate(JobHolder& holder) const;                                          // shader_program_bind
    void SetUniformMatrix44(JobHolder& holder, s32 location, const f32 (*m)[4]) const;   // f_831e2d10
    void SetUniformMatrix34(JobHolder& holder, s32 location, const f32 (*m)[4]) const;   // f_834c3b40
    void SetUniformFloat(JobHolder& holder, s32 location, f32 value) const;          // f_831e2b50
    void SetUniformVec4(JobHolder& holder, s32 location, const f32 v[4]) const;      // shader_uniform_block_bind
    void SetUniformBlock(JobHolder& holder, s32 location, const f32 v[4]) const;     // f_831f4600
    void SetUniformBool(JobHolder& holder, s32 location, bool value) const;          // f_83540a00
    void Flush(JobHolder& holder) const;                                             // f_809f1170
};
static_assert(NN_OFFSETOF(ShaderProgram, state) == 0x14);
static_assert(NN_OFFSETOF(ShaderProgram, pTextureLocation) == 0x70);

// The engine's (f_80298a70): binds a texture's descriptor at a program location for the stages in the mask
void BindTexture(JobHolder& holder, s32 location, const void* pDescriptor, const u8* pStageMask);

struct VertexArray {
    // The engine's (not ported)
    void Validate();                          // f_809f1180
    void Bind(JobHolder& holder) const;       // agl_vertex_array_buffers_bind
};

struct IndexMesh {
    u8 unk00[0xc] = {};
    u32 indexCount = 0;                       // +0x0c

    // The engine's (agl_index_mesh_draw)
    void Draw(JobHolder& holder, u32 indexCount, u32 instanceCount) const;
};
static_assert(NN_OFFSETOF(IndexMesh, indexCount) == 0x0c);

// The primitive shapes' meshes and vertex arrays (the engine's singletons)
struct PrimitiveShapeMeshes {
    u8 unk000[0x1f0] = {};
    IndexMesh sphere{};                       // +0x1f0
};
static_assert(NN_OFFSETOF(PrimitiveShapeMeshes, sphere) == 0x1f0);

struct PrimitiveShapeVertexArrays {
    u8 unk000[0xd28] = {};
    VertexArray sphere;                       // +0xd28
};
static_assert(NN_OFFSETOF(PrimitiveShapeVertexArrays, sphere) == 0xd28);

}  // namespace agl
