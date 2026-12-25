#pragma once

#include "engine/engine_Boundary.h"
#include "agl/agl_Draw.h"
#include "agl/agl_DrawContext.h"
#include "agl/agl_DrawHolder.h"
#include "agl/agl_OcclusionQueryReports.h"
#include "nn/types.h"
#include "nn/util/util_EnumFlags.h"
#include "nn/util/util_MathTypes.h"
#include "nn/gfx/gfx_Buffer.h"
#include "sead/sead_Buffer.h"
#include "sead/sead_PtrArray.h"
#include "vk/vk_Buffer.h"

// agl's occlusion queries: the objects drawn into the occlusion depth (the depth pass's callback), each between a
// counter reset and a samples-passed report
namespace agl {

// A view of the query set (0xa0 bytes)
struct OcclusionQueryView {
    u8 reserved00[8] = {};
    nn::util::Float3 position;    // +0x08: the camera's
    u8 reserved14[4] = {};
    UniformBlock block;           // +0x18: uniform "View"
};
static_assert(NN_OFFSETOF(OcclusionQueryView, position) == 0x08);
static_assert(NN_OFFSETOF(OcclusionQueryView, block) == 0x18);
static_assert(sizeof(OcclusionQueryView) == 0xa0);

// A query's shape in the objects block
struct OcclusionQueryUniform {
    nn::util::Float4 place{};     // +0x00: the center; w a sphere's diameter, a cylinder's height
    nn::util::Float4 size{};      // +0x10: a box's size; x a cylinder's diameter
};

// A query object (0x80 bytes, and then its shape's data). The game makes three kinds and the draw asks for the kind
class OcclusionQuery : public cull::OcclusionQueryReports {
public:
    virtual ~OcclusionQuery() = default;

    // True when the camera is inside the shape: the query draws a box over the view instead
    bool IsInside(const nn::util::Float3& camera) const;
    // The shape into its element of the objects block (cylinder f_8356b440, box f_8356aee0, sphere f_8356b1a0)
    void WriteElement(const UniformBlock& block, u32 element) const;
    // On to the reports' next row
    void AdvanceRow() {
        const u32 next = row + 1u;
        row = static_cast<u8>(rowCount != 0 ? next % rowCount : next);
    }
    // A variation of program 134
    const ShaderProgram* GetProgram() const;
    // The program, the view block and the shape's vertex array: the class's virtual function +0x38
    void Bind(DrawHolder& holder, const UniformBlock& viewBlock) const;
    // The object's element of the objects block and the shape: the class's virtual function +0x40
    void Draw(DrawHolder& holder, const UniformBlock& objectsBlock, s32 index) const;
    // The box, with program 134's third variation
    static void DrawBox(DrawHolder& holder);

    vk::Buffer reportBuffer{};  // +0x50: the reports (32 bytes a slot)

    /// What the base class's deleting destructor gives back
    static constexpr u64 AllocationSize = 0x98;
    /// The base class's destructor body: its table; the slot flags and the report memory given back where it owns
    /// them, the report buffer finalized where it is made
    GUEST_REPLACE(agl_occlusion_query_destruct) void Destruct();
    /// Its deleting destructor: the same (the memory's release inlined), and the object given back
    GUEST_REPLACE(agl_occlusion_query_delete) void DestructAndDelete();
};
static_assert(sizeof(OcclusionQuery) == 0x80);

class CylinderQuery : public OcclusionQuery {
public:
    nn::util::Float3 position;    // +0x80
    f32 radius;                   // +0x8c
    f32 height;                   // +0x90

    GUEST_REPLACE(occl_query_cylinder_bind) void Bind(DrawHolder& holder, const UniformBlock& viewBlock) const;
    GUEST_REPLACE(occl_query_cylinder_draw) void Draw(DrawHolder& holder, const UniformBlock& objectsBlock, s32 index) const;
};
static_assert(sizeof(CylinderQuery) == 0x98);

class BoxQuery : public OcclusionQuery {
public:
    nn::util::Float3 min;         // +0x80
    nn::util::Float3 max;         // +0x8c

    GUEST_REPLACE(occl_query_box_bind) void Bind(DrawHolder& holder, const UniformBlock& viewBlock) const;
    GUEST_REPLACE(occl_query_box_draw) void Draw(DrawHolder& holder, const UniformBlock& objectsBlock, s32 index) const;
};
static_assert(sizeof(BoxQuery) == 0x98);

class SphereQuery : public OcclusionQuery {
public:
    nn::util::Float3 center;      // +0x80
    f32 radius;                   // +0x8c

    GUEST_REPLACE(occl_query_sphere_bind) void Bind(DrawHolder& holder, const UniformBlock& viewBlock) const;
    GUEST_REPLACE(occl_query_sphere_draw) void Draw(DrawHolder& holder, const UniformBlock& objectsBlock, s32 index) const;
};
static_assert(sizeof(SphereQuery) == 0x90);

/// A visibility query's flags
enum class VisibilityQueryFlag : u8 {
    None = 0,
    Arrived = 1u << 0,   // the result is a report's
    Visible = 1u << 1,   // samples passed (without a result: set)
    Short = 1u << 2,     // a report is there a frame earlier
};
NN_UTIL_ENUM_FLAGS(VisibilityQueryFlag)

/// A visibility query of game logic: a query and its last three reports, each on its way for some frames
struct VisibilityQuery {
    using Flag = VisibilityQueryFlag;
    static constexpr u64 NoResult = ~0ull;
    enum class SlotState : u8 { Free, Posted, Waiting, Ready };

    u64 reserved00 = 0;
    const OcclusionQuery* pQuery = nullptr;       // +0x08
    u64 reserved10 = 0;
    u64 sampleCount = NoResult;                   // +0x18
    Flag flags = Flag::None;                      // +0x20
    u8 viewIndex = 0;                             // +0x21
    SlotState slots[3] = {};                      // +0x22

    /// occl_query_result_read: a frame on; the result of the first slot whose report is ready
    GUEST_REPLACE(occl_query_result_read) void ReadResult();

private:
    u64 ReadReport(u32 slot) const;
};
static_assert(NN_OFFSETOF(VisibilityQuery, sampleCount) == 0x18);
static_assert(NN_OFFSETOF(VisibilityQuery, slots) == 0x22);

/// A query set's flags
enum class OcclusionQuerySetFlag : u32 {
    None = 0,
    Camera = 1u << 0,        // the views' cameras are kept up to date
    Enabled = 3u,            // both bits: the queries are drawn
    Shown = 1u << 0 | 1u << 2,   // both bits: the queries' shapes are drawn over the picture
    ColorTarget = 1u << 5,   // the depth pass has a color target (written per pass)
};
NN_UTIL_ENUM_FLAGS(OcclusionQuerySetFlag)

// A query set (0xb8 bytes)
struct OcclusionQuerySet {
    using Flag = OcclusionQuerySetFlag;

    Flag flags = Flag::None;                     // +0x00
    u32 reserved04 = 0;
    sead::PtrArray<OcclusionQuery> queries{};    // +0x08
    UniformBlock objectsBlock;                   // +0x18: uniform, an element a query
    sead::Buffer<OcclusionQueryView> views{};    // +0xa0
    f32 pointSize = 0.0f;                        // +0xb0
    u8 blockCopy = 0;                            // +0xb4: of the views' blocks
    u8 reservedb5[3] = {};

    // The block's other copy, every shape written into it
    GUEST_REPLACE(blocks_shape_block) void UpdateObjects();
    // f_80684b20: the queries of the view (each reset and reported when report is set); false with no queries
    GUEST_REPLACE(occlusion_queries) bool Draw(DrawHolder& holder, u32 viewIndex, bool report);
    // f_8360a9b0: the same against the depth drawn so far, when the queries are on
    bool DrawTests(DrawHolder& holder, u32 viewIndex);
};
static_assert(NN_OFFSETOF(OcclusionQuerySet, queries) == 0x08);
static_assert(NN_OFFSETOF(OcclusionQuerySet, objectsBlock) == 0x18);
static_assert(NN_OFFSETOF(OcclusionQuerySet, views) == 0xa0);
static_assert(NN_OFFSETOF(OcclusionQuerySet, pointSize) == 0xb0);
static_assert(NN_OFFSETOF(OcclusionQuerySet, blockCopy) == 0xb4);
static_assert(sizeof(OcclusionQuerySet) == 0xb8);

// The depth pass's view element as the queries read it
struct OcclusionDepthView {
    u8 reserved00[8] = {};
    u8 index = 0;                     // +0x08: the view's index in the query set
};

/// What the queries' owner did this frame
enum class OcclusionQueryStatus : u8 {
    None = 0,
    On = 1u << 0,
    Ran = 1u << 1,
    Drawn = 1u << 2,
};
NN_UTIL_ENUM_FLAGS(OcclusionQueryStatus)

// The queries' owner (gsys::PipelineListener begins with it)
struct OcclusionQueryContext {
    using Status = OcclusionQueryStatus;

    u8 reserved00[0x48] = {};
    OcclusionQuerySet* pQuerySet = nullptr;   // +0x48
    u8 reserved50[0x68 - 0x50] = {};
    s32 eventKind = 0;                        // +0x68: the kind of the events its calls send
    u8 reserved6c[4] = {};
    Status status = Status::None;             // +0x70

    // f_80684a40: the queries' draw state and the queries of the view, reported
    void DrawQueries(DrawHolder& holder, const OcclusionDepthView& view, bool hasColorTarget);
    // The same against the scene's depth, when they have not run in this frame
    void DrawLateQueries(DrawHolder& holder, const OcclusionDepthView& view);
    // The shapes over the picture, not reported
    void ShowQueries(DrawHolder& holder, const OcclusionDepthView& view);
};
static_assert(NN_OFFSETOF(OcclusionQueryContext, pQuerySet) == 0x48);
static_assert(NN_OFFSETOF(OcclusionQueryContext, eventKind) == 0x68);
static_assert(NN_OFFSETOF(OcclusionQueryContext, status) == 0x70);

}  // namespace agl
