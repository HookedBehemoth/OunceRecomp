#include "agl/agl_OcclusionDepth.h"

#include "agl/agl_DrawRecord.h"
#include "agl/agl_LocalTargets.h"
#include "agl/agl_RecordTexture.h"
#include "engine/engine_Calls.h"

namespace agl {

namespace {

constexpr u32 kOcclusionDepthFormat = 0x5c;   // the depth target's agl format
constexpr u32 kOcclusionColorFormat = 0x1a;   // the color target's
constexpr u32 kNoSlot = 0xffffffffu;

}  // namespace

void DepthBufferEx::ReadDepthGrid() {
    if ((flags08 & Flag08_ReadDepthGrid) == 0) return;
    flags10 &= static_cast<u16>(~(Flag10_GridCurrent | Flag10_GridValid));
    ReadDepthGridSlot(occlusionData[currentSlot], frame - 1u, Flag10_GridCurrent | Flag10_GridValid);
    if ((flags10 & Flag10_GridValid) == 0) {
        ReadDepthGridSlot(occlusionData[1 - currentSlot], frame - 2u, Flag10_GridValid);
    }
}

void DepthBufferEx::ReadDepthGridSlot(const ShaderStorageBlock& block, u32 writtenFrame, u16 readFlags) {
    block.InvalidateCurrentCopy();
    block.BeginCpuRead(sizeof(OcclusionDepthData));
    const auto* pData = reinterpret_cast<const OcclusionDepthData*>(block.GetCpuAddress() +
                                                                   block.GetLayout()->pMembers[0].offset);
    if (pData->frame == writtenFrame) {
        gridView = pData->view;
        const s32 sampleCount = static_cast<s32>(gridX * gridY);
        for (s32 i = 0; i < sampleCount; ++i) {
            pGridSamples[static_cast<u32>(i) < gridSampleCount ? i : 0] = pData->samples[i];
        }
        flags10 |= readFlags;
    }
    block.InvalidateCurrentCopy();
}

void DepthBufferEx::BindDepthGrid(DrawHolder& holder, const ShaderProgram& program, u32 slot) const {
    record::BindBlock(holder, viewBlock, program.GetUniformBlockLocation(0), 0);
    record::BindBlock(holder, workBlock, program.GetStorageBlockLocation(0), 0);
    if (slot == kNoSlot) return;
    record::BindBlock(holder, occlusionData[static_cast<s32>(slot)], program.GetStorageBlockLocation(1), 0);
}

void DepthBufferEx::DrawOccluders(DrawHolder& holder) const {
    DrawState state;
    record::Initialize(state);
    state.depthTest = 1;
    state.depthWrite = 1;
    state.flags = 0;
    state.colorMask = 0;
    record::Apply(holder, state);
    const ShaderProgram& program = *record::GetSystemProgram(SystemShaderProgram::kOcclusionDepth).pVariations->pDefault;
    record::BindProgram(holder, program);
    BindDepthGrid(holder, program, previousSlot);
    const VertexArray& box = record::GetShapeVertexArrays().box;
    record::BindVertexStates(holder, box);
    record::BindVertexBuffers(holder, box);
    const IndexStream& mesh = record::GetShapeMeshes().boxTriangles;
    record::DrawIndices(holder, mesh, mesh.primitive, gridY * gridX);
}

void DepthBufferEx::DrawOcclusionDepth(DrawHolder& holder, const void* pCallback, const void* pViewElement) {
    const auto allocate = [&](const char* pName, u32 format, engine::TexturePlace place) {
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
        allocate("agl::utl::DepthBufferEx::OcclusionDepthBuffer", kOcclusionDepthFormat, engine::TexturePlace::OcclusionDepth);
    void* pColorTexture = nullptr;
    {
        record::LocalColorTarget colorTarget;
        record::LocalDepthTarget depthTarget;
        depthTarget.SetTexture(pDepthTexture);
        record::LocalBuffer buffer;
        buffer.buffer.SetRenderTargetDepth(&depthTarget.Get());
        const bool hasColorTarget = (flags0d & Flag0d_ColorTarget) != 0;
        if (hasColorTarget) {
            pColorTexture =
                allocate("agl::utl::DepthBufferEx::OcclusionColorBuffer", kOcclusionColorFormat, engine::TexturePlace::OcclusionColor);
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
        if ((flags10 & Flag10_GridValid) != 0) DrawOccluders(holder);

        const OcclusionDepthCallbackArg arg = {&holder, this, pViewElement, hasColorTarget};
        engine::GetCalls().delegate_invoke(engine::GetVirtual(pCallback, 0), pCallback, &arg);
        record::PopTarget(holder);
        if (hasColorTarget) record::FreeTexture(pColorTexture);
        record::FreeTexture(pDepthTexture);
    }
}

}  // namespace agl
