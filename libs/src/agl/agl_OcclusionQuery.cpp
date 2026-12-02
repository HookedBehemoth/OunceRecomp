#include "agl/agl_OcclusionQuery.h"

namespace agl {

namespace {

constexpr u32 kReportSlotShift = 5;   // 32 bytes a report
constexpr u32 kBarrierOrderIndirectData = 8;

const ShaderProgramVariations& GetQueryPrograms() {
    return *GetSystemShaderProgram(SystemShaderProgram::kOcclusionQuery)->pVariations;
}

}  // namespace

bool OcclusionQuery::Test(const void*) const {
    return false;
}

const ShaderProgram* OcclusionQuery::GetProgram() const {
    const ShaderProgramVariations& programs = GetQueryPrograms();
    return &programs.pPrograms[programs.count > 1u ? 1 : 0];
}

void OcclusionQuery::Bind(JobHolder& holder, const UniformBlock& viewBlock) const {
    const ShaderProgram* pProgram = GetProgram();
    pProgram->Activate(holder);
    viewBlock.Bind(holder, pProgram->GetUniformBlockLocation(0), 0);
    GetPrimitiveShapeVertexArrays().cylinder.Bind(holder);
}

void OcclusionQuery::Draw(JobHolder& holder, const UniformBlock& objectsBlock, s32 index) const {
    const ShaderProgram* pProgram = GetProgram();
    objectsBlock.Bind(holder, pProgram->GetUniformBlockLocation(3), index);
    const IndexStream& mesh = GetPrimitiveShapeMeshes().cylinders[meshKind < 3u ? meshKind : 0];
    if (mesh.indexCount != 0) mesh.Draw(holder);
}

bool OcclusionQuerySet::Draw(JobHolder& holder, u32 viewIndex, bool report) {
    holder.commandBuffer.SetPointSize(pointSize);
    const s32 count = queries.size();
    if (count == 0) return false;

    const OcclusionQueryView& view = views.get(static_cast<s32>(viewIndex));
    const u16 viewBit = static_cast<u16>(1u << (viewIndex & 31u));
    const ShaderProgram* pBoundProgram = nullptr;
    for (s32 i = 0; i < count; ++i) {
        OcclusionQuery& query = *queries[i];
        if ((query.viewMask & viewBit) == 0) continue;
        if (report) holder.commandBuffer.ResetCounter();

        if (query.Test(view.unk08)) {
            // The box, with program 134's third variation
            const PrimitiveShapeVertexArrays& vertexArrays = GetPrimitiveShapeVertexArrays();
            vertexArrays.unk968.BindAttributes(holder);
            vertexArrays.unk968.BindBuffers(holder);
            const ShaderProgramVariations& programs = GetQueryPrograms();
            programs.pPrograms[programs.count > 2u ? 2 : 0].Activate(holder);
            GetPrimitiveShapeMeshes().boxTriangles.DrawInstances(holder, 0, 1);
            pBoundProgram = nullptr;
        } else {
            if (pBoundProgram != query.GetProgram()) {
                query.Bind(holder, view.block);
                pBoundProgram = query.GetProgram();
            }
            query.Draw(holder, objectsBlock, i);
        }

        if (report) {
            const u32 slot = static_cast<u32>(query.unk0c) * query.unk0f;
            query.reportIssued.get(static_cast<s32>(slot)) |= 1;
            const u64 offset = static_cast<u64>(slot) << kReportSlotShift;
            holder.commandBuffer.ReportCounter(query.reportBuffer.GetAddress() + offset);
        }
    }
    holder.commandBuffer.Barrier(kBarrierOrderIndirectData);
    return true;
}

void OcclusionQueryContext::DrawQueries(JobHolder& holder, const OcclusionDepthView& view, bool hasColorTarget) {
    OcclusionQuerySet* pSet = pQuerySet;
    if (pSet == nullptr) return;
    pSet->flags &= ~OcclusionQuerySet::Flag_ColorTarget;
    if (hasColorTarget) pSet->flags |= OcclusionQuerySet::Flag_ColorTarget;
    if ((pSet->flags & OcclusionQuerySet::Flag_Enabled) != OcclusionQuerySet::Flag_Enabled) {
        status |= Status_Ran;
        return;
    }

    DrawState state;
    state.depthTest = 1;
    state.depthWrite = 0;
    state.flags = 0;
    state.colorMask = (pSet->flags & OcclusionQuerySet::Flag_ColorTarget) != 0 ? 0xfu : 0u;
    state.depthClamp = 1;
    state.Apply(holder);

    const bool drawn = pSet->Draw(holder, view.index, true);
    if (drawn) status |= Status_Drawn;
    status |= Status_Ran;
}

}  // namespace agl
