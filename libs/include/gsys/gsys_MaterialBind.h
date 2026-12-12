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

/// What a program reads of the item besides the pass's blocks and the material's textures, of the model's first view:
/// the material's and the model's blocks, the skeleton and the shape (program: a program slot's pProgramObject)
void BindItemBlocks(const SetupShapeItem& item, agl::DrawHolder& holder, const void* pProgramObject, u32 view);
/// The material's textures that a program slot reads
void BindItemTextures(const SetupShapeItem& item, agl::DrawHolder& holder, s32 slot);

/// The vertex states and buffers of a shape's program slot
void BindVertexInput(const ShapeResource& shape, void* pNvnCommands, s32 slot);
/// The shape's own block, of a view and a copy
void BindShapeBlock(void* pNvnCommands, const nn::g3d::ShapeObj& shape, u32 location, u32 view, s32 copy);

/// The index stream as a storage block; false when the program or the view has none
bool BindIndexStream(const ShapeOcclusionQuery& query, void* pNvnCommands, u32 view, s32 lod);
/// ... the draw alone, of one of the stream's LODs (the primitive restart is set)
void DrawIndexStreamLod(const ShapeOcclusionQuery& query, void* pNvnCommands, u32 view, s32 lod);
/// The vertex buffers that the shape's key shapes blend
void BindBlendShapeBuffers(const SetupShapeItem& item, JobContext& ctx);

}  // namespace gsys
