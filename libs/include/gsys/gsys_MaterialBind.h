#pragma once

#include "engine/engine_Boundary.h"
#include "gsys/gsys_JobRecord.h"
#include "gsys/gsys_ModelUnit.h"

// What a shape item's draw binds, on the game's objects: the material's state, the program, its blocks and textures,
// and the index stream its geometry culling leaves
namespace gsys {

/// MaterialResource::stateMode, as far as the draw looks at it (the rest is the pass's own state)
namespace MaterialStateMode {
constexpr u8 Mask = 7;
constexpr u8 Translucent = 2;
constexpr u8 Custom = 5;
}  // namespace MaterialStateMode

// ---- A program as it is drawn: its locations, by kind (a program slot's pProgramObject) -----------

struct UniformLocations {
    u32 table = 0;           // +0x00: the same for the same view, material and env locations
    u32 view = 0;            // +0x04
    u32 sceneMaterial = 0;   // +0x08
    u32 env = 0;             // +0x0c
    u32 material = 0;        // +0x10
    u32 object = 0;          // +0x14: the program slot's own block
    u32 skeleton = 0;        // +0x18
    u32 skeletonBefore = 0;  // +0x1c: the previous frame's
    u32 shape = 0;           // +0x20
    u32 shapeBefore = 0;     // +0x24
    u32 set[4] = {};         // +0x28: DrawBlockSet::pUniforms
};
struct StorageLocations {
    u32 table = 0;           // +0x00
    u32 reserved04 = 0;
    u32 set[8] = {};         // +0x08: DrawBlockSet::pStorages
    u32 pass[2] = {};        // +0x28
    u32 meshIndices = 0;     // +0x30
};
struct TextureLocations {
    static constexpr s32 Count = 30;   // a pass's textures

    u32 table = 0;                        // +0x00
    u32 mask = 0;                         // +0x04: the pass's textures it reads
    u32 locations[Count] = {};            // +0x08
    u32 materialA = 0;                    // +0x80
    u32 materialB = 0;                    // +0x84
};
static_assert(NN_OFFSETOF(TextureLocations, materialA) == 0x80);

struct DrawProgram {
    static constexpr u16 Flag_SharedUniforms = 1u << 7;
    static constexpr u16 Flag_SharedStorages = 1u << 8;

    const UniformLocations* pUniforms = nullptr;   // +0x00
    const StorageLocations* pStorages = nullptr;   // +0x08
    const TextureLocations* pTextures = nullptr;   // +0x10
    u64 reserved18 = 0;
    const NvnProgramObject* pNvnProgram = nullptr; // +0x20
    u32 stages = 0;                                // +0x28
    u32 reserved2c = 0;
    u16 flags = 0;                                 // +0x30
};
static_assert(NN_OFFSETOF(DrawProgram, flags) == 0x30);

/// The textures of the material that a program reads
struct ProgramTextures {
    struct Entry {
        u32 location = 0;   // +0x00
        u8 reserved04[0x0c] = {};
        u8 index = 0;       // +0x10: the material's sampler
        u8 reserved11[7] = {};
    };
    struct Samplers {
        u8 reserved00[0x90] = {};
        const u64* pIds = nullptr;   // +0x90: the low half a sampler's id
    };

    /// An entry's texture of the material at its location: nothing when the material has no texture or view there,
    /// or the view's id or the sampler's is none
    GUEST_REPLACE(shape_model_texture_bind) void BindMaterialTexture(agl::DrawHolder& holder, const Material& material,
                                                                     s32 entry) const;

    const Samplers* pSamplers = nullptr;   // +0x000
    Entry entries[32];                     // +0x008
    u8 count = 0;                          // +0x308
};
static_assert(sizeof(ProgramTextures::Entry) == 0x18);
static_assert(NN_OFFSETOF(ProgramTextures::Entry, index) == 0x10);
static_assert(NN_OFFSETOF(ProgramTextures, entries) == 0x008);
static_assert(NN_OFFSETOF(ProgramTextures, count) == 0x308);

/// The shape's program slot in the context's pass
s32 GetProgramSlot(const JobContext& ctx, const SetupShapeItem& item);
/// The item's material for the context's pass; false: the shape has no program there
GUEST_REPLACE(draw_material_bind) bool BindMaterial(JobContext& ctx, const SetupShapeItem& item);

/// The item's textures and blocks for a program (a program slot's pProgramObject; nothing without one), of the model's
/// first view and a view's own shape blocks: the material's two scene textures, the textures (the system's in place of
/// the material's when overridden), the material's block, the model's set of blocks, the skeleton's and the shape's
/// blocks of the copy and the copy before, then each linked shape's draw and blocks
void BindItemResources(const SetupShapeItem& item, agl::DrawHolder& holder, const DrawProgram* pProgram,
                       const ProgramTextures* pTextures, u32 view, u32 copy, bool overridden);
/// What a program reads of the item besides the pass's blocks and the material's textures, of the model's first view:
/// the material's and the model's blocks, the skeleton and the shape (program: a program slot's pProgramObject)
void BindItemBlocks(const SetupShapeItem& item, agl::DrawHolder& holder, const void* pProgramObject, u32 view);
/// The material's textures that a program slot reads
void BindItemTextures(const SetupShapeItem& item, agl::DrawHolder& holder, s32 slot);

/// The vertex states and buffers of a shape's program slot
void BindVertexInput(const ShapeResource& shape, NvnCommandBufferObject* pNvnCommands, s32 slot);
/// The shape's own block, of a view and a copy
void BindShapeBlock(NvnCommandBufferObject* pNvnCommands, const nn::g3d::ShapeObj& shape, u32 location, u32 view, s32 copy);

/// The index stream as a storage block; false when the program or the view has none
bool BindIndexStream(const ShapeOcclusionQuery& query, NvnCommandBufferObject* pNvnCommands, u32 view, s32 lod);
/// ... the draw alone, of one of the stream's LODs (the primitive restart is set)
void DrawIndexStreamLod(const ShapeOcclusionQuery& query, NvnCommandBufferObject* pNvnCommands, u32 view, s32 lod);
/// The vertex buffers that the shape's key shapes blend
void BindBlendShapeBuffers(const SetupShapeItem& item, JobContext& ctx);

/// The locations all programs with a Flag_Shared flag have
struct SharedLocations {
    u32 view = 0;
    u32 sceneMaterial = 0;
    u32 env = 0;
    u32 pass[2] = {};
};

/// The engine's shared locations
__attribute__((weak)) extern const SharedLocations s_SharedLocations;
/// The binding of a shape whose material binds no program (the engine's)
__attribute__((weak)) extern const ShapeBindingEntry s_NoBindingEntry;

}  // namespace gsys
