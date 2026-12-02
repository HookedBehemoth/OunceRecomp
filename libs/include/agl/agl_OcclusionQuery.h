#pragma once

#include "agl/agl_Draw.h"
#include "agl/agl_DrawContext.h"
#include "nn/types.h"
#include "nvn/nvn_Buffer.h"
#include "sead/sead_Buffer.h"
#include "sead/sead_PtrArray.h"

// agl's occlusion queries: the objects drawn into the occlusion depth (the depth pass's callback), each between a
// counter reset and a samples-passed report
namespace agl {

// A view of the query set (0xa0 bytes)
struct OcclusionQueryView {
    u8 unk00[8] = {};
    u8 unk08[0x10] = {};          // +0x08: what a query's test reads
    UniformBlock block;           // +0x18: uniform "View"
};
#if defined(__GNUC__) || defined(__clang__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Winvalid-offsetof"
#endif
static_assert(NN_OFFSETOF(OcclusionQueryView, block) == 0x18);
#if defined(__GNUC__) || defined(__clang__)
#pragma GCC diagnostic pop
#endif
static_assert(sizeof(OcclusionQueryView) == 0xa0);

// A query object (0x80 bytes)
class OcclusionQuery {
public:
    virtual ~OcclusionQuery() = default;

    // +0x28: true when the query draws the box of program 134's third variation instead (default: false)
    virtual bool Test(const void* pViewArg) const;
    // +0x30: the program the query draws with (default: program 134's second variation, f_80684990)
    virtual const ShaderProgram* GetProgram() const;
    // +0x38: the program, the view block and the unit cylinder's vertex array (default: f_80684790)
    virtual void Bind(JobHolder& holder, const UniformBlock& viewBlock) const;
    // +0x40: the object's element of the objects block and its unit mesh (default: f_8356b640)
    virtual void Draw(JobHolder& holder, const UniformBlock& objectsBlock, s32 index) const;

    u8 unk08[4] = {};
    u16 unk0c = 0;                     // +0x0c (the report slot: unk0c * unk0f)
    u8 unk0e = 0;
    u8 unk0f = 0;                      // +0x0f
    u8 meshKind = 0;                   // +0x10: the unit cylinder's level (past 2: 0)
    u8 unk11 = 0;
    u16 viewMask = 0;                  // +0x12: the views it is drawn in
    u8 unk14[4] = {};
    sead::Buffer<u8> reportIssued{};   // +0x18: bit 0 set when the slot's report is issued
    u8 unk28[0x50 - 0x28] = {};
    nvn::Buffer reportBuffer{};        // +0x50: the reports (32 bytes a slot)
};
static_assert(sizeof(OcclusionQuery) == 0x80);

// A query set (0xb8 bytes)
struct OcclusionQuerySet {
    static constexpr u32 Flag_Enabled = 3u;          // both bits: the queries are drawn
    static constexpr u32 Flag_ColorTarget = 1u << 5;   // the depth pass has a color target (written per pass)

    u32 flags = 0;                               // +0x00
    u32 unk04 = 0;
    sead::PtrArray<OcclusionQuery> queries{};    // +0x08
    UniformBlock objectsBlock;                   // +0x18: uniform, an element a query
    sead::Buffer<OcclusionQueryView> views{};    // +0xa0
    f32 pointSize = 0.0f;                        // +0xb0
    u32 unkb4 = 0;

    // f_80684b20: the queries of the view (each reset and reported when report is set); false with no queries
    bool Draw(JobHolder& holder, u32 viewIndex, bool report);
};
#if defined(__GNUC__) || defined(__clang__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Winvalid-offsetof"
#endif
static_assert(NN_OFFSETOF(OcclusionQuerySet, queries) == 0x08);
static_assert(NN_OFFSETOF(OcclusionQuerySet, objectsBlock) == 0x18);
static_assert(NN_OFFSETOF(OcclusionQuerySet, views) == 0xa0);
static_assert(NN_OFFSETOF(OcclusionQuerySet, pointSize) == 0xb0);
#if defined(__GNUC__) || defined(__clang__)
#pragma GCC diagnostic pop
#endif
static_assert(sizeof(OcclusionQuerySet) == 0xb8);

// The depth pass's view element as the queries read it
struct OcclusionDepthView {
    u8 unk00[8] = {};
    u8 index = 0;                     // +0x08: the view's index in the query set
};

// The queries' owner (the depth pass's callback object reaches it)
struct OcclusionQueryContext {
    static constexpr u8 Status_Ran = 1u << 1;
    static constexpr u8 Status_Drawn = 1u << 2;

    u8 unk00[0x48] = {};
    OcclusionQuerySet* pQuerySet = nullptr;   // +0x48
    u8 unk50[0x70 - 0x50] = {};
    u8 status = 0;                            // +0x70

    // f_80684a40: the queries' draw state and the queries of the view, reported
    void DrawQueries(JobHolder& holder, const OcclusionDepthView& view, bool hasColorTarget);
};
static_assert(NN_OFFSETOF(OcclusionQueryContext, pQuerySet) == 0x48);
static_assert(NN_OFFSETOF(OcclusionQueryContext, status) == 0x70);

}  // namespace agl
