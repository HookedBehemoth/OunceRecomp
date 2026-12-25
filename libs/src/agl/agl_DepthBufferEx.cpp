#include "agl/agl_OcclusionDepth.h"

#include "agl/agl_DrawRecord.h"
#include "agl/agl_LocalTargets.h"
#include "agl/agl_OcclusionQuery.h"
#include "agl/agl_RecordTexture.h"
#include "engine/engine_Calls.h"

namespace agl {

namespace {

constexpr u32 kNoSlot = 0xffffffffu;

}  // namespace

void DepthBufferEx::ReadDepthGrid() {
    if (!NN_UTIL_HAS_ANY(flags08, Flag::ReadDepthGrid)) return;
    flags10 = flags10 & ~(ReadFlag::GridCurrent | ReadFlag::GridValid);
    ReadDepthGridSlot(occlusionData[currentSlot], frame - 1u, ReadFlag::GridCurrent | ReadFlag::GridValid);
    if (!NN_UTIL_HAS_ANY(flags10, ReadFlag::GridValid)) {
        ReadDepthGridSlot(occlusionData[1 - currentSlot], frame - 2u, ReadFlag::GridValid);
    }
}

void DepthBufferEx::ReadDepthGridSlot(const ShaderStorageBlock& block, u32 writtenFrame, ReadFlag readFlags) {
    block.InvalidateCurrentCopy();
    block.AskCpuRead(sizeof(OcclusionDepthData));
    const auto* pData = reinterpret_cast<const OcclusionDepthData*>(block.GetCpuAddress() +
                                                                   block.GetLayout()->pMembers[0].offset);
    if (pData->frame == writtenFrame) {
        gridView = pData->view;
        const s32 sampleCount = static_cast<s32>(gridX * gridY);
        for (s32 i = 0; i < sampleCount; ++i) {
            pGridSamples[static_cast<u32>(i) < gridSampleCount ? i : 0] = pData->samples[i];
        }
        flags10 = flags10 | readFlags;
    }
    block.InvalidateCurrentCopy();
}

void DepthBufferEx::BindDepthGrid(DrawHolder& holder, const ShaderProgram& program, u32 slot) const {
    record::ResolveProgram(program.state.lock, program);
    record::BindBlock(viewBlock, holder, program.GetUniformBlockLocation(0), 0);
    record::BindBlock(workBlock, holder, program.GetStorageBlockLocation(0), 0);
    if (slot == kNoSlot) return;
    record::BindBlock(occlusionData[static_cast<s32>(slot)], holder, program.GetStorageBlockLocation(1), 0);
}

void DepthBufferEx::DrawOccluders(DrawHolder& holder) const {
    DrawState state;
    record::Initialize(state);
    state.depthTest = 1;
    state.depthWrite = 1;
    state.flags = 0;
    state.colorMask = 0;
    record::Apply(state, holder);
    const ShaderProgram& program = *record::GetSystemProgramVariations(SystemShaderProgram::DepthBufferExDrawOcclusion).pDefault;
    record::BindProgram(program, holder);
    BindDepthGrid(holder, program, previousSlot);
    const VertexArray& box = record::GetShapeVertexArrays().box;
    record::BindVertexStates(box, holder);
    record::BindVertexBuffers(box, holder);
    const IndexStream& mesh = record::GetShapeMeshes().box.triangles;
    record::DrawIndices(mesh, holder, mesh.primitive, gridY * gridX);
}

void DepthBufferEx::DrawOccluderBoxes(DrawHolder& holder) const {
    if (!NN_UTIL_HAS_ANY(flags10, ReadFlag::GridValid) || !NN_UTIL_HAS_ANY(flags0c, Setting::NoDepthGrid)) return;
    DrawState state;
    record::Initialize(state);
    state.depthTest = 1;
    state.depthWrite = 0;
    record::Apply(state, holder);
    const ShaderProgramVariations& variations =
        record::GetSystemProgramVariations(SystemShaderProgram::DepthBufferExDrawOcclusion);
    const ShaderProgram& program = *variations.GetVariation(variations.pOptions[0].stride);
    record::BindProgram(program, holder);
    BindDepthGrid(holder, program, previousSlot);
    const VertexArray& box = record::GetShapeVertexArrays().box;
    record::BindVertexStates(box, holder);
    record::BindVertexBuffers(box, holder);
    const IndexStream& mesh = record::GetShapeMeshes().box.triangles;
    record::DrawIndices(mesh, holder, mesh.primitive, gridY * gridX);
}

void DepthBufferEx::DrawOcclusionDepth(DrawHolder& holder, OcclusionQueryContext& queries, const OcclusionDepthView& view) {
    const auto allocate = [&](const char* pName, TextureFormat format, engine::TexturePlace place) {
        constexpr u32 kPixelsPerCellShift = 3;
        DynamicTextureDesc desc;
        desc.pName = pName;
        desc.format = format;
        desc.type = 1;
        desc.width = gridX << kPixelsPerCellShift;
        desc.height = gridY << kPixelsPerCellShift;
        desc.depth = 1;
        desc.mipLevels = 1;
        return static_cast<void*>(&record::AllocateTexture(holder, desc, place));
    };

    void* pDepthTexture =
        allocate("agl::utl::DepthBufferEx::OcclusionDepthBuffer", TextureFormat::D32_Float, engine::TexturePlace::OcclusionDepth);
    void* pColorTexture = nullptr;
    {
        record::LocalColorTarget colorTarget;
        record::LocalDepthTarget depthTarget;
        depthTarget.SetTexture(pDepthTexture);
        record::LocalBuffer buffer;
        buffer.buffer.SetRenderTargetDepth(&depthTarget.Get());
        const bool hasColorTarget = NN_UTIL_HAS_ANY(flags0d, TargetFlag::ColorTarget);
        if (hasColorTarget) {
            pColorTexture =
                allocate("agl::utl::DepthBufferEx::OcclusionColorBuffer", TextureFormat::R11_G11_B10_Float, engine::TexturePlace::OcclusionColor);
            colorTarget.SetTexture(pColorTexture);
            buffer.buffer.SetRenderTargetColor(0, &colorTarget.Get());
        }
        buffer.SetSize(record::GetSize(depthTarget.Get()));

        RenderBufferClearValues clearValues;
        for (s32 i = 0; i < RenderBuffer::ColorTargetCount; ++i) clearValues.colors[i][3] = 1.0f;
        clearValues.depth = 1.0f;
        clearValues.stencil = 0;
        const u32 cleared = RenderBufferClearFlag::kDepth | (hasColorTarget ? static_cast<u32>(RenderBufferClearFlag::kColor0) : 0u);
        buffer.Begin(holder, 0, cleared, clearValues);

        // The occluders of the last frame, where there are any
        if (NN_UTIL_HAS_ANY(flags10, ReadFlag::GridValid)) DrawOccluders(holder);

        queries.DrawQueries(holder, view, hasColorTarget);
        record::PopTarget(holder);
        if (hasColorTarget) record::FreeTexture(pColorTexture);
        record::FreeTexture(pDepthTexture);
    }
}

}  // namespace agl
