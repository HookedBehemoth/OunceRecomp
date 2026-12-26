#pragma once

#include "agl/agl_DrawContext.h"
#include "agl/agl_GPUMemBlock.h"
#include "sead/sead_Buffer.h"

namespace gsys {

struct ShapeOcclusionQuery;

/// GeometryCullingMgr::flags
enum class GeometryCullingFlag : u8 {
    None = 0,
    HasMemory = 1u << 0,    // (its constructor sets it)
    Enabled = 1u << 1,      // the frame's: a render setting has the culling on (job_list_reset)
    On = HasMemory | Enabled,
    AllocAgain = 1u << 4,   // a shape's part is made anew when the view has one of this frame
};
NN_UTIL_ENUM_FLAGS(GeometryCullingFlag)

/// gsys::GeometryCullingMgr (the pipeline's +0x3b78): a program writes the indices that are left of each shape listed for a
/// view into the shape's part of one block; the shape is then drawn from them (ShapeOcclusionQuery)
struct GeometryCullingMgr {
    /// A view's shapes: the GPU addresses of their parts, as the program reads them
    struct View {
        agl::UniformBlock addresses;
        u8 reserved88[8];
        s32 count;                 // +0x90
        u32 reserved94;
    };

    /// The part of a listed shape for its LOD, and its address in the view's; none for a shape that is not listed.
    /// Without a block of its own the part comes from agl's DynamicBlockAllocator
    void AllocPart(ShapeOcclusionQuery& query, u32 view, s32 lod, bool isListed);

    u8 reserved000[0x18];
    sead::Buffer<View> views;                 // +0x018
    agl::ShaderStorageBlock block;            // +0x028: over the memory
    agl::GPUMemBlockBase memory;              // +0x0b8
    u32 cursor;                               // +0x0f8: where the next part begins
    u8 reserved0fc[8];
    s32 viewCapacity;                         // +0x104: the shapes of a view
    u32 frame;                                // +0x108
    GeometryCullingFlag flags;                // +0x10c

private:
    u32 TakePart(u32 size);
};
static_assert(sizeof(GeometryCullingMgr::View) == 0x98);
static_assert(NN_OFFSETOF(GeometryCullingMgr::View, count) == 0x90);
static_assert(NN_OFFSETOF(GeometryCullingMgr, block) == 0x28);
static_assert(NN_OFFSETOF(GeometryCullingMgr, memory) == 0xb8);
static_assert(NN_OFFSETOF(GeometryCullingMgr, viewCapacity) == 0x104);
static_assert(NN_OFFSETOF(GeometryCullingMgr, flags) == 0x10c);
static_assert(sizeof(GeometryCullingMgr) == 0x110);

}  // namespace gsys
