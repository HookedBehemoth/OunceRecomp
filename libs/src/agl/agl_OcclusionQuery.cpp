#include "agl/agl_OcclusionQuery.h"

#include "agl/agl_DrawRecord.h"
#include "agl/agl_RecordTexture.h"
#include "engine/engine_Calls.h"
#include "engine/engine_Virtual.h"
#include "nvn/nvn_Procs.h"

namespace agl {

namespace {

constexpr u32 kReportSlotShift = 5;   // 32 bytes a report
constexpr usize kVirtual_Test = 0x28 / 8;
constexpr usize kVirtual_GetProgram = 0x30 / 8;
constexpr usize kVirtual_Bind = 0x38 / 8;
constexpr usize kVirtual_Draw = 0x40 / 8;

/// A variation of the queries' program
const ShaderProgram& GetQueryProgram(u32 index) {
    const ShaderProgramVariations& programs = *record::GetSystemProgram(SystemShaderProgram::kOcclusionQuery).pVariations;
    return programs.pPrograms[index < programs.count ? index : 0];
}

void ApplyQueryState(DrawHolder& holder, u32 blendTargets, u32 colorMask) {
    DrawState state;
    record::Initialize(state);
    state.depthTest = 1;
    state.depthWrite = 0;
    state.flags = blendTargets;
    state.colorMask = colorMask;
    state.depthClamp = 1;
    record::Apply(holder, state);
}

}  // namespace

bool OcclusionQuery::Test(const void* pViewArg) const {
    void* pCode = engine::GetVirtual(this, kVirtual_Test);
    if (pCode == engine::GetAddresses().pQueryTest) return false;
    return engine::CallCode<bool>("query_test", pCode, this, pViewArg);
}

const ShaderProgram* OcclusionQuery::GetProgram() const {
    constexpr u32 kShapeProgram = 1;
    void* pCode = engine::GetVirtual(this, kVirtual_GetProgram);
    if (pCode == engine::GetAddresses().pQueryProgram) return &GetQueryProgram(kShapeProgram);
    return static_cast<const ShaderProgram*>(engine::CallCode<const void*>("query_program", pCode, this));
}

void OcclusionQuery::Bind(DrawHolder& holder, const UniformBlock& viewBlock) const {
    void* pCode = engine::GetVirtual(this, kVirtual_Bind);
    if (pCode != engine::GetAddresses().pQueryBind) {
        engine::CallCode<void>("query_bind", pCode, this, &holder, &viewBlock);
        return;
    }
    const ShaderProgram& program = *GetProgram();
    record::BindProgram(holder, program);
    record::ResolveProgram(program.state.lock, program);
    record::BindBlock(holder, viewBlock, program.GetUniformBlockLocation(0), 0);
    const VertexArray& cylinder = record::GetShapeVertexArrays().cylinder;
    record::BindVertexStates(holder, cylinder);
    record::BindVertexBuffers(holder, cylinder);
}

void OcclusionQuery::Draw(DrawHolder& holder, const UniformBlock& objectsBlock, s32 index) const {
    constexpr u32 kObjectsSlot = 3;
    void* pCode = engine::GetVirtual(this, kVirtual_Draw);
    if (pCode != engine::GetAddresses().pQueryDraw) {
        engine::CallCode<void>("query_draw", pCode, this, &holder, &objectsBlock, index);
        return;
    }
    const ShaderProgram& program = *GetProgram();
    record::ResolveProgram(program.state.lock, program);
    record::BindBlock(holder, objectsBlock, program.GetUniformBlockLocation(kObjectsSlot), index);
    const IndexStream& mesh = record::GetShapeMeshes().cylinders[meshKind < 3u ? meshKind : 0];
    record::DrawIndices(holder, mesh, mesh.primitive, 1);
}

void OcclusionQuery::DrawBox(DrawHolder& holder) {
    constexpr u32 kBoxProgram = 2;
    const VertexArray& box = record::GetShapeVertexArrays().unk968;
    record::BindVertexStates(holder, box);
    record::BindVertexBuffers(holder, box);
    record::BindProgram(holder, GetQueryProgram(kBoxProgram));
    record::DrawIndices(holder, record::GetShapeMeshes().boxTriangles, 0, 1);
}

bool OcclusionQuerySet::DrawTests(DrawHolder& holder, u32 viewIndex) {
    if ((flags & Flag_Enabled) != Flag_Enabled) return false;
    ApplyQueryState(holder, 0, (flags & Flag_ColorTarget) != 0 ? 0xfu : 0u);
    return Draw(holder, viewIndex, true);
}

bool OcclusionQuerySet::Draw(DrawHolder& holder, u32 viewIndex, bool report) {
    constexpr u32 kSamplesPassed = 1;
    const nvn::Procs& nvn = nvn::GetProcs();
    nvn.CommandBufferSetPointSize(holder.pCommands, pointSize);
    const s32 count = queries.size();
    if (count == 0) return false;

    const OcclusionQueryView& view = views.get(static_cast<s32>(viewIndex));
    const u16 viewBit = static_cast<u16>(1u << (viewIndex & 31u));
    const ShaderProgram* pBoundProgram = nullptr;
    for (s32 i = 0; i < count; ++i) {
        OcclusionQuery& query = *queries[i];
        if ((query.nearViews & viewBit) == 0) continue;
        if (report) nvn.CommandBufferResetCounter(holder.pCommands, kSamplesPassed);

        if (query.Test(view.unk08)) {
            OcclusionQuery::DrawBox(holder);
            pBoundProgram = nullptr;
        } else {
            if (pBoundProgram != query.GetProgram()) {
                query.Bind(holder, view.block);
                pBoundProgram = query.GetProgram();
            }
            query.Draw(holder, objectsBlock, i);
        }

        if (report) {
            const u32 slot = static_cast<u32>(query.slotsPerRow) * query.row;
            query.GetSlotFlags(slot) |= 1;
            const u64 offset = static_cast<u64>(slot) << kReportSlotShift;
            nvn.CommandBufferReportCounter(holder.pCommands, kSamplesPassed, nvn.BufferGetAddress(&query.reportBuffer) + offset);
        }
    }
    nvn.CommandBufferBarrier(holder.pCommands, nvn::BarrierBits_OrderIndirectData);
    return true;
}

void OcclusionQueryContext::DrawQueries(DrawHolder& holder, const OcclusionDepthView& view, bool hasColorTarget) {
    OcclusionQuerySet* pSet = pQuerySet;
    if (pSet == nullptr) return;
    pSet->flags &= ~OcclusionQuerySet::Flag_ColorTarget;
    if (hasColorTarget) pSet->flags |= OcclusionQuerySet::Flag_ColorTarget;
    if (pSet->DrawTests(holder, view.index)) status |= Status_Drawn;
    status |= Status_Ran;
}

void OcclusionQueryContext::DrawLateQueries(DrawHolder& holder, const OcclusionDepthView& view) {
    if ((status & Status_Ran) == 0) DrawQueries(holder, view, false);
}

void OcclusionQueryContext::ShowQueries(DrawHolder& holder, const OcclusionDepthView& view) {
    if (pQuerySet == nullptr || (pQuerySet->flags & OcclusionQuerySet::Flag_Shown) != OcclusionQuerySet::Flag_Shown) return;
    constexpr u32 kFirstTarget = 1;
    // (ORed into the constructor's mask, which has every channel already)
    DrawState defaults;
    record::Initialize(defaults);
    ApplyQueryState(holder, kFirstTarget, defaults.colorMask | 0xfu);
    pQuerySet->Draw(holder, view.index, false);
}

}  // namespace agl
