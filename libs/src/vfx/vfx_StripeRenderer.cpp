// The stripes: the curves through their points, written to the GPU's buffers in each frame, and their draws.
#include "vfx_StripeRenderer.h"

#include <algorithm>

#include "nn/gfx/gfx_NvnBackend.h"
#include "nn/util/util_Vector.h"
#include "nn/vfx/vfx_System.h"
#include "nvn/nvn_Enum.h"
#include "nvn/nvn_Procs.h"
#include "vfx_EngineObjects.h"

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

void BindStorage(void* pNvnCommands, nvn::ShaderStage stage, s8 slot, u64 address, u64 size) {
    nvn::GetProcs().CommandBufferBindStorageBuffer(pNvnCommands, static_cast<u32>(stage), slot, address, size);
}

s8 GetStripeSlot(const RendererResource& resource, const RenderInfo& info) {
    const auto& stripe = static_cast<const StripeBResource&>(resource);
    return stripe.stripeSlots.pItems[stripe.variationIndex[info.variation]];
}

StripeVertex MakeVertex(const StripeBPoint& point) {
    return {point.position, point.unk0c, point.direction, point.unk34, point.secondDirection, point.unk38};
}

StripeVertex MakeVertex(const StripeCPoint& point) {
    return {point.position, point.unk0c, point.direction, point.unk28, point.secondDirection, 0.0f};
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

void StripeARenderer::Write(s32 copy) {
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
        pHeader->unk00 = stripe.unk0c;
        pHeader->unk10 = stripe.unk1c;
        pHeader->vertexCount = GetVertexCount(stripe.pointCount);
        pHeader->maxVertexCount = GetVertexCount(maxPointCount);
        pHeader->unk24 = stripe.unk04;
        pHeader->unk28 = stripe.unk35;
        pHeader->unk2c = stripe.unk08;
    }
    vertices.Flush();
}

template <typename Point>
void ParticleStripeList<Point>::Draw(void* pNvnCommands, const TemporaryBuffer& vertices, s32 copy, s8 slot, bool isCrossed) const {
    for (u32 i = 0; i < stripeCount; ++i) {
        const u32 index = (firstStripe + i) % stripeCount;
        if (index == endStripe) break;
        if (slot >= 0) {
            const u64 address = GetCopyAddress(vertices, copy) + GetStripeSize() * index;
            BindStorage(pNvnCommands, nvn::ShaderStage::Vertex, slot, address, GetStripeSize());
            BindStorage(pNvnCommands, nvn::ShaderStage::Fragment, slot, address, GetStripeSize());
        }
        const ParticleStripe<Point>& stripe = pStripes[index];
        const s32 count = GetVertexCount(stripe.pointCount);
        if (stripe.isDrawn != 1 || count <= 1) continue;
        // (crossed: the second stripe, and the two vertices between them)
        nvn::GetProcs().CommandBufferDrawArraysInstanced(pNvnCommands, static_cast<u32>(nvn::DrawPrimitive::TriangleStrip), 0,
                                                         isCrossed ? count * 4 + 2 : count * 2, 0, 1);
    }
}

void StripeARenderer::Draw(void* pNvnCommands, const RenderInfo& info) const {
    const auto& resource = static_cast<const StripeAResource&>(*pResource);
    const s8 variation = resource.variationIndex[info.variation];
    const s8 vertexSlot = resource.vertexSlots.pItems[variation];
    const s8 drawBlockSlot = resource.drawBlockSlots.pItems[variation];
    if (vertexSlot >= 0) {
        BindStorage(pNvnCommands, nvn::ShaderStage::Vertex, vertexSlot, GetCopyAddress(vertices, info.drawPass),
                    maxVertexCount * sizeof(Vertex));
    }
    const s32 stripeCount = *pIsCrossed == 1 ? 2 : 1;
    for (s32 i = 0; i < stripeCount; ++i) {
        constexpr u64 kDrawBlockSize = 0x10;
        if (drawBlockSlot >= 0) {
            BindStorage(pNvnCommands, nvn::ShaderStage::Vertex, drawBlockSlot, GetCopyAddress(drawBlocks, i), kDrawBlockSize);
        }
        nvn::GetProcs().CommandBufferDrawArrays(pNvnCommands, static_cast<u32>(nvn::DrawPrimitive::TriangleStrip), 0, vertexCount * 2);
    }
}

ParticleStripeList<StripeBPoint> StripeBRenderer::GetList() const {
    return {pStripes, stripeCount, firstStripe, endStripe, maxPointCount, maxVertexCount, *pDivisionCount};
}

ParticleStripeList<StripeCPoint> StripeCRenderer::GetList() const {
    return {pStripes, stripeCount, firstStripe, endStripe, maxPointCount, maxVertexCount, *pDivisionCount};
}

void StripeBRenderer::Write(s32 copy) const { GetList().Write(vertices, copy); }
void StripeCRenderer::Write(s32 copy) const { GetList().Write(vertices, copy); }

void StripeBRenderer::Draw(void* pNvnCommands, const RenderInfo& info) const {
    GetList().Draw(pNvnCommands, vertices, info.drawPass, GetStripeSlot(*pResource, info), *pIsCrossed == 1);
}

void StripeCRenderer::Draw(void* pNvnCommands, const RenderInfo& info) const {
    GetList().Draw(pNvnCommands, vertices, info.drawPass, GetStripeSlot(*pResource, info), *pIsCrossed == 1);
}

namespace {

template <typename Resource>
void BindStripe(const Resource& resource, nn::gfx::CommandBuffer* pCmd, RenderInfo& info) {
    constexpr u32 kAllStages = 0x1ff;
    const s8 variationIndex = resource.variationIndex[info.variation];
    if (variationIndex < 0) return;
    const VariationRecord& variation = resource.variations.pItems[variationIndex];
    pCmd->SetShader(variation.pShader, kAllStages);
    BindRenderState(pCmd, &resource.blendState, &resource.depthStencilState, &resource.rasterizerState);
    if (!BindViewBlock(pCmd, info, variation.viewSlots, resource.viewBlockAlignment)) return;
    BindSystemTextures(pCmd, info, variation.frameBufferSlots, variation.depthBufferSlots, variation.curlNoiseSlots);
    BindEmitterC14Buffers(pCmd, info, variation, info.drawPass);
    BindResourceTextures(pCmd, variation.textures, variation.textureSlots.pItems);
}

}  // namespace

void BindStripeResource(const RendererResource& resource, nn::gfx::CommandBuffer* pCmd, RenderInfo& info) {
    if (GetEngineResourceKind(resource) == EngineResourceKind::StripeA) {
        BindStripe(static_cast<const StripeAResource&>(resource), pCmd, info);
    } else {
        BindStripe(static_cast<const StripeBResource&>(resource), pCmd, info);
    }
}

void WriteStripes(Renderer& renderer, s32 copy) {
    switch (GetEngineResourceKind(*renderer.GetResource())) {
        case EngineResourceKind::StripeA: reinterpret_cast<StripeARenderer&>(renderer).Write(copy); break;
        case EngineResourceKind::StripeB: reinterpret_cast<StripeBRenderer&>(renderer).Write(copy); break;
        case EngineResourceKind::StripeC: reinterpret_cast<StripeCRenderer&>(renderer).Write(copy); break;
        default: break;   // the others' copy does nothing
    }
}

}  // namespace nn::vfx
