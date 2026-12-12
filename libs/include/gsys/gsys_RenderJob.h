#pragma once

#include "engine/engine_Boundary.h"
#include "agl/agl_DrawContext.h"
#include "agl/agl_DrawHolder.h"
#include "agl/agl_LayerList.h"
#include "gsys/gsys_DrawList.h"
#include "gsys/gsys_JobRecord.h"
#include "gsys/gsys_ModelUnit.h"
#include "gsys/gsys_RenderPassKey.h"
#include "gsys/gsys_RenderQueue.h"
#include "nn/types.h"

// The recording of a render queue's records, on the game's objects: a job's command list (RecordRenderJob) or a pass
// drawn at once (RecordPassInline)
namespace gsys {

struct PassInlineArg;

/// A job's records of the queue
struct RenderJobRange {
    static constexpr s32 ToEnd = -1;

    s32 start = 0;
    s32 count = 0;
};
static_assert(sizeof(RenderJobRange) == 0x8);

/// A whole LOD's draw of a shape, recorded ahead (0x270 bytes)
struct ShapeLodCommands {
    static constexpr u8 Flag_Valid = 1u << 0;

    u8 reserved00[0x50] = {};
    u64 handle = 0;            // +0x50
    u8 flags = 0;              // +0x58
    u8 reserved59[0x268 - 0x59] = {};
    s32 triangleCount = 0;     // +0x268
    u32 reserved26c = 0;
};
static_assert(NN_OFFSETOF(ShapeLodCommands, triangleCount) == 0x268);
static_assert(sizeof(ShapeLodCommands) == 0x270);

/// What a key's shape delegate is called with
struct PassShapeDraw {
    enum class Phase : u32 { Begin, BeforeItem, AfterItem, End };

    JobContext* pContext = nullptr;          // +0x00
    const SetupShapeItem* pItem = nullptr;   // +0x08: null at the begin and the end
    u32 lod = 0;                             // +0x10
    Phase phase = Phase::Begin;              // +0x14
    s32 count = 0;                           // +0x18
    s32 index = 0;                           // +0x1c: the record; -1 at the begin, the count at the end
};
static_assert(sizeof(PassShapeDraw) == 0x20);

/// Records a job's part of a pass key's records into a command list of the recorder; the list joins the queue's lists of
/// the key
void RecordRenderJob(RenderQueue& queue, agl::DrawHolder& holder, agl::lyr::ListRecorder& recorder, const RenderPassKey& key,
                     JobPass& pass, const RenderJobRange& range, PassInlineArg* pInlineArg);

/// Draws a pass key's records into the holder's command buffer
GUEST_REPLACE(pass_draw_inline) void RecordPassInline(RenderQueue& queue, agl::DrawHolder& holder, const RenderPassKey& key, JobPass& pass,
                      const RenderJobRange& range, u32 flags, u32* pOutTriangles, PassInlineArg* pInlineArg);

/// A shape item's draw of a record (its default): the material, then the draw its path flags choose
void DrawShapeItem(const SetupShapeItem& item, JobContext& ctx, u32 lod, u32 drawFlags);

/// The draws of the other kinds of item: one whose delegate draws it, one whose model draws it, and an instanced model's
void DrawDelegateItem(const SetupShapeItem& item, JobContext& ctx, u32 lod, u32 drawFlags);
void DrawOwnerItem(const SetupShapeItem& item, JobContext& ctx);
void DrawInstancedItem(const SetupShapeItem& item, JobContext& ctx, u32 lod, u32 drawFlags);

/// A whole LOD of a shape into the job's command buffer: the LOD mesh's submeshes in one draw of the instances, or
/// the shape's mesh tasks (in groups of 32 or one each); nothing for another kind
GUEST_REPLACE(draw_shape_lod) void DrawShapeLod(const ShapeResource& shape, agl::DrawHolder& job, s32 lod, s32 instances);
/// The context's blend, colour, depth, stencil and polygon state
void WriteDrawState(const JobContext& ctx);
/// The polygon state of a group's bits (true: it changed)
bool SetGroupBits(JobContext& ctx, u32 bits);

/// A state group's and a state class's state
void BindStateGroup(JobContext& ctx);
void BindStateClass(JobContext& ctx, u8 stateClass);

}  // namespace gsys
