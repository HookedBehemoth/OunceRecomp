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

// A program's lock word (+0x14), which its update holds while it resolves the program's locations
struct ShaderProgramState {
    u32 lock = 0;

    // The engine's (f_80654cc0): brings the state up to date for the program
    void Update(const ShaderProgram& program);
};

// A program's location word entry (16 bytes; the word first)
struct ShaderLocationEntry {
    u32 location = 0;
    u32 unk04[3] = {};
};

// A program's variations: the default and the others
struct ShaderProgramVariations {
    u8 unk00[0x10] = {};
    const ShaderProgram* pDefault = nullptr;    // +0x10
    u32 count = 0;                              // +0x18
    u32 unk1c = 0;
    const ShaderProgram* pPrograms = nullptr;   // +0x20: count programs
};
static_assert(NN_OFFSETOF(ShaderProgramVariations, pDefault) == 0x10);
static_assert(NN_OFFSETOF(ShaderProgramVariations, count) == 0x18);
static_assert(NN_OFFSETOF(ShaderProgramVariations, pPrograms) == 0x20);

struct ShaderProgram {
    u8 unk00[8] = {};
    const ShaderProgramVariations* pVariations = nullptr;   // +0x08
    u32 unk10 = 0;
    ShaderProgramState state{};                   // +0x14
    u8 unk18[0x50 - 0x18] = {};
    const u32* pUniformBlockLocation = nullptr;   // +0x50
    u32 locationCount = 0;                        // +0x58
    u32 unk5c = 0;
    const ShaderLocationEntry* pLocations = nullptr;   // +0x60: the storage blocks' locations, by slot
    u8 unk68[8] = {};
    const s32* pTextureLocation = nullptr;    // +0x70 (-1: no texture)
    u8 unk78[0x170 - 0x78] = {};

    u32 GetUniformBlockLocation() const { return *pUniformBlockLocation; }
    // The location of storage slot index (slot 0's past the program's count)
    u32 GetStorageBlockLocation(u32 index) const { return pLocations[locationCount > index ? index : 0u].location; }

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
static_assert(NN_OFFSETOF(ShaderProgram, pVariations) == 0x08);
static_assert(NN_OFFSETOF(ShaderProgram, state) == 0x14);
static_assert(NN_OFFSETOF(ShaderProgram, pUniformBlockLocation) == 0x50);
static_assert(NN_OFFSETOF(ShaderProgram, locationCount) == 0x58);
static_assert(NN_OFFSETOF(ShaderProgram, pLocations) == 0x60);
static_assert(sizeof(ShaderProgram) == 0x170);

// The agl shader manager's system programs, by index
namespace SystemShaderProgram {
constexpr s32 kOcclusionDepth = 242;
constexpr s32 kViewFrustumCluster = 249;
}  // namespace SystemShaderProgram

// The engine's (not ported): the agl shader manager's system program (its table's entry; the program's variations
// hold the program itself)
const ShaderProgram* GetSystemShaderProgram(s32 index);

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
