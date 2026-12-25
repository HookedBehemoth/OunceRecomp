#include "gsys/gsys_CameraAlpha.h"

#include "agl/agl_DrawRecord.h"
#include "agl/agl_LocalTargets.h"
#include "agl/agl_RecordSampler.h"
#include "agl/agl_RecordTexture.h"
#include "engine/engine_Calls.h"
#include "nn/gfx/gfx_Enum.h"
#include "nn/gfx/gfx_CommandBuffer.h"
#include "nn/gfx/gfx_MemoryPool.h"
#include "nn/util/util_Math.h"
#include "nn/util/util_BitUtil.h"

namespace gsys {

namespace {

constexpr u32 kResultsReadSize = 0x2000;
constexpr f32 kPartlyHidden = 0.95f;   // below this share of an item's pixels in front, it counts as partly hidden

/// One result the compute counted (32 bytes)
struct CameraAlphaResult {
    u32 total = 0;          // +0x00: as the first word of the result its index names: the pixels the item covers
    u8 reserved04[0xc] = {};
    u32 frontCount = 0;     // +0x10
    u32 fillCount = 0;      // +0x14
    u32 visibleCount = 0;   // +0x18
    u32 coveredCount = 0;   // +0x1c
};
static_assert(sizeof(CameraAlphaResult) == 0x20);

/// Drops the CPU cache's lines of the results' current copy when its pool is cached on the CPU
void InvalidateCurrentResults(const agl::ShaderStorageBlock& results) {
    constexpr u64 kCacheLine = 0x40;
    agl::detail::MemoryPool* pPool = results.GetMemoryPool();
    if (pPool == nullptr || !NN_UTIL_HAS_ANY(nn::gfx::MemoryPool::GetFlags(pPool->GetNvnMemoryPool()),
                                            nn::gfx::NvnMemoryPoolFlags::CpuCached)) return;
    const u64 offset = results.GetElementOffset(results.GetCurrentCopy(), 0);
    const u64 first = nn::util::AlignDown(offset, kCacheLine);
    const u64 end = nn::util::AlignUp(results.GetSize() + offset, kCacheLine);
    nn::gfx::MemoryPool::InvalidateMappedRange(pPool->GetNvnMemoryPool(), static_cast<s64>(first), end - first);
}

/// An item's coverage from its result
f32 CalcCoverage(const CameraAlphaItem& item, const u8* pResults, const CameraAlphaResult& result, f32 perPixel) {
    bool isCounted = false;
    if (result.coveredCount != 0) {
        isCounted = static_cast<f32>(result.visibleCount) / static_cast<f32>(result.coveredCount) < kPartlyHidden;
    }
    f32 share = 0.0f;
    const u64 totalOffset = static_cast<u64>(static_cast<u32>(result.total << 1)) << 4;
    const u32 total = *reinterpret_cast<const u32*>(pResults + totalOffset);
    if (total != 0) {
        const f32 inverse = 1.0f / static_cast<f32>(total);
        const f32 front = inverse * static_cast<f32>(result.frontCount);
        const f32 fill = inverse * static_cast<f32>(result.fillCount);
        share = front > fill ? front : fill;
    }
    f32 filled = 0.0f;
    if (isCounted || (item.GetOptions() & CameraAlphaItem::Option_Fill) != 0) {
        const u32 pixels = result.fillCount + result.coveredCount;
        if (pixels != 0) {
            const f32 value = nn::util::math::fma(static_cast<f32>(pixels) * 4.0f, perPixel, -1.0f);
            const f32 below = value > 1.0f ? 1.0f : value;
            filled = value < 0.0f ? 0.0f : below;
        }
    }
    return share > filled ? share : filled;
}

constexpr u32 kSetupFlags = 0x101;   // pass_rt_setup's: color 0 and depth, cleared

void DrawMesh(agl::DrawHolder& holder, const agl::IndexStream& mesh) {
    agl::record::DrawIndices(mesh, holder, mesh.primitive, 1);
}

void BindView(agl::DrawHolder& holder, const CameraAlphaRenderer& renderer, const CameraAlphaView& view,
              const agl::ShaderProgram& program) {
    agl::record::BindProgram(program, holder);
    agl::record::ResolveProgram(program.state.lock, program);
    agl::record::BindBlock(view.block, holder, program.GetUniformBlockLocation(0), 0);
    agl::record::ResolveProgram(program.state.lock, program);
    agl::record::BindBlock(renderer.results, holder, program.GetStorageBlockLocation(0), 0);
}

}  // namespace

void CameraAlphaItem::Draw(agl::DrawHolder& holder, u32 location, bool lines) const {
    const agl::PrimitiveShapeVertexArrays& vertexArrays = agl::record::GetShapeVertexArrays();
    const agl::PrimitiveShapeMeshes& meshes = agl::record::GetShapeMeshes();
    const agl::VertexArray* pVertexArray;
    const agl::IndexStream* pTriangles;
    const agl::IndexStream* pLines;
    switch (shape) {
    case CameraAlphaShape::kBox:
        pVertexArray = &vertexArrays.boxMeshVertices;
        pTriangles = &meshes.box.triangles;
        pLines = &meshes.box.lines;
        break;
    case CameraAlphaShape::kCylinder:
        pVertexArray = &vertexArrays.cylinder;
        pTriangles = &meshes.cylinder.triangles[2];
        pLines = &meshes.cylinder.lines[2];
        break;
    case CameraAlphaShape::kShape1:
        pVertexArray = &vertexArrays.sphereLevelPositions;
        pTriangles = &meshes.sphere.levels[2].triangles;
        pLines = &meshes.sphere.levels[2].lines;
        break;
    case CameraAlphaShape::kShape2:
        pVertexArray = &vertexArrays.cone;
        pTriangles = &meshes.cone.triangles[2];
        pLines = &meshes.cone.lines[2];
        break;
    default:
        return;
    }
    agl::record::BindVertexStates(*pVertexArray, holder);
    agl::record::BindVertexBuffers(*pVertexArray, holder);
    agl::record::BindBlock(block, holder, location, 0);
    if (!lines) {
        DrawMesh(holder, *pTriangles);
        return;
    }

    agl::DrawState state;
    agl::record::Initialize(state);
    state.flags |= 1u;
    if (mode == 0) {
        state.depthTest = 1;
        state.depthWrite = 0;
        agl::record::Apply(state, holder);
        DrawMesh(holder, *pTriangles);
        state.flags &= ~1u;
        agl::record::Apply(state, holder);
        DrawMesh(holder, *pLines);
    } else {
        state.depthTest = 1;
        state.depthWrite = 1;
        agl::record::Apply(state, holder);
        DrawMesh(holder, *pTriangles);
    }
}

void CameraAlphaRenderer::DrawDepthItems(agl::DrawHolder& holder, u32 viewIndex, bool second) const {
    const CameraAlphaView& view = views.get(static_cast<s32>(viewIndex));
    const agl::ShaderProgramVariations& programs = *pDrawProgram->pVariations;
    const agl::ShaderProgram& program = second ? programs.pPrograms[programs.count > 1u ? 1 : 0] : *programs.pDefault;
    BindView(holder, *this, view, program);
    for (s32 i = 0; i < depthItems.size(); ++i)
        depthItems[i]->Draw(holder, program.GetUniformBlockLocation(1), second);
}

void CameraAlphaRenderer::DrawColorItems(agl::DrawHolder& holder, u32 viewIndex, agl::TextureSampler* pTexture, bool second) const {
    const CameraAlphaView& view = views.get(static_cast<s32>(viewIndex));
    const agl::ShaderProgramVariations& programs = *pDrawProgram->pVariations;
    const agl::ShaderProgram& program = programs.pPrograms[second && programs.count > 1u ? 1 : 0];
    BindView(holder, *this, view, program);
    if (pTexture != nullptr) agl::record::BindTexture(program, holder, 0, *pTexture);
    for (s32 i = 0; i < colorItems.size(); ++i)
        colorItems[i]->Draw(holder, program.GetUniformBlockLocation(1), second);
}

void CameraAlphaRenderer::Draw(agl::DrawHolder& holder, u32 viewIndex) {
    // The compute, every frame
    const CameraAlphaView& view = views.get(static_cast<s32>(viewIndex));
    const agl::ShaderProgram& computeProgram = *pComputeProgram->pVariations->pDefault;
    BindView(holder, *this, view, computeProgram);
    nn::gfx::CommandBuffer(holder.pCommands).Dispatch(1, 1, 1);

    if (!NN_UTIL_HAS_ANY(flags, CameraAlphaFlag::Draw)) return;
    if (depthItems.size() == 0) return;
    if (colorItems.size() == 0) return;

    // The targets: a color and a depth texture of the view's size
    const auto allocate = [&](const char* pName, agl::TextureFormat format, engine::TexturePlace place) {
        agl::DynamicTextureDesc desc;
        desc.pName = pName;
        desc.format = format;
        desc.type = 1;
        desc.width = view.width;
        desc.height = view.height;
        desc.depth = 1;
        desc.mipLevels = 1;
        desc.flags = agl::DynamicTextureDescFlag::Unk2;
        return static_cast<void*>(&agl::record::AllocateTexture(holder, desc, place));
    };
    void* pColorTexture = allocate("Color", agl::TextureFormat::R8_G8_B8_A8_Unorm, engine::TexturePlace::CameraAlphaColor);
    void* pDepthTexture = allocate("Depth", agl::TextureFormat::D32_Float, engine::TexturePlace::CameraAlphaDepth);
    {
        agl::record::LocalColorTarget colorTarget;
        colorTarget.SetTexture(pColorTexture);
        agl::record::LocalDepthTarget depthTarget;
        depthTarget.SetTexture(pDepthTexture);
        agl::record::LocalBuffer buffer;
        buffer.buffer.SetRenderTargetColor(0, &colorTarget.Get());
        buffer.buffer.SetRenderTargetDepth(&depthTarget.Get());
        buffer.SetSize(agl::record::GetSize(colorTarget.Get()));
        DrawDepthItemsInto(holder, viewIndex, buffer);

        agl::record::Sampler texture(false);
        texture.Set(pColorTexture);
        DrawColorItems(holder, viewIndex, &texture.Get(), false);
        agl::record::PopTarget(holder);
    }
    agl::record::FreeTexture(pColorTexture);
    agl::record::FreeTexture(pDepthTexture);
}

void CameraAlphaRenderer::DrawDepthItemsInto(agl::DrawHolder& holder, u32 viewIndex, agl::record::LocalBuffer& buffer) const {
    // The depth items: depth test and write, back faces culled
    agl::DrawState state;
    agl::record::Initialize(state);
    state.flags &= ~1u;
    agl::record::SetViewport(buffer.viewport, holder, buffer.buffer);
    agl::record::Apply(state, holder);
    agl::RenderBufferClearValues clearValues;
    for (auto& color : clearValues.colors) {
        for (f32& channel : color) channel = 1.0f;
    }
    clearValues.depth = 1.0f;
    clearValues.stencil = 0;
    agl::record::SetUpTargets(buffer.buffer, holder, buffer.viewport, kSetupFlags, kSetupFlags, clearValues);
    DrawDepthItems(holder, viewIndex, false);
    agl::record::PopTarget(holder);

    // The colour items: depth test only, no culling, green / blue / alpha written, over the depth
    constexpr u32 kTargetWrites = 2;
    agl::record::Barrier(buffer.buffer, holder, {kTargetWrites});
    state.colorMask = nn::gfx::ChannelMask_G | nn::gfx::ChannelMask_B | nn::gfx::ChannelMask_A;
    state.cullMode = 0;
    state.depthTest = 1;
    state.depthWrite = 0;
    agl::record::Apply(state, holder);
    agl::record::BeginTargets(buffer.buffer, holder, 0);
}

void CameraAlphaRenderer::ReadResults() {
    const u8 copy = static_cast<u8>(1 - resultCopy);
    resultCopy = copy;
    results.SetCurrentCopy(copy);
    for (s32 i = 0; i < views.size(); i++) views[i].block.SetCurrentCopy(resultCopy);
    const CameraAlphaView& firstView = *views.data();
    const u32 pixels = firstView.height * firstView.width;
    InvalidateCurrentResults(results);
    const u8* pResults = results.GetMemberData(0);
    results.AskCpuRead(kResultsReadSize);
    if (colorItems.size() != 0) {
        const f32 perPixel = 1.0f / static_cast<f32>(pixels);
        for (CameraAlphaItem* pItem : colorItems) {
            const u8 readCopy = resultCopy;
            const s16 index = pItem->listIndex[readCopy];
            pItem->coverage = 0.0f;
            if (index == -1) continue;
            const auto& result = *reinterpret_cast<const CameraAlphaResult*>(pResults + static_cast<s64>(index) * 0x20);
            pItem->coverage = CalcCoverage(*pItem, pResults, result, perPixel);
            pItem->listIndex[readCopy] = -1;
        }
    }
    InvalidateCurrentResults(results);
}

}  // namespace gsys
