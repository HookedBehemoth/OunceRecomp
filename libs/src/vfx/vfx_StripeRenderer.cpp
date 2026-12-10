// The stripes: the curves through their points, written to the GPU's buffers in each frame, and their draws.
#include "vfx_StripeRenderer.h"
#include "vfx_VectorEst.h"

#include <algorithm>
#include <bit>
#include <cstring>
#include <memory>
#include <type_traits>

#include "engine/engine_System.h"
#include "nn/gfx/gfx_CommandBuffer.h"
#include "nn/util/util_Math.h"
#include "nn/util/util_Matrix.h"
#include "nn/util/util_MinMax.h"
#include "nn/util/util_Trigonometric.h"
#include "nn/util/util_Vector.h"
#include "nn/vfx/vfx_Emission.h"
#include "nn/vfx/vfx_EmitterCalc.h"
#include "nn/vfx/vfx_EmitterInit.h"
#include "nn/vfx/vfx_LinearAllocator.h"
#include "nn/vfx/vfx_System.h"
#include "vfx_RendererResources.h"

namespace nn::vfx {
namespace {

using nn::util::Float3;

Float3 operator+(const Float3& a, const Float3& b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
Float3 operator-(const Float3& a, const Float3& b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
Float3 operator*(const Float3& v, f32 s) { return {v.x * s, v.y * s, v.z * s}; }

Float3 Lerp(const Float3& a, const Float3& b, f32 t) {
    return a + (b - a) * t;
}

f32 Lerp(f32 a, f32 b, f32 t) {
    return t * b + a * (1.0f - t);
}

// Between two directions; opposite ones: the second
Float3 LerpDirection(const Float3& a, const Float3& b, f32 t) {
    const Float3 between = Lerp(a, b, t);
    const f32 lengthSquared = nn::util::VectorDot(between, between);
    if (lengthSquared == 0.0f) return b;
    return between * (1.0f / nn::util::Sqrt(lengthSquared));
}

// A point of the curve with tangents at both ends
Float3 Hermite(const Float3& begin, const Float3& end, const Float3& beginTangent, const Float3& endTangent, f32 t) {
    const f32 t2 = t * t;
    const f32 t3 = t2 * t;
    return begin * (2.0f * t3 - 3.0f * t2 + 1.0f) + end * (3.0f * t2 - 2.0f * t3) +
           beginTangent * (t3 - 2.0f * t2 + t) + endTangent * (t3 - t2);
}

// A point of the curve from begin to end that goes on to the points before and after
Float3 CurveThrough(const Float3& before, const Float3& begin, const Float3& end, const Float3& after, f32 t) {
    constexpr f32 Third = 0.33333334f;
    const Float3 beginControl = begin + (end - before) * (0.5f * Third);
    const Float3 endControl = end - (after - begin) * (0.5f * Third);
    const f32 s = 1.0f - t;
    return begin * (s * s * s) + beginControl * (3.0f * s * s * t) + endControl * (3.0f * s * t * t) + end * (t * t * t);
}

u64 GetCopyAddress(const TemporaryBuffer& buffer, s32 copy) {
    return buffer.GetBaseAddress().GetValue() + buffer.GetStride() * static_cast<u64>(static_cast<s64>(copy));
}

void BindStorage(nn::gfx::CommandBuffer& cmd, nn::gfx::ShaderStage stage, s8 slot, u64 address, u64 size) {
    cmd.SetUnorderedAccessBuffer(slot, stage, nn::gfx::GpuAddress(address), size);
}

s8 GetStripeSlot(const RendererResource& resource, const RenderInfo& info) {
    const auto& stripe = static_cast<const StripeBResource&>(resource);
    return stripe.stripeSlots.pItems[stripe.variationIndex[info.variation]];
}

StripeVertex MakeVertex(const StripeBPoint& point) {
    return {point.position, point.unk0c, point.direction, point.birthTime, point.secondDirection, point.distance};
}

StripeVertex MakeVertex(const StripeCPoint& point) {
    return {point.position, point.unk0c, point.direction, point.birthTime, point.secondDirection, 0.0f};
}

// (the position is the curve's)
StripeVertex LerpVertex(const StripeVertex& a, const StripeVertex& b, f32 t) {
    StripeVertex out;
    out.unk0c = Lerp(a.unk0c, b.unk0c, t);
    out.direction = LerpDirection(a.direction, b.direction, t);
    out.unk1c = Lerp(a.unk1c, b.unk1c, t);
    out.secondDirection = LerpDirection(a.secondDirection, b.secondDirection, t);
    out.unk2c = Lerp(a.unk2c, b.unk2c, t);
    return out;
}

}  // namespace

struct StripeARenderer::Vertex {
    Float3 position;
    f32 width;
    Float3 tangent;
    f32 along;   // 0 at the first, 1 at the last
    Float3 normal;
    f32 reserved2c;
    nn::util::Float4 unk30;
    nn::util::Float4 unk40;
    nn::util::Float4 unk50;
};

bool StripeARenderer::IsConnected() const {
    return *pConnection == StripeConnection::Ring || *pConnection == StripeConnection::Emitter;
}

void StripeARenderer::AddVertex(Vertex* pVertices, const Float3& position, f32 width, const Float3& tangent) {
    const s32 segmentCount = pointCount - (IsConnected() ? 0 : 1);
    Vertex& vertex = pVertices[vertexCount];
    vertex.position = position;
    vertex.width = width;
    vertex.tangent = tangent;
    vertex.along = static_cast<f32>(vertexCount) / static_cast<f32>(segmentCount + segmentCount * *pDivisionCount);
    vertex.normal = normal;
    vertex.unk30 = {0.0f, 1.0f, 0.0f, 0.0f};
    vertex.unk40 = {0.0f, 0.0f, 0.0f, 0.0f};
    vertex.unk50 = {0.0f, 0.0f, 0.0f, 0.0f};
    ++vertexCount;
}

// The begin and the vertices up to the end, without it
void StripeARenderer::AddCurve(Vertex* pVertices, const Float3& begin, const Float3& end, f32 width,
                               const Float3& beginTangent, const Float3& endTangent, s32 divisionCount) {
    AddVertex(pVertices, begin, width, beginTangent);
    for (s32 i = 1; i <= divisionCount; ++i) {
        const f32 t = 1.0f / (static_cast<f32>(divisionCount) + 1.0f) * static_cast<f32>(i);
        AddVertex(pVertices, Hermite(begin, end, beginTangent, endTangent, t), width,
                  endTangent * t + beginTangent * (1.0f - t));
    }
}

// The curve before the first point
void StripeARenderer::AddConnection(Vertex* pVertices, s32 last, s32 divisionCount) {
    const StripePoint& first = pPoints[0];
    const bool isFromEmitter = *pConnection == StripeConnection::Emitter;
    const Float3 begin = isFromEmitter ? emitterPosition : pPoints[last].position;
    const f32 width = isFromEmitter ? first.width : pPoints[last].width;
    Float3 beginTangent = first.position - begin;
    Float3 endTangent{};
    if (divisionCount > 0) {
        const Float3& second = pPoints[1].position;
        if (isFromEmitter) beginTangent = (beginTangent + (first.position - second)) * 0.25f;
        endTangent = (second - begin) * 0.5f;
    }
    AddCurve(pVertices, begin, first.position, width, beginTangent, endTangent, divisionCount);
}

void StripeARenderer::AddSegments(Vertex* pVertices, s32 last, s32 divisionCount) {
    for (s32 i = 0; i < last; ++i) {
        const Float3& begin = pPoints[i].position;
        const Float3& end = pPoints[i + 1].position;
        const Float3 before = i > 0 ? pPoints[i - 1].position : Float3{};
        Float3 beginTangent = end - begin;
        Float3 endTangent{};
        if (divisionCount > 0) {
            if (i > 0) beginTangent = (end - before) * 0.5f;
            if (i > 0 && i == last - 1) endTangent = ((begin - end) + (begin - before)) * -0.25f;
            else endTangent = (pPoints[i + 2].position - begin) * 0.5f;
        }
        AddCurve(pVertices, begin, end, pPoints[i].width, beginTangent, endTangent, divisionCount);
    }
}

void StripeARenderer::OnCopy(s32 copy) {
    vertices.GetBuffer().InvalidateMappedRange(0, vertices.GetTotalSize());
    auto* pVertices = reinterpret_cast<Vertex*>(vertices.Map(copy));
    std::copy_n(pSourcePoints, sourcePointCount, pPoints);
    std::sort(pPoints, pPoints + usedPointCount,
              [](const StripePoint& a, const StripePoint& b) { return a.sortKey > b.sortKey; });

    vertexCount = 0;
    const s32 divisionCount = *pDivisionCount;
    if ((pointCount > 1 && divisionCount == 0) || (pointCount > 2 && divisionCount > 0)) {
        const s32 last = pointCount - 1;
        if (IsConnected()) AddConnection(pVertices, last, divisionCount);
        AddSegments(pVertices, last, divisionCount);

        const StripePoint& end = pPoints[last];
        Float3 tangent;
        if (*pConnection == StripeConnection::Ring) {
            tangent = pPoints[0].position - end.position;
        } else {
            tangent = end.position - (last > 1 ? pPoints[last - 1].position : Float3{});
        }
        AddVertex(pVertices, end.position, end.width, tangent);
    }
    vertices.Flush();
}

template <typename Point>
void ParticleStripeList<Point>::WriteVertices(StripeVertex* pOut, const ParticleStripe<Point>& stripe) const {
    const auto point = [&](s32 index) -> const Point& {
        return stripe.pPoints[maxPointCount != 0 ? (stripe.firstPoint + index) % maxPointCount : stripe.firstPoint + index];
    };
    if (divisionCount == 0) {
        for (s32 i = 0; i < maxVertexCount; ++i) pOut[i] = MakeVertex(point(i));
        return;
    }

    const s32 step = divisionCount + 1;
    for (s32 i = 0; i < stripe.pointCount; ++i) {
        const StripeVertex begin = MakeVertex(point(i));
        pOut[i * step] = begin;
        if (i == stripe.pointCount - 1) return;

        const StripeVertex end = MakeVertex(point(i + 1));
        const Float3 before = i == 0 ? begin.position + begin.position - end.position : point(i - 1).position;
        const Float3 after =
            i == stripe.pointCount - 2 ? end.position + end.position - begin.position : point(i + 2).position;
        for (s32 division = 1; division <= divisionCount; ++division) {
            const f32 t = 1.0f / static_cast<f32>(step) * static_cast<f32>(division);
            StripeVertex vertex = LerpVertex(begin, end, t);
            vertex.position = CurveThrough(before, begin.position, end.position, after, t);
            pOut[i * step + division] = vertex;
        }
    }
}

template <typename Point>
void ParticleStripeList<Point>::Write(const TemporaryBuffer& vertices, s32 copy) const {
    vertices.GetBuffer().InvalidateMappedRange(0, vertices.GetTotalSize());
    u8* pMapped = vertices.Map(copy);
    for (u32 i = 0; i < stripeCount; ++i) {
        const u32 index = (firstStripe + i) % stripeCount;
        if (index == endStripe) break;
        const ParticleStripe<Point>& stripe = pStripes[index];
        if (stripe.isDrawn != 1) continue;

        auto* pHeader = reinterpret_cast<StripeHeader*>(pMapped + GetStripeSize() * index);
        WriteVertices(reinterpret_cast<StripeVertex*>(pHeader + 1), stripe);
        pHeader->unk00 = stripe.random;
        pHeader->unk10 = stripe.unk1c;
        pHeader->vertexCount = GetVertexCount(stripe.pointCount);
        pHeader->maxVertexCount = GetVertexCount(maxPointCount);
        pHeader->unk24 = stripe.lifespan;
        pHeader->unk28 = stripe.isDying;
        pHeader->unk2c = std::bit_cast<u32>(stripe.birthTime);
    }
    vertices.Flush();
}

template <typename Point>
void ParticleStripeList<Point>::Draw(void* pNvnCommands, const TemporaryBuffer& vertices, s32 copy, s8 slot, bool isCrossed) const {
    nn::gfx::CommandBuffer cmd(pNvnCommands);
    for (u32 i = 0; i < stripeCount; ++i) {
        const u32 index = (firstStripe + i) % stripeCount;
        if (index == endStripe) break;
        if (slot >= 0) {
            const u64 address = GetCopyAddress(vertices, copy) + GetStripeSize() * index;
            BindStorage(cmd, nn::gfx::ShaderStage_Vertex, slot, address, GetStripeSize());
            BindStorage(cmd, nn::gfx::ShaderStage_Pixel, slot, address, GetStripeSize());
        }
        const ParticleStripe<Point>& stripe = pStripes[index];
        const s32 count = GetVertexCount(stripe.pointCount);
        if (stripe.isDrawn != 1 || count <= 1) continue;
        // (crossed: the second stripe, and the two vertices between them)
        engine::CountVfx(engine::VfxCount::StripesDrawn);
        cmd.Draw(nn::gfx::PrimitiveTopology_TriangleStrip, isCrossed ? count * 4 + 2 : count * 2, 0, 1, 0);
    }
}

// (no after-draw: as the particle renderer's)
void StripeARenderer::Draw(nn::gfx::CommandBuffer* pCmd, RenderInfo& info) {
    if (!SetupDraw(pCmd, info)) return;
    nn::gfx::CommandBuffer cmd(pCmd->GetNativeCommandBuffer());
    const StripeAResource& resource = *pStripeResource;
    const s8 variation = resource.variationIndex[info.variation];
    const s8 vertexSlot = resource.vertexSlots.pItems[variation];
    const s8 drawBlockSlot = resource.drawBlockSlots.pItems[variation];
    if (vertexSlot >= 0) {
        BindStorage(cmd, nn::gfx::ShaderStage_Vertex, vertexSlot, GetCopyAddress(vertices, info.drawPass),
                    maxVertexCount * sizeof(Vertex));
    }
    const s32 stripeCount = *pOptionType == 1 ? 2 : 1;
    for (s32 i = 0; i < stripeCount; ++i) {
        constexpr u64 kDrawBlockSize = 0x10;
        if (drawBlockSlot >= 0) {
            BindStorage(cmd, nn::gfx::ShaderStage_Vertex, drawBlockSlot, GetCopyAddress(drawBlocks, i), kDrawBlockSize);
        }
        cmd.DrawArrays(nn::gfx::ToNvnPrimitive(nn::gfx::PrimitiveTopology_TriangleStrip), 0, vertexCount * 2);
    }
    AfterDraw(pCmd, info);
}

ParticleStripeList<StripeBPoint> StripeBRenderer::GetList() const {
    return {pStripes, stripeCount, firstStripe, endStripe, maxPointCount, maxVertexCount, *pDivisionCount};
}

ParticleStripeList<StripeCPoint> StripeCRenderer::GetList() const {
    return {pStripes, stripeCount, firstStripe, endStripe, maxPointCount, maxVertexCount, *pDivisionCount};
}

void StripeBRenderer::OnCopy(s32 copy) { GetList().Write(vertices, copy); }
void StripeCRenderer::OnCopy(s32 copy) { GetList().Write(vertices, copy); }

void StripeARenderer::OnFinalize(const ModuleDestroyInfo&) {
    if (vertices.IsValid()) vertices.Finalize();
    if (drawBlocks.IsValid()) drawBlocks.Finalize();
    if (isSourcePointsSetUp == 1) {
        isSourcePointsSetUp = 0;
        sourcePointCount = 0;
        sourcePointCapacity = 0;
        pSourcePoints = nullptr;
    }
    if (isPointsSetUp == 1) {
        isPointsSetUp = 0;
        usedPointCount = 0;
        pointCapacity = 0;
        pPoints = nullptr;
    }
    pStripeResource = nullptr;
}

namespace {

// The B and C stripes' end (f_812a0e20, f_812a69c0): the vertices finalized, the stripes and their points forgotten
template <class Point>
void FinalizeParticleStripes(TemporaryBuffer& vertices, ParticleStripe<Point>*& pStripes, u32& stripeCount,
                             s32& stripeCapacity, u8& isStripesSetUp) {
    if (vertices.IsValid()) vertices.Finalize();
    if (isStripesSetUp != 1) return;
    for (u32 i = 0; i < stripeCount; ++i) {
        ParticleStripe<Point>& stripe = pStripes[i];
        if (stripe.isPointsSetUp != 1) continue;
        stripe.isPointsSetUp = 0;
        stripe.pPoints = nullptr;
        stripe.pointArrayCount = 0;
        stripe.pointArrayCapacity = 0;
    }
    if (isStripesSetUp != 1) return;
    isStripesSetUp = 0;
    pStripes = nullptr;
    stripeCount = 0;
    stripeCapacity = 0;
}

}  // namespace

void StripeBRenderer::OnFinalize(const ModuleDestroyInfo&) {
    FinalizeParticleStripes(vertices, pStripes, stripeCount, stripeCapacity, isStripesSetUp);
}

void StripeCRenderer::OnFinalize(const ModuleDestroyInfo&) {
    FinalizeParticleStripes(vertices, pStripes, stripeCount, stripeCapacity, isStripesSetUp);
}

void StripeBRenderer::Draw(nn::gfx::CommandBuffer* pCmd, RenderInfo& info) {
    if (!SetupDraw(pCmd, info)) return;
    GetList().Draw(pCmd->GetNativeCommandBuffer(), vertices, info.drawPass, GetStripeSlot(*pStripeResource, info),
                   *pOptionType == 1);
    AfterDraw(pCmd, info);
}

void StripeCRenderer::Draw(nn::gfx::CommandBuffer* pCmd, RenderInfo& info) {
    if (!SetupDraw(pCmd, info)) return;
    GetList().Draw(pCmd->GetNativeCommandBuffer(), vertices, info.drawPass, GetStripeSlot(*pStripeResource, info),
                   *pOptionType == 1);
    AfterDraw(pCmd, info);
}

namespace {

template <typename Resource>
void BindStripe(const Resource& resource, nn::gfx::CommandBuffer* pEngineCmd, Renderer* pRenderer, RenderInfo& info) {
    const s8 variationIndex = resource.variationIndex[info.variation];
    if (variationIndex < 0) return;
    const VariationRecord& variation = resource.variations.pItems[variationIndex];
    BindProgram(pEngineCmd, pRenderer, variation.pShader, info);
    nn::gfx::CommandBuffer command = nn::gfx::CommandBuffer::Wrap(*pEngineCmd);
    nn::gfx::CommandBuffer* pCmd = &command;
    BindRenderState(pCmd, &resource.states.blendState, &resource.states.depthStencilState, &resource.states.rasterizerState);
    if (!BindViewBlock(pCmd, info, variation.viewSlots, resource.viewBlockAlignment)) return;
    BindSystemTextures(pCmd, info, variation.frameBufferSlots, variation.depthBufferSlots, variation.curlNoiseSlots);
    BindEmitterC14Buffers(pCmd, info, variation, info.drawPass);
    BindResourceTextures(pCmd, variation.textures, variation.textureSlots.pItems);
}

}  // namespace

void StripeAResource::Bind(nn::gfx::CommandBuffer* pCmd, Renderer* pRenderer, RenderInfo& info) const {
    BindStripe(*this, pCmd, pRenderer, info);
}

void StripeBResource::Bind(nn::gfx::CommandBuffer* pCmd, Renderer* pRenderer, RenderInfo& info) const {
    BindStripe(*this, pCmd, pRenderer, info);
}

// f_81297fd0: the renderer and its points in the emitter's memory (else 0x400 bytes from the sets' heap)
Renderer* StripeAResource::CreateRenderer(RendererCreateInfo& info) {
    void* pMemory = nullptr;
    if (info.pAllocator != nullptr) {
        const AlignedSize size = GetRendererSize();
        pMemory = info.pAllocator->Allocate(size.size, size.alignment);
    } else {
        pMemory = info.pContext->GetHostSetHeap()->Allocate(sizeof(StripeARenderer), 0x10);
    }
    if (pMemory == nullptr) return nullptr;
    std::memset(pMemory, 0, sizeof(StripeARenderer));
    StripeARenderer* pRenderer = std::construct_at(static_cast<StripeARenderer*>(pMemory));
    pRenderer->pStripeResource = this;
    return pRenderer->Init(*this, info) ? pRenderer : nullptr;
}

namespace {

template <typename T>
void TakeValue(const T** ppOut, const T* pCached, FindResult (Renderer::*find)(const T**, std::string_view),
               Renderer& renderer, std::string_view name) {
    if (pCached != nullptr) *ppOut = pCached;
    else (renderer.*find)(ppOut, name);
}

}  // namespace

bool StripeARenderer::OnStart(RendererStartInfo& info) {
    const StripeAResource& resource = *pStripeResource;
    TakeValue(&pCalculationType, resource.pCalculationType, &Renderer::FindInt, *this, "CalculationType");
    TakeValue(&pOptionType, resource.pOptionType, &Renderer::FindInt, *this, "OptionType");
    TakeValue(&pTexturingType, resource.pTexturingType, &Renderer::FindInt, *this, "TexturingType");
    TakeValue(&pDivisionCount, resource.pDivisionCount, &Renderer::FindInt, *this, "NumberOfDivisions");
    const s32* pConnectionType = reinterpret_cast<const s32*>(pConnection);
    TakeValue(&pConnectionType, resource.pConnectionType, &Renderer::FindInt, *this, "ConnectionType");
    pConnection = reinterpret_cast<const StripeConnection*>(pConnectionType);
    TakeValue(&pStartingPointAlpha, resource.pStartingPointAlpha, &Renderer::FindFloat, *this, "StartingPointAlpha");
    TakeValue(&pEndPointAlpha, resource.pEndPointAlpha, &Renderer::FindFloat, *this, "EndPointAlpha");
    TakeValue(&pScale, resource.pScale, &Renderer::FindFloat3, *this, "ParticleScaleBasic/ParticleScaleBaseValue");
    TakeValue(&pScaleRandomness, resource.pScaleRandomness, &Renderer::FindFloat3, *this,
              "ParticleScaleBasic/ParticleScaleRandomness");
    Emitter& emitter = *info.pEmitter;
    if (emitter.GetOwner()->pFollowType != nullptr) pFollowType = emitter.GetOwner()->pFollowType;
    else emitter.FindInt(&pFollowType, "ParticleFollowType/ParticleFollowType");

    const InitContext& context = *info.pContext;
    void* pPool = context.pGpuHeap->GetMemoryPool();
    const u32 poolType = context.pGpuHeap->GetMemoryPoolType();
    const nn::gfx::Device* pDevice = context.pDevice;
    const s32 bufferCount = info.pSystem->GetBufferCount();

    s32 count = emitter.GetParticleCapacity();
    particleCapacity = count;
    if (static_cast<u32>(*pConnectionType) - 1 < 2) ++count;
    count += (count - 1) * *pDivisionCount;
    maxVertexCount = static_cast<u32>(count);

    constexpr u32 kUsage = 0x40;
    const u64 vertexSize = static_cast<u64>(count) * sizeof(Vertex);
    const auto allocate = [&](u64 size, s32 copies) -> u8* {
        return static_cast<u8*>(info.pGpuAllocator->Allocate(CalcGpuBufferSize(pDevice, size, copies, kUsage),
                                                             GetGpuBufferAlignment(pDevice, kUsage)));
    };
    u8* pVertexMemory = allocate(vertexSize, bufferCount);
    if (pVertexMemory == nullptr) return false;
    vertices.Init(pDevice, pPool, poolType, info.gpuOffset + (pVertexMemory - info.pGpuMemory), vertexSize, bufferCount,
                  kUsage);
    u8* pBlockMemory = allocate(0x10, 2);
    if (pBlockMemory == nullptr) return false;
    drawBlocks.Init(pDevice, pPool, poolType, info.gpuOffset + (pBlockMemory - info.pGpuMemory), 0x10,
                    info.pSystem->GetBufferCount(), kUsage);
    if (!drawBlocks.IsValid()) return false;
    drawBlocks.GetBuffer().InvalidateMappedRange(0, drawBlocks.GetTotalSize());
    *reinterpret_cast<u32*>(drawBlocks.Map(0)) = 0;
    *reinterpret_cast<u32*>(drawBlocks.Map(1)) = 1;
    drawBlocks.Release();
    drawBlocks.Flush();
    if (!vertices.IsValid() || vertices.Map(0) == nullptr) return false;
    vertices.Release();

    // the points after the renderer
    LinearAllocator points;
    points.Init(reinterpret_cast<u8*>(this) + sizeof(StripeARenderer), pStripeResource->GetRendererSize().size - sizeof(StripeARenderer));
    const u64 pointBytes = static_cast<u64>(maxVertexCount) * sizeof(StripePoint);
    pPoints = static_cast<StripePoint*>(points.Allocate(pointBytes, 4));
    if (pPoints == nullptr) return false;
    usedPointCount = pointCapacity = static_cast<s32>(maxVertexCount);
    isPointsSetUp = 1;
    isPointsFreeNeeded = 0;
    pSourcePoints = static_cast<StripePoint*>(points.Allocate(pointBytes, 4));
    if (pSourcePoints == nullptr) return false;
    sourcePointCount = maxVertexCount;
    sourcePointCapacity = static_cast<s32>(maxVertexCount);
    isSourcePointsSetUp = 1;
    isSourcePointsFreeNeeded = 0;
    for (u32 i = 0; i < sourcePointCount; ++i) pSourcePoints[i].sortKey = -1.0f;
    return true;
}

void StripeARenderer::OnCalc(f32, RendererCalcInfo& info) {
    const Emitter& emitter = *info.pEmitter;
    const Float3& scale = emitter.GetScale();
    const Float3 rotate = emitter.CalcRotate();
    constexpr f32 kDegreesToRadians = 0.017453292f;
    Float3 sin, cos;
    nn::util::VectorSinCosEst(&sin, &cos, {rotate.x * kDegreesToRadians, rotate.y * kDegreesToRadians,
                                           rotate.z * kDegreesToRadians});
    const f32 sx = sin.x, sy = sin.y, sz = sin.z, cx = cos.x, cy = cos.y, cz = cos.z;
    // (each product and sum rounded; the engine's a - b is a + b * -1, and its zero terms keep the signs of zeros)
    frameMatrix[0] = {(cy * cz) * scale.x, (cy * sz) * scale.x, (sy * -1.0f) * scale.x, 0.0f};
    frameMatrix[1] = {((sy * cz) * sx + (sz * cx) * -1.0f) * scale.y, ((sy * sz) * sx + (cz * cx) * 1.0f) * scale.y,
                      ((cy * 1.0f) * sx + (0.0f * cx) * 0.0f) * scale.y, 0.0f};
    frameMatrix[2] = {((sy * cz) * cx + (sz * sx) * 1.0f) * scale.z, ((sy * sz) * cx + (cz * sx) * -1.0f) * scale.z,
                      ((cy * 1.0f) * cx + (0.0f * sx) * 0.0f) * scale.z, 0.0f};
    const Float3 translate = emitter.CalcTranslate();
    frameMatrix[3] = {translate.x, translate.y, translate.z, 0.0f};
    normal = {frameMatrix[1].x, frameMatrix[1].y, frameMatrix[1].z};
    reserved3ac[0] = reserved3ac[1] = reserved3ac[2] = reserved3ac[3] = 0;
    const nn::util::MatrixColumnMajor4x3f set = info.pEmitterSet->GetMatrix();
    for (s32 i = 0; i < 4; ++i) setMatrix[i] = set.c[i];
    emitterPosition = emitter.CalcTranslate();
}

void StripeARenderer::OnPostCalc(f32, RendererPostCalcInfo& info) {
    const Emitter& emitter = *info.pEmitter;
    const EmitterCalcType type = emitter.GetCalcType();
    const bool isKnown = type == EmitterCalcType_Cpu || type == EmitterCalcType_Compute || type == EmitterCalcType_Gpu;
    pointCount = isKnown ? emitter.GetLiveCount() : 0;
}

bool StripeARenderer::OnParticleInit(ParticleAccessor& particle, ParticleInitInfo& info) {
    StripePoint& point = pSourcePoints[particle.index];
    point.sortKey = particle.pLifeSlot->birthTime + static_cast<f32>(particle.pLifeSlot->lifespan);
    const f32 random = nn::util::math::fma(particle.pCpuSlot->random0, pScaleRandomness->x / -100.0f, 1.0f);
    point.width = pScale->x * random * info.pEmitterSet->GetAxisLengths().x;
    return true;
}

nn::util::MatrixColumnMajor4x3f StripeARenderer::CalcPointMatrix(const ParticleAccessor& particle,
                                                                 const ParticleCalcInfo& info) const {
    using nn::util::Float4;
    const auto madd = [](const Float4& a, f32 s, const Float4& acc) {
        return Float4{nn::util::math::fma(a.x, s, acc.x), nn::util::math::fma(a.y, s, acc.y), nn::util::math::fma(a.z, s, acc.z), nn::util::math::fma(a.w, s, acc.w)};
    };
    const auto mul = [](const Float4& a, f32 s) { return Float4{a.x * s, a.y * s, a.z * s, a.w * s}; };
    nn::util::MatrixColumnMajor4x3f out;
    const s32 followType = *pFollowType;
    if (followType == 0) {
        const Float4* W = setMatrix;
        const Float4* L = frameMatrix;
        Float4 w3 = W[3];
        Float4 t = madd(W[2], L[3].z, madd(W[1], L[3].y, mul(W[0], L[3].x)));
        out.c[3] = {t.x + w3.x, t.y + w3.y, t.z + w3.z, 0.0f};
        w3.w = 1.0f;
        for (s32 j = 0; j < 3; ++j) {
            Float4 c = madd(W[2], L[j].z, madd(W[1], L[j].y, mul(W[0], L[j].x)));
            c = madd(w3, L[j].w, c);
            c.w = 0.0f;
            out.c[j] = c;
        }
        return out;
    }
    // the rows the particle kept
    const Emitter& emitter = *info.pEmitter;
    const ParticleAttributeBuffer& attributes = *particle.pAttributes;
    const u8* pRecord = attributes.pData + attributes.stride * static_cast<s64>(particle.index);
    const auto row = [&](const ParticleAttributeRef& attr) {
        return *reinterpret_cast<const Float4*>(pRecord + attr.offset);
    };
    Float4 r0 = row(emitter.GetEmitterMatrixRow0Attribute());
    Float4 r1 = row(emitter.GetEmitterMatrixRow1Attribute());
    Float4 r2 = row(emitter.GetEmitterMatrixRow2Attribute());
    if (followType == 2) {
        const Float4& t = frameMatrix[3];
        const Float4 p = madd(setMatrix[2], t.z, madd(setMatrix[1], t.y, mul(setMatrix[0], t.x)));
        r0.w = setMatrix[3].x + p.x;
        r1.w = setMatrix[3].y + p.y;
        r2.w = setMatrix[3].z + p.z;
    } else if (followType != 1) {
        nn::util::MatrixIdentity(&out);
        return out;
    }
    out.c[0] = {r0.x, r1.x, r2.x, 0.0f};
    out.c[1] = {r0.y, r1.y, r2.y, 0.0f};
    out.c[2] = {r0.z, r1.z, r2.z, 0.0f};
    out.c[3] = {r0.w, r1.w, r2.w, 0.0f};
    return out;
}

void StripeARenderer::OnParticleCalc(f32, ParticleAccessor& particle, ParticleCalcInfo& info) {
    const Float3 p = particle.pCpuSlot->position;
    const nn::util::MatrixColumnMajor4x3f m = CalcPointMatrix(particle, info);
    StripePoint& point = pSourcePoints[particle.index];
    point.position.x = m.c[3].x + nn::util::math::fma(m.c[2].x, p.z, nn::util::math::fma(m.c[1].x, p.y, m.c[0].x * p.x));
    point.position.y = m.c[3].y + nn::util::math::fma(m.c[2].y, p.z, nn::util::math::fma(m.c[1].y, p.y, m.c[0].y * p.x));
    point.position.z = m.c[3].z + nn::util::math::fma(m.c[2].z, p.z, nn::util::math::fma(m.c[1].z, p.y, m.c[0].z * p.x));
}


namespace {

template <typename T>
void TakeStripeValue(const T** ppOut, const T* pCached, FindResult (Renderer::*find)(const T**, std::string_view),
                     Renderer& renderer, std::string_view name) {
    if (pCached != nullptr) *ppOut = pCached;
    else (renderer.*find)(ppOut, name);
}

template <typename R, typename Res>
Renderer* CreateStripeRenderer(Res& resource, RendererCreateInfo& info) {
    void* pMemory = nullptr;
    if (info.pAllocator != nullptr) {
        const AlignedSize size = resource.GetRendererSize();
        pMemory = info.pAllocator->Allocate(size.size, size.alignment);
    } else {
        pMemory = info.pContext->GetHostSetHeap()->Allocate(sizeof(R), 0x10);
    }
    if (pMemory == nullptr) return nullptr;
    std::memset(pMemory, 0, sizeof(R));
    R* pRenderer = std::construct_at(static_cast<R*>(pMemory));
    pRenderer->pStripeResource = &resource;
    return pRenderer->Init(resource, info) ? pRenderer : nullptr;
}

// The identity the engine starts the last matrix with (its last column 0)
constexpr nn::util::Float4 kIdentity4x3[4] = {{1.0f, 0.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f, 0.0f},
                                              {0.0f, 0.0f, 1.0f, 0.0f}, {0.0f, 0.0f, 0.0f, 0.0f}};

// f_812a1770 / f_812a71e0
template <typename R>
bool InitParticleStripe(R& renderer, const ParticleAccessor& particle, const ParticleInitInfo& info) {
    const ParticleCpuSlot& cpu = *particle.pCpuSlot;
    const nn::util::Float3& scale = *renderer.pScale;
    const nn::util::Float3& percent = *renderer.pScaleRandomness;
    constexpr f32 kEpsilon = 1.1920929e-07f;
    const bool isUniform = nn::util::math::fabs(percent.x - percent.y) < kEpsilon && nn::util::math::fabs(percent.x - percent.z) < kEpsilon;
    auto& stripe = renderer.pStripes[renderer.endStripe];
    stripe.isDrawn = 1;
    stripe.isDying = 0;
    stripe.particleIndex = particle.index;
    stripe.lifespan = static_cast<u32>(particle.pLifeSlot->lifespan);
    stripe.random = {cpu.random0, cpu.random1, cpu.random2, cpu.random3};
    stripe.pointCount = 0;
    stripe.firstPoint = 0;
    stripe.nextPoint = 0;
    stripe.unk1c = {scale.x * nn::util::math::fma(-cpu.random0, percent.x / 100.0f, 1.0f),
                    scale.y * nn::util::math::fma(-(isUniform ? cpu.random0 : cpu.random1), percent.y / 100.0f, 1.0f),
                    scale.z * nn::util::math::fma(-(isUniform ? cpu.random0 : cpu.random2), percent.z / 100.0f, 1.0f)};
    stripe.birthTime = info.pEmitter->GetTime();
    renderer.endStripe = renderer.endStripe + 1 < renderer.stripeCount ? renderer.endStripe + 1 : 0;
    return true;
}

// f_812a3d60 / f_812a8760: no stripe drawn any more
template <typename R>
bool AreStripesFinished(const R& renderer) {
    const u32 count = renderer.stripeCount;
    if (count == 0) return true;
    u32 index = renderer.firstStripe;
    u8 isDrawn = 0;
    for (u32 left = count; left != 0; --left, ++index) {
        isDrawn = renderer.pStripes[index % count].isDrawn;
        if ((isDrawn & 1) != 0) break;
    }
    return (isDrawn ^ 1) != 0;
}

// f_812a4600 / f_812a8fa0
template <typename R>
void RestartStripes(R& renderer) {
    for (u32 i = 0; i < renderer.stripeCount; ++i) {
        renderer.pStripes[i].isDrawn = 0;
        renderer.pStripes[i].isDying = 0;
        renderer.pStripes[i].pointCount = 0;
    }
    renderer.firstStripe = 0;
    renderer.endStripe = 0;
    for (s32 i = 0; i < 4; ++i) renderer.lastMatrix[i] = kIdentity4x3[i];
}

}  // namespace

// f_812a1020 / f_812a6bc0 after their values: the vertex buffer and the stripes with their points after the renderer
template <typename R>
bool StartParticleStripes(R& renderer, RendererStartInfo& info, std::string_view bufferName, bool shortenToLifespan) {
    Emitter& emitter = *info.pEmitter;
    if (emitter.GetOwner()->pFollowType != nullptr) renderer.pFollowType = emitter.GetOwner()->pFollowType;
    else emitter.FindInt(&renderer.pFollowType, "ParticleFollowType/ParticleFollowType");

    const EmitterOwner& owner = *emitter.GetOwner();
    const s32 lifespan = owner.particleLifespan;
    if (shortenToLifespan) renderer.maxPointCount = nn::util::Min(renderer.maxPointCount, lifespan);
    const s32 count = owner.CalcParticleCapacity(renderer.maxPointCount + lifespan);
    renderer.particleStripeCount = count;
    const s32 length = renderer.maxPointCount;
    renderer.maxVertexCount = length + (length - 1) * *renderer.pDivisionCount;

    const InitContext& context = *info.pContext;
    const nn::gfx::Device* pDevice = context.pDevice;
    const s32 bufferCount = info.pSystem->GetBufferCount();
    constexpr u32 kUsage = 0x40;
    const u64 size = static_cast<u64>((static_cast<s64>(renderer.maxVertexCount) * 0x30 + 0x30) * count);
    u8* pMemory = static_cast<u8*>(info.pGpuAllocator->Allocate(CalcGpuBufferSize(pDevice, size, bufferCount, kUsage),
                                                                GetGpuBufferAlignment(pDevice, kUsage)));
    if (pMemory == nullptr) return false;
    renderer.vertices.Init(pDevice, context.pGpuHeap->GetMemoryPool(), context.pGpuHeap->GetMemoryPoolType(),
                           info.gpuOffset + (pMemory - info.pGpuMemory), size, bufferCount, kUsage);
    if (!renderer.vertices.IsValid() || renderer.vertices.Map(0) == nullptr) return false;
    renderer.vertices.Release();

    using Stripe = std::remove_pointer_t<decltype(renderer.pStripes)>;
    using Point = std::remove_pointer_t<decltype(Stripe::pPoints)>;
    LinearAllocator allocator;
    allocator.Init(reinterpret_cast<u8*>(&renderer) + sizeof(R),
                   renderer.pStripeResource->GetRendererSize().size - sizeof(R));
    auto* pStripes = static_cast<Stripe*>(allocator.Allocate(static_cast<u64>(count) * sizeof(Stripe), 8));
    if (pStripes == nullptr) return false;
    renderer.pStripes = pStripes;
    renderer.stripeCount = static_cast<u32>(count);
    renderer.stripeCapacity = count;
    for (s32 i = 0; i < count; ++i) {
        std::construct_at(&pStripes[i]);
        pStripes[i].firstPoint = -1;
        pStripes[i].nextPoint = -1;
    }
    renderer.isStripesSetUp = 1;
    renderer.isStripesFreeNeeded = 0;
    for (s32 i = 0; i < count; ++i) {
        auto* pPoints = static_cast<Point*>(allocator.Allocate(static_cast<u64>(length) * sizeof(Point), 4));
        if (pPoints == nullptr) return false;
        pStripes[i].pPoints = pPoints;
        pStripes[i].pointArrayCount = length;
        pStripes[i].pointArrayCapacity = length;
        pStripes[i].isPointsSetUp = 1;
        pStripes[i].isPointsFreeNeeded = 0;
    }
    return true;
}

Renderer* StripeB2Resource::CreateRenderer(RendererCreateInfo& info) {   // f_812a0490
    return CreateStripeRenderer<StripeBRenderer>(*this, info);
}

Renderer* StripeCResource::CreateRenderer(RendererCreateInfo& info) {   // f_812a6050
    return CreateStripeRenderer<StripeCRenderer>(*this, info);
}

bool StripeBRenderer::OnStart(RendererStartInfo& info) {
    const auto& resource = static_cast<const StripeB2Resource&>(*pStripeResource);
    TakeStripeValue(&pCalculationType, resource.pCalculationType, &Renderer::FindInt, *this, "CalculationType");
    TakeStripeValue(&pIsPerfectlyFollowEmitterEnabled, resource.pIsPerfectlyFollowEmitterEnabled, &Renderer::FindBool,
                    *this, "IsPerfectlyFollowEmitterEnabled");
    TakeStripeValue(&pOptionType, resource.pOptionType, &Renderer::FindInt, *this, "OptionType");
    TakeStripeValue(&pDivisionCount, resource.pDivisionCount, &Renderer::FindInt, *this, "NumberOfDivisions");
    TakeStripeValue(&pInitialRateOfHistory, resource.pInitialRateOfHistory, &Renderer::FindFloat, *this,
                    "InitialRateOfHistory");
    TakeStripeValue(&pHistoryChangePeriod, resource.pHistoryChangePeriod, &Renderer::FindFloat3, *this,
                    "HistoryChangePeriod");
    TakeStripeValue(&pDirectionChangeRatio, resource.pDirectionChangeRatio, &Renderer::FindFloat, *this,
                    "DirectionChangeRatio");
    TakeStripeValue(&pHistoryAcceleration, resource.pHistoryAcceleration, &Renderer::FindFloat3, *this,
                    "HistoryAcceleration");
    TakeStripeValue(&pHistoryAirResistance, resource.pHistoryAirResistance, &Renderer::FindFloat, *this,
                    "HistoryAirResistance");
    const s32* pLength = nullptr;
    TakeStripeValue(&pLength, resource.pStripeLength, &Renderer::FindInt, *this, "StripeLength");
    maxPointCount = *pLength;
    TakeStripeValue(&pScale, resource.pScale, &Renderer::FindFloat3, *this, "ParticleScaleBasic/ParticleScaleBaseValue");
    TakeStripeValue(&pScaleRandomness, resource.pScaleRandomness, &Renderer::FindFloat3, *this,
                    "ParticleScaleBasic/ParticleScaleRandomness");
    return StartParticleStripes(*this, info, "RendererModuleHistoricalStripe2V0", false);
}

bool StripeCRenderer::OnStart(RendererStartInfo& info) {
    const auto& resource = static_cast<const StripeCResource&>(*pStripeResource);
    TakeStripeValue(&pCalculationType, resource.pCalculationType, &Renderer::FindInt, *this, "CalculationType");
    TakeStripeValue(&pIsPerfectlyFollowEmitterEnabled, resource.pIsPerfectlyFollowEmitterEnabled, &Renderer::FindBool,
                    *this, "IsPerfectlyFollowEmitterEnabled");
    TakeStripeValue(&pOptionType, resource.pOptionType, &Renderer::FindInt, *this, "OptionType");
    TakeStripeValue(&pDivisionCount, resource.pDivisionCount, &Renderer::FindInt, *this, "NumberOfDivisions");
    const s32* pLength = nullptr;
    TakeStripeValue(&pLength, resource.pStripeLength, &Renderer::FindInt, *this, "StripeLength");
    maxPointCount = *pLength;
    TakeStripeValue(&pScale, resource.pScale, &Renderer::FindFloat3, *this, "ParticleScaleBasic/ParticleScaleBaseValue");
    TakeStripeValue(&pScaleRandomness, resource.pScaleRandomness, &Renderer::FindFloat3, *this,
                    "ParticleScaleBasic/ParticleScaleRandomness");
    return StartParticleStripes(*this, info, "RendererModuleHistoricalStripe1V0", true);
}

bool StripeBRenderer::OnParticleInit(ParticleAccessor& particle, ParticleInitInfo& info) {
    return InitParticleStripe(*this, particle, info);
}
bool StripeCRenderer::OnParticleInit(ParticleAccessor& particle, ParticleInitInfo& info) {
    return InitParticleStripe(*this, particle, info);
}
bool StripeBRenderer::OnFinishCheck(RendererPostCalcInfo&) { return AreStripesFinished(*this); }
bool StripeCRenderer::OnFinishCheck(RendererPostCalcInfo&) { return AreStripesFinished(*this); }
void StripeBRenderer::OnRestart(RendererCalcInfo&) { RestartStripes(*this); }
void StripeCRenderer::OnRestart(RendererCalcInfo&) { RestartStripes(*this); }

// The history stripes' frame (B: f_812a1880, C: f_812a72e0): each live particle adds a point, a dead one's points go
namespace {

using nn::util::Float4;
using Matrix = nn::util::MatrixColumnMajor4x3f;

constexpr f32 kDegreesToRadians = 0.017453292f;   // 0x3c8efa35
constexpr f32 kTwoPi = 6.2831855f;                // 0x40c90fdb
constexpr f32 kStripeEpsilon = 1e-6f;             // 0x358637bd
constexpr f32 kFullFrame = 0.99999899f;           // 0x3f7fffef: a frame boundary was crossed
constexpr f32 kHalfSqrt2 = 0.70710677f;           // 0x3f3504f3
constexpr Float3 kAxisY{0.0f, 1.0f, 0.0f};
constexpr Float3 kAxisX{1.0f, 0.0f, 0.0f};

// i % n as the engine's divide leaves it when n is 0
s32 WrapIndex(s32 i, s32 n) { return n != 0 ? i % n : i; }

Float3 Cross(const Float3& a, const Float3& b) {
    return {nn::util::math::fma(-a.z, b.y, a.y * b.z), nn::util::math::fma(-a.x, b.z, a.z * b.x), nn::util::math::fma(-a.y, b.x, a.x * b.y)};
}

Float3 Negate(const Float3& v) { return {-v.x, -v.y, -v.z}; }


Float4 Mul(const Float4& a, f32 s) { return {a.x * s, a.y * s, a.z * s, a.w * s}; }
Float4 MulAdd(const Float4& a, f32 s, const Float4& acc) {
    return {nn::util::math::fma(a.x, s, acc.x), nn::util::math::fma(a.y, s, acc.y), nn::util::math::fma(a.z, s, acc.z), nn::util::math::fma(a.w, s, acc.w)};
}
Float4 Add(const Float4& a, const Float4& b) { return {a.x + b.x, a.y + b.y, a.z + b.z, a.w + b.w}; }
Float4 Sub(const Float4& a, const Float4& b) { return {a.x - b.x, a.y - b.y, a.z - b.z, a.w - b.w}; }
// W.X*v.x + W.Y*v.y + W.Z*v.z, the last two fused
Float4 Transform(const Matrix& m, const Float3& v) { return MulAdd(m.c[2], v.z, MulAdd(m.c[1], v.y, Mul(m.c[0], v.x))); }
Float3 Xyz(const Float4& v) { return {v.x, v.y, v.z}; }

// The emitter's matrix in its set's: scale, then the rotation X, Y, Z, then the translation (f_812a1880, twice). The
// point form (f_812a2440 mode 0) adds the set's translation times each column's w and clears every w
Matrix CalcEmitterMatrix(const Emitter& emitter, const Matrix& set, bool isPointForm) {
    const Float3& scale = emitter.GetScale();
    const Float3 rotate = emitter.CalcRotate();
    const Float3 translate = emitter.CalcTranslate();
    Float3 sin, cos;
    nn::util::VectorSinCosEst(&sin, &cos, {rotate.x * kDegreesToRadians, rotate.y * kDegreesToRadians,
                                           rotate.z * kDegreesToRadians});
    const f32 sx = sin.x, sy = sin.y, sz = sin.z, cx = cos.x, cy = cos.y, cz = cos.z;
    const Float4 local[3] = {
        {(cy * cz) * scale.x, (cy * sz) * scale.x, (sy * -1.0f) * scale.x, 0.0f},
        {((sy * cz) * sx + (sz * cx) * -1.0f) * scale.y, ((sy * sz) * sx + (cz * cx) * 1.0f) * scale.y,
         ((cy * 1.0f) * sx + (0.0f * cx) * 0.0f) * scale.y, 0.0f},
        {((sy * cz) * cx + (sz * sx) * 1.0f) * scale.z, ((sy * sz) * cx + (cz * sx) * -1.0f) * scale.z,
         ((cy * 1.0f) * cx + (0.0f * sx) * 0.0f) * scale.z, 0.0f},
    };
    Matrix out;
    for (s32 j = 0; j < 3; ++j) {
        out.c[j] = MulAdd(set.c[2], local[j].z, MulAdd(set.c[1], local[j].y, Mul(set.c[0], local[j].x)));
    }
    out.c[3] = Add(Transform(set, translate), set.c[3]);
    if (isPointForm) {
        Float4 setTranslate = set.c[3];
        setTranslate.w = 1.0f;
        for (s32 j = 0; j < 3; ++j) out.c[j] = MulAdd(setTranslate, local[j].w, out.c[j]);
        for (Float4& column : out.c) column.w = 0.0f;
    }
    return out;
}

// The matrix a particle's new point goes through (B f_812a2440, C f_812a7bf0): the emitter's now (follow type 0), or
// the rows the particle kept (1, 2: with the emitter's translation now)
Matrix CalcStripePointMatrix(s32 followType, const RendererPostCalcInfo& info, s32 slot) {
    const Emitter& emitter = *info.pEmitter;
    const Matrix set = info.pEmitterSet->GetMatrix();
    if (followType == 0) return CalcEmitterMatrix(emitter, set, true);
    Matrix out;
    if (followType != 1 && followType != 2) {
        nn::util::MatrixIdentity(&out);
        return out;
    }
    const ParticleAttributeBuffer& attributes = *info.pAttributes;
    const u8* pRecord = attributes.pData + attributes.stride * static_cast<u64>(static_cast<s64>(slot));
    const auto row = [&](const ParticleAttributeRef& ref) { return *reinterpret_cast<const Float4*>(pRecord + ref.offset); };
    Float4 r0 = row(emitter.GetEmitterMatrixRow0Attribute());
    Float4 r1 = row(emitter.GetEmitterMatrixRow1Attribute());
    Float4 r2 = row(emitter.GetEmitterMatrixRow2Attribute());
    if (followType == 2) {
        const Float4 t = Add(Transform(set, emitter.CalcTranslate()), set.c[3]);
        r0.w = t.x;
        r1.w = t.y;
        r2.w = t.z;
    }
    out.c[0] = {r0.x, r1.x, r2.x, 0.0f};
    out.c[1] = {r0.y, r1.y, r2.y, 0.0f};
    out.c[2] = {r0.z, r1.z, r2.z, 0.0f};
    out.c[3] = {r0.w, r1.w, r2.w, 0.0f};
    return out;
}

// A particle's values as the stripes read them: its lifespan, and a vector through its source
u32 ReadParticleLifespan(const Emitter& emitter, const ParticleAttributeRef& ref, s32 slot) {
    if (ref.source == ParticleAttributeSource_Lifespan) return static_cast<u32>(emitter.GetLifeSlots()[slot].lifespan);
    const ParticleAttributeBuffer& buffer = emitter.GetAttributeBuffer();
    return *reinterpret_cast<const u32*>(buffer.pData + buffer.stride * static_cast<u64>(static_cast<s64>(slot)) + ref.offset);
}

Float3 ReadParticleVector(const Emitter& emitter, const ParticleAttributeRef& ref, s32 slot) {
    const ParticleCpuSlot* pCpu = emitter.GetCpuSlots();
    switch (ref.source) {
    case ParticleAttributeSource_CpuSlot28: return pCpu[slot].lastDelta;
    case ParticleAttributeSource_CpuSlot0c: return pCpu[slot].velocity;
    case ParticleAttributeSource_CpuSlot00: return pCpu[slot].position;
    default: break;
    }
    const ParticleAttributeBuffer& buffer = emitter.GetAttributeBuffer();
    return *reinterpret_cast<const Float3*>(buffer.pData + buffer.stride * static_cast<u64>(static_cast<s64>(slot)) + ref.offset);
}

// A second direction across d when the usual one fails: d turned a quarter about X (about Y when d lies along X)
//
Float3 CalcFallbackDirection(const Float3& d) {
    constexpr f32 s = kHalfSqrt2;
    const bool isAlongX = nn::util::math::fabs(d.y) < kStripeEpsilon && nn::util::math::fabs(d.z) < kStripeEpsilon;
    const Float4 q = isAlongX ? Float4{-0.0f, -s, -0.0f, s} : Float4{-s, -0.0f, -0.0f, s};
    const Float4 q2 = isAlongX ? Float4{0.0f, s, 0.0f, s} : Float4{s, 0.0f, 0.0f, s};
    const f32 dw = 0.0f;
    Float4 p;
    p.x = nn::util::math::fma(q.y, -d.z, (dw * q.x + d.x * q.w) + d.y * q.z);
    p.y = nn::util::math::fma(q.z, -d.x, (dw * q.y + d.y * q.w) + d.z * q.x);
    p.z = nn::util::math::fma(q.x, -d.y, (dw * q.z + d.z * q.w) + d.x * q.y);
    p.w = nn::util::math::fma(q.z, -d.z, (dw * q.w - d.x * q.x) - d.y * q.y);
    Float3 r;
    r.x = nn::util::math::fma(-p.y, q2.z, (q2.w * p.x + q2.x * p.w) + q2.y * p.z);
    r.y = nn::util::math::fma(-p.z, q2.x, (q2.w * p.y + q2.y * p.w) + q2.z * p.x);
    r.z = nn::util::math::fma(-p.x, q2.y, (q2.w * p.z + q2.z * p.w) + q2.x * p.y);
    return NormalizeEst(r);
}

// d normalized, or the newest point's / the up axis when it is too short (the writers' first steps)
template <typename Stripe>
Float3 PrepareDirection(const Stripe& stripe, const Float3& up, Float3 d, s32 calculationType) {
    const s32 count = stripe.pointCount;
    if (count >= 2 && CalcLengthSquared(d) < kStripeEpsilon) {
        d = stripe.pPoints[(stripe.nextPoint != 0 ? stripe.nextPoint : count) - 1].direction;
    }
    if (CalcLengthSquared(d) < kStripeEpsilon && calculationType != 3) d = up;
    return NormalizeEst(d);
}

template <typename Stripe>
auto& GetFirstWrittenPoint(Stripe& stripe) {
    return stripe.pPoints[stripe.nextPoint != 0 ? stripe.nextPoint - 1 : 0];
}

// f_812a31a0: calculation type 3, the stripe bends by its history
void WriteDirectionsB3(const StripeBRenderer& renderer, ParticleStripe<StripeBPoint>& stripe, const Float3& d, u32 lifespan,
                       Float3* pOutA, Float3* pOutB) {
    const s32 count = stripe.pointCount;
    const auto alongY = [&](const Float3& direction) {
        *pOutA = NormalizeEst(direction);
        const Float3 across = Cross(*pOutA, kAxisY);
        *pOutB = CalcLengthSquared(across) == 0.0f ? kAxisX : NormalizeEst(across);
    };
    if (count == 0) {
        const Float3 a = d + *renderer.pHistoryAcceleration * static_cast<f32>(static_cast<s32>(lifespan));
        if (CalcLengthSquared(a) < kStripeEpsilon) {
            *pOutA = kAxisY;
            *pOutB = kAxisX;
        } else {
            alongY(a);
        }
    } else {
        const StripeBPoint& newest = stripe.pPoints[(stripe.nextPoint != 0 ? stripe.nextPoint : count) - 1];
        if (!(CalcLengthSquared(d) < kStripeEpsilon)) {
            const Float3 e = NormalizeEst(Cross(newest.secondDirection, newest.direction));
            *pOutB = NormalizeEst(Cross(d, e));
            *pOutA = d;
        } else if (!(CalcLengthSquared(newest.velocity) < kStripeEpsilon)) {
            alongY(newest.velocity);
        } else {
            *pOutA = newest.direction;
            *pOutB = newest.secondDirection;
        }
    }
    if (count == 1) {
        StripeBPoint& first = GetFirstWrittenPoint(stripe);
        first.direction = *pOutA;
        first.secondDirection = *pOutB;
    }
}

// f_812a35d0: a new point's two directions
void WriteDirectionsB(const StripeBRenderer& renderer, ParticleStripe<StripeBPoint>& stripe, const Float3& up, const Float3& move,
                      u32 lifespan, Float3* pOutA, Float3* pOutB) {
    const s32 type = *renderer.pCalculationType;
    const Float3 d = PrepareDirection(stripe, up, move, type);
    switch (type) {
    case 0:
        if (stripe.pointCount == 1) GetFirstWrittenPoint(stripe).direction = d;
        *pOutA = d;
        return;
    case 1: {
        *pOutA = d;
        const Float3 n = NormalizeEst(Cross(d, up));
        const f32 nLength = CalcLengthSquared(n);
        *pOutB = !(nLength < kStripeEpsilon) && !(CalcLengthSquared(Cross(n, d)) < kStripeEpsilon) ? NormalizeEst(n, nLength)
                                                                                     : CalcFallbackDirection(d);
        return;
    }
    case 2: {
        *pOutA = d;
        const Float3 down = Negate(up);
        *pOutB = !(CalcLengthSquared(up) < kStripeEpsilon) && !(CalcLengthSquared(Cross(down, d)) < kStripeEpsilon) ? NormalizeEst(down)
                                                                                       : CalcFallbackDirection(d);
        return;
    }
    case 3: WriteDirectionsB3(renderer, stripe, d, lifespan, pOutA, pOutB); return;
    default: return;
    }
}

// f_812a8280: C's, with no history
void WriteDirectionsC(const StripeCRenderer& renderer, ParticleStripe<StripeCPoint>& stripe, const Float3& up, const Float3& move,
                      Float3* pOutA, Float3* pOutB) {
    const s32 type = *renderer.pCalculationType;
    const Float3 d = PrepareDirection(stripe, up, move, type);
    *pOutA = d;
    if (type != 1 && type != 2) {
        if (type == 0 && stripe.pointCount == 1) GetFirstWrittenPoint(stripe).direction = d;
        *pOutB = {0.0f, 0.0f, 0.0f};
        return;
    }
    const Float3 n = type == 1 ? NormalizeEst(Cross(d, up)) : NormalizeEst(Negate(up), CalcLengthSquared(up));
    const f32 nLength = CalcLengthSquared(n);
    *pOutB = !(nLength < kStripeEpsilon) && !(CalcLengthSquared(Cross(n, d)) < kStripeEpsilon) ? NormalizeEst(n, nLength)
                                                                                 : CalcFallbackDirection(d);
}

// Whether the emitter's time crossed a frame boundary in this step
bool IsFrameCrossed(f32 step, f32 age) { return !(nn::util::math::floor(step + age) - nn::util::math::floor(age) < kFullFrame); }

// The tail of the appends: the ring moves on, and points older than the stripe's length go
template <typename Stripe>
void AdvancePoints(Stripe& stripe, s32 length, f32 time) {
    const s32 write = stripe.nextPoint;
    const s32 count = stripe.pointCount;
    s32 newCount = nn::util::Min((count > -1 ? count : -1) + 1, length);
    stripe.nextPoint = write + 1 >= length ? 0 : write + 1;
    stripe.pointCount = newCount;
    while (newCount >= 1) {
        s32 first = stripe.firstPoint;
        const f32 birth = stripe.pPoints[first].birthTime;
        const f32 age = time - birth;
        if (birth >= 0.0f && age >= 0.0f && age < static_cast<f32>(length)) break;
        first = first + 1 >= length ? 0 : first + 1;
        stripe.firstPoint = first;
        stripe.pointCount = --newCount;
    }
    if (newCount >= length) stripe.firstPoint = stripe.nextPoint;
}

// The newest point's place and direction: through M, plus how far the emitter moved this frame
void PlacePoint(bool isFollowing, const Matrix& m, const Float4* pDelta, const Float3& p, const Float3& direction,
                Float3* pPosition, Float3* pDirection) {
    if (isFollowing) {
        *pPosition = p;
        *pDirection = direction;
        return;
    }
    *pPosition = Xyz(Add(m.c[3], Transform(m, p)));
    const Matrix delta{{pDelta[0], pDelta[1], pDelta[2], pDelta[3]}};
    *pDirection = Xyz(Add(Transform(m, direction), Add(Transform(delta, p), delta.c[3])));
}

// The up axis of a new point: Y, or M's second column
Float3 CalcUp(bool isFollowing, const Matrix& m) {
    if (isFollowing) return kAxisY;
    const auto lane = [&](f32 x, f32 y, f32 z) { return nn::util::math::fma(0.0f, z, y + x * 0.0f) + 0.0f; };
    return {lane(m.c[0].x, m.c[1].x, m.c[2].x), lane(m.c[0].y, m.c[1].y, m.c[2].y), lane(m.c[0].z, m.c[1].z, m.c[2].z)};
}

// P through M's inverse: cofactors over the determinant's refined reciprocal; a zero
// determinant gives 0
Float3 InverseTransform(const Matrix& m, const Float3& p) {
    const Float4 &X = m.c[0], &Y = m.c[1], &Z = m.c[2], &T = m.c[3];
    const f32 t0 = (X.x * Y.y) * Z.z - (X.x * Y.z) * Z.y;
    const f32 t1 = (X.y * Y.z) * Z.x - (X.y * Y.x) * Z.z;
    const f32 t2 = (X.z * Y.x) * Z.y - (X.z * Y.y) * Z.x;
    const f32 det = (t0 + t1) + (t2 + 0.0f);
    const f32 inv = nn::util::VectorReciprocal(det);
    const Float3 r0{X.x, Y.x, Z.x}, r1{X.y, Y.y, Z.y}, r2{X.z, Y.z, Z.z};
    Float3 c0 = Cross(r1, r2) * inv;
    Float3 c1 = Cross(r2, r0) * inv;
    Float3 c2 = Cross(r0, r1) * inv;
    const auto translateLane = [&](f32 a, f32 b, f32 c) { return nn::util::math::fma(-c, T.z, nn::util::math::fma(-b, T.y, (-a) * T.x)); };
    Float3 tr{translateLane(c0.x, c1.x, c2.x), translateLane(c0.y, c1.y, c2.y), translateLane(c0.z, c1.z, c2.z)};
    if (det == 0.0f) c0 = c1 = c2 = tr = {0.0f, 0.0f, 0.0f};
    const auto lane = [&](f32 a, f32 b, f32 c, f32 t) { return nn::util::math::fma(c, p.z, nn::util::math::fma(b, p.y, a * p.x)) + t; };
    return {lane(c0.x, c1.x, c2.x, tr.x), lane(c0.y, c1.y, c2.y, tr.y), lane(c0.z, c1.z, c2.z, tr.z)};
}

// f_812a28a0: a live particle's stripe takes its place now
void AppendPointB(StripeBRenderer& r, ParticleStripe<StripeBPoint>& stripe, u32 lifespan, f32 step, const Matrix& m, f32 time,
                  const Float3& p, const Float3& move, const Float3& lastPosition) {
    const u8 flag = *r.pIsPerfectlyFollowEmitterEnabled;
    const bool isFollowing = (flag & 1) != 0;
    const Float3 up = CalcUp(isFollowing, m);
    Float3 direction = isFollowing ? move : Float3{0.0f, 0.0f, 0.0f};
    if (*r.pCalculationType == 3 && stripe.pointCount != 0) {
        Float3 previous = stripe.pPoints[(stripe.nextPoint != 0 ? stripe.nextPoint : stripe.pointCount) - 1].position;
        if (flag == 0) previous = InverseTransform(m, previous);
        direction = p - previous;
    }

    const f32 birth = stripe.birthTime;
    const f32 age = time - birth;
    stripe.lifespan = lifespan;
    if (!(birth >= 0.0f) || !(age >= 0.0f && age < static_cast<f32>(static_cast<s32>(lifespan)))) stripe.isDying = 1;
    if (!IsFrameCrossed(step, age)) return;

    Float3 position, worldDirection;
    PlacePoint(isFollowing, m, r.lastMatrix, p, direction, &position, &worldDirection);
    Float3 outA{0.0f, 0.0f, 0.0f}, outB{0.0f, 0.0f, 0.0f};
    WriteDirectionsB(r, stripe, up, worldDirection, lifespan, &outA, &outB);

    f32 distance = 0.0f;
    if (stripe.pointCount != 0) {
        const StripeBPoint& newest = stripe.pPoints[(stripe.nextPoint != 0 ? stripe.nextPoint : stripe.pointCount) - 1];
        distance = newest.distance - nn::util::math::sqrt(CalcLengthSquared(lastPosition - position));
    }

    // The history's wave
    Float3 wave{0.0f, 0.0f, 0.0f};
    const f32 amplitude = *r.pInitialRateOfHistory;
    if (amplitude > 0.0f) {
        const Float3& period = *r.pHistoryChangePeriod;
        const f32 ratio = *r.pDirectionChangeRatio;
        const nn::util::Float4& rnd = stripe.random;
        const f32 h = (age * 0.5f) * kDegreesToRadians;
        const f32 a1 = nn::util::math::fma(age, (period.x * ratio) * kDegreesToRadians, rnd.x * kTwoPi);
        const f32 a2 = nn::util::math::fma(rnd.y, kTwoPi, h);
        const f32 a3 = nn::util::math::fma(age, (ratio * period.y) * kDegreesToRadians, rnd.y * kTwoPi);
        const f32 a4 = nn::util::math::fma(rnd.z, kTwoPi, h);
        const f32 a5 = nn::util::math::fma(age, (ratio * period.z) * kDegreesToRadians, rnd.z * kTwoPi);
        const f32 a6 = nn::util::math::fma(rnd.w, kTwoPi, h);
        wave = {amplitude * (nn::util::VectorSinEst(a1) + nn::util::VectorSinEst(a2)),
                amplitude * (nn::util::VectorSinEst(a3) + nn::util::VectorSinEst(a4)),
                amplitude * (nn::util::VectorSinEst(a5) + nn::util::VectorSinEst(a6))};
    }

    StripeBPoint& point = stripe.pPoints[stripe.nextPoint];
    point.position = position;
    point.unk0c = 1.0f;
    point.velocity = wave;
    point.direction = outA;
    point.secondDirection = outB;
    point.birthTime = time - step;
    point.distance = distance;
    AdvancePoints(stripe, r.maxPointCount, time);
}

// f_812a8040
void AppendPointC(StripeCRenderer& r, ParticleStripe<StripeCPoint>& stripe, u32 lifespan, f32 step, const Matrix& m, f32 time,
                  const Float3& p, const Float3& move) {
    const bool isFollowing = (*r.pIsPerfectlyFollowEmitterEnabled & 1) != 0;
    const Float3 up = CalcUp(isFollowing, m);

    const f32 birth = stripe.birthTime;
    const f32 age = time - birth;
    stripe.lifespan = lifespan;
    if (!(birth >= 0.0f) || !(age >= 0.0f && age < static_cast<f32>(static_cast<s32>(lifespan)))) stripe.isDying = 1;
    if (!IsFrameCrossed(step, age)) return;

    Float3 position, worldDirection;
    PlacePoint(isFollowing, m, r.lastMatrix, p, move, &position, &worldDirection);
    Float3 outA{0.0f, 0.0f, 0.0f}, outB{0.0f, 0.0f, 0.0f};
    WriteDirectionsC(r, stripe, up, worldDirection, &outA, &outB);

    StripeCPoint& point = stripe.pPoints[stripe.nextPoint];
    point.position = position;
    point.unk0c = 1.0f;
    point.direction = outA;
    point.secondDirection = outB;
    point.birthTime = time - step;
    AdvancePoints(stripe, r.maxPointCount, time);
}

// A dead particle's stripe: a point goes each frame, and the stripe when its last point is past (B after the drift; C first)
template <typename Stripe>
void DropPoint(Stripe& stripe, s32 length, f32 step, f32 time) {
    const f32 age = time - stripe.birthTime;
    if (IsFrameCrossed(step, age)) {
        stripe.pointCount -= 1;
        stripe.firstPoint = stripe.firstPoint + 1 >= length ? 0 : stripe.firstPoint + 1;
    }
    const s32 span = length + static_cast<s32>(stripe.lifespan);
    if (!(stripe.birthTime >= 0.0f) || !(age >= 0.0f && age < static_cast<f32>(span))) {
        stripe.isDrawn = 0;
        stripe.isDying = 0;
    }
}

// Step 1: the change of the emitter's matrix since the last frame, by the follow type
template <typename R>
void BeginStripeFrame(R& r, const RendererPostCalcInfo& info) {
    const Matrix now = CalcEmitterMatrix(*info.pEmitter, info.pEmitterSet->GetMatrix(), false);
    for (s32 j = 0; j < 4; ++j) r.lastMatrix[j] = Sub(now.c[j], r.lastMatrix[j]);
    const s32 followType = *r.pFollowType;
    if (followType == 2) {
        for (s32 j = 0; j < 3; ++j) r.lastMatrix[j] = {0.0f, 0.0f, 0.0f, 0.0f};
    } else if (followType == 1) {
        for (Float4& column : r.lastMatrix) column = {0.0f, 0.0f, 0.0f, 0.0f};
    }
}

// Steps 3 and 4: the ring's start moves past dead stripes; the matrix is kept for the next frame
template <typename R>
void EndStripeFrame(R& r, const RendererPostCalcInfo& info) {
    const u64 count = r.stripeCount;
    if (count != 0) {
        s64 x = static_cast<s32>(r.firstStripe);
        for (u64 left = count; left != 0; --left, ++x) {
            const u64 index = static_cast<u64>(x) % count;
            if ((r.pStripes[index].isDrawn & 1) != 0 || index == r.endStripe) break;
            if (r.firstStripe != r.endStripe) r.firstStripe = r.firstStripe + 1 >= count ? 0 : r.firstStripe + 1;
        }
    }
    const Matrix now = CalcEmitterMatrix(*info.pEmitter, info.pEmitterSet->GetMatrix(), false);
    for (s32 j = 0; j < 4; ++j) r.lastMatrix[j] = now.c[j];
}

// The live stripes, from the ring's start to its end
template <typename R, typename F>
void ForEachLiveStripe(R& r, F&& visit) {
    if (r.stripeCount == 0) return;
    const u64 first = static_cast<u64>(static_cast<s64>(static_cast<s32>(r.firstStripe)));
    if (first % r.stripeCount == r.endStripe) return;
    for (u64 i = 0;; ++i) {
        const u64 count = r.stripeCount;
        if (i == count) return;
        const u64 index = (first + i) % count;
        if (i > 0 && index == r.endStripe) return;
        auto& stripe = r.pStripes[index];
        if (stripe.isDrawn != 1) continue;
        visit(stripe);
    }
}

}  // namespace

void StripeBRenderer::OnPostCalc(f32 step, RendererPostCalcInfo& info) {
    const Emitter& emitter = *info.pEmitter;
    const f32 time = emitter.GetTime();
    const ParticleAttributeRef positionRef = emitter.GetPositionAttribute();
    const ParticleAttributeRef deltaRef = emitter.GetDeltaAttribute();
    const ParticleAttributeRef lifespanRef = emitter.GetLifespanAttribute();
    BeginStripeFrame(*this, info);

    const s32 length = maxPointCount;
    ForEachLiveStripe(*this, [&](ParticleStripe<StripeBPoint>& stripe) {
        const auto pointAt = [&](s32 i) -> StripeBPoint& { return stripe.pPoints[WrapIndex(i, length)]; };
        const s32 slot = stripe.particleIndex;
        const u32 lifespan = ReadParticleLifespan(emitter, lifespanRef, slot);
        const Float3 p = ReadParticleVector(emitter, positionRef, slot);
        const Float3 move = ReadParticleVector(emitter, deltaRef, slot);
        const Float3 lastPosition =
            stripe.pointCount != 0 ? stripe.pPoints[(stripe.nextPoint != 0 ? stripe.nextPoint : length) - 1].position
                                   : Float3{0.0f, 0.0f, 0.0f};
        const Matrix m = CalcStripePointMatrix(*pFollowType, info, slot);

        // The points drift
        if (stripe.pointCount >= 1) {
            const f32 air = *pHistoryAirResistance;
            const f32 k = nn::util::math::fma(1.0f - air, 1.0f - step, air);
            const Float3 acceleration = *pHistoryAcceleration * (step * k);
            for (s32 i = 0; i < stripe.pointCount; ++i) {
                StripeBPoint& point = pointAt(stripe.firstPoint + i);
                point.velocity = acceleration + point.velocity * k;
                point.position = point.position + point.velocity * step;
            }
        }

        if ((stripe.isDying & 1) != 0) {
            DropPoint(stripe, length, step, time);
        } else {
            AppendPointB(*this, stripe, lifespan, step, m, time, p, move, lastPosition);
        }

        // The distances along the stripe, from its newest point back
        const s32 first = stripe.firstPoint;
        for (s32 j = stripe.pointCount - 2; j >= 0; --j) {
            StripeBPoint& a = pointAt(first + j);
            const StripeBPoint& b = pointAt(first + j + 1);
            a.distance = b.distance + nn::util::math::sqrt(CalcLengthSquared(b.position - a.position));
        }
    });
    EndStripeFrame(*this, info);
}

void StripeCRenderer::OnPostCalc(f32 step, RendererPostCalcInfo& info) {
    const Emitter& emitter = *info.pEmitter;
    const f32 time = emitter.GetTime();
    const ParticleAttributeRef positionRef = emitter.GetPositionAttribute();
    const ParticleAttributeRef deltaRef = emitter.GetDeltaAttribute();
    const ParticleAttributeRef lifespanRef = emitter.GetLifespanAttribute();
    BeginStripeFrame(*this, info);

    ForEachLiveStripe(*this, [&](ParticleStripe<StripeCPoint>& stripe) {
        if ((stripe.isDying & 1) != 0) {
            DropPoint(stripe, maxPointCount, step, time);
            return;
        }
        const s32 slot = stripe.particleIndex;
        const u32 lifespan = ReadParticleLifespan(emitter, lifespanRef, slot);
        const Float3 p = ReadParticleVector(emitter, positionRef, slot);
        const Float3 move = ReadParticleVector(emitter, deltaRef, slot);
        const Matrix m = CalcStripePointMatrix(*pFollowType, info, slot);
        AppendPointC(*this, stripe, lifespan, step, m, time, p, move);
    });
    EndStripeFrame(*this, info);
}

}  // namespace nn::vfx
