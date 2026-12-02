#include "agl/agl_PrimitiveShape.h"

#include <bit>

#include "nn/util/util_Arithmetic.h"
#include "nn/util/util_Float16.h"
#include "nn/util/util_Memory.h"

namespace agl {

namespace {

constexpr u32 kIndexSizes[3] = {1u, 2u, 4u};

constexpr u8 kQuadTriangles[PrimitiveQuadTriangleIndexCount] = {0x00, 0x02, 0x01, 0x01, 0x02, 0x03};

constexpr f32 kQuadVertices[PrimitiveQuadVertexCount][8] = {
    {-0.5f, 0.5f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f},
    {0.5f, 0.5f, 0.0f, 0.0f, 0.0f, 1.0f, 1.0f, 0.0f},
    {-0.5f, -0.5f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 1.0f},
    {0.5f, -0.5f, 0.0f, 0.0f, 0.0f, 1.0f, 1.0f, 1.0f},
};

constexpr u8 kBoxTriangles[PrimitiveBoxTriangleIndexCount] = {
    0x00, 0x01, 0x02, 0x02, 0x01, 0x03, 0x04, 0x05, 0x06, 0x06, 0x05, 0x07, 0x08, 0x09, 0x0a, 0x0a, 0x09, 0x0b,
    0x0c, 0x0d, 0x0e, 0x0e, 0x0d, 0x0f, 0x10, 0x11, 0x12, 0x12, 0x11, 0x13, 0x14, 0x15, 0x16, 0x16, 0x15, 0x17,
};

constexpr u8 kBoxLines[PrimitiveBoxLineIndexCount] = {
    0x00, 0x01, 0x00, 0x02, 0x03, 0x01, 0x03, 0x02, 0x04, 0x05, 0x04, 0x06, 0x07, 0x05, 0x07, 0x06,
    0x08, 0x09, 0x08, 0x0a, 0x0b, 0x09, 0x0b, 0x0a, 0x0c, 0x0d, 0x0c, 0x0e, 0x0f, 0x0d, 0x0f, 0x0e,
    0x10, 0x11, 0x10, 0x12, 0x13, 0x11, 0x13, 0x12, 0x14, 0x15, 0x14, 0x16, 0x17, 0x15, 0x17, 0x16,
};

constexpr f32 kBoxVertices[PrimitiveBoxVertexCount][8] = {
    {-0.5f, 0.5f, 0.5f, -1.0f, 0.0f, 0.0f, 0.0f, 0.0f},  {-0.5f, 0.5f, -0.5f, -1.0f, 0.0f, 0.0f, 1.0f, 0.0f},
    {-0.5f, -0.5f, 0.5f, -1.0f, 0.0f, 0.0f, 0.0f, 1.0f}, {-0.5f, -0.5f, -0.5f, -1.0f, 0.0f, 0.0f, 1.0f, 1.0f},
    {0.5f, 0.5f, -0.5f, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f},   {0.5f, 0.5f, 0.5f, 1.0f, 0.0f, 0.0f, 1.0f, 0.0f},
    {0.5f, -0.5f, -0.5f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f},  {0.5f, -0.5f, 0.5f, 1.0f, 0.0f, 0.0f, 1.0f, 1.0f},
    {0.5f, -0.5f, 0.5f, 0.0f, -1.0f, 0.0f, 0.0f, 0.0f},  {-0.5f, -0.5f, 0.5f, 0.0f, -1.0f, 0.0f, 1.0f, 0.0f},
    {0.5f, -0.5f, -0.5f, 0.0f, -1.0f, 0.0f, 0.0f, 1.0f}, {-0.5f, -0.5f, -0.5f, 0.0f, -1.0f, 0.0f, 1.0f, 1.0f},
    {0.5f, 0.5f, 0.5f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f},    {0.5f, 0.5f, -0.5f, 0.0f, 1.0f, 0.0f, 1.0f, 0.0f},
    {-0.5f, 0.5f, 0.5f, 0.0f, 1.0f, 0.0f, 0.0f, 1.0f},   {-0.5f, 0.5f, -0.5f, 0.0f, 1.0f, 0.0f, 1.0f, 1.0f},
    {-0.5f, 0.5f, -0.5f, 0.0f, 0.0f, -1.0f, 0.0f, 0.0f}, {0.5f, 0.5f, -0.5f, 0.0f, 0.0f, -1.0f, 1.0f, 0.0f},
    {-0.5f, -0.5f, -0.5f, 0.0f, 0.0f, -1.0f, 0.0f, 1.0f},{0.5f, -0.5f, -0.5f, 0.0f, 0.0f, -1.0f, 1.0f, 1.0f},
    {0.5f, 0.5f, 0.5f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f},    {-0.5f, 0.5f, 0.5f, 0.0f, 0.0f, 1.0f, 1.0f, 0.0f},
    {0.5f, -0.5f, 0.5f, 0.0f, 0.0f, 1.0f, 0.0f, 1.0f},   {-0.5f, -0.5f, 0.5f, 0.0f, 0.0f, 1.0f, 1.0f, 1.0f},
};

void InitShapeVertexBufferDesc(PrimitiveVertexBufferDesc& desc, u32 stride, u32 size) {
    desc = {};
    desc.stride = stride;
    desc.count = stride != 0u ? size / stride : 1u;
    desc.size = stride != 0u ? desc.count * stride : size;
    desc.elements[0] = {PrimitiveFormat::kRGBA16F, 0u, 1u, 0u};
    desc.elements[1] = {PrimitiveFormat::kRGBA16F, 6u, 1u, 0u};
    desc.elements[2] = {PrimitiveFormat::kRG16F, 0xcu, 1u, 0u};
}

void InitIndexMeshDesc(PrimitiveIndexMeshDesc& desc, u32 type, u32 primitive, u32 count) {
    desc.indexType = type;
    desc.primitive = primitive;
    desc.count = count;
    desc.indexSize = type < 3u ? kIndexSizes[type] : 0u;
}

f32 CylinderRingAngle(u32 i) {
    constexpr f32 kTwoPi = 6.2831854820251465f;
    return (static_cast<f32>(i) * kTwoPi) * 0.03125f;
}

}  // namespace

namespace {

// agl's float to half conversion: the mantissa truncated, magnitudes below the half normal range flushed to a signed
// zero and above it infinity; a NaN becomes a quiet (0x7fff) or signalling (0x7dff) half NaN of the same sign
nn::util::Float16 ToHalf(f32 value) {
    const u32 bits = std::bit_cast<u32>(value);
    const u16 sign = static_cast<u16>((bits >> 16) & 0x8000u);
    const u32 exponent = (bits >> 23) & 0xffu;
    const u32 mantissa = bits & 0x7fffffu;
    if (exponent == 0xffu) {
        if (mantissa == 0) return nn::util::Float16::FromBits(sign | 0x7c00u);
        return nn::util::Float16::FromBits(sign | (mantissa < 0x400000u ? 0x7dffu : 0x7fffu));
    }
    if (exponent > 127u + 15u) return nn::util::Float16::FromBits(sign | 0x7c00u);
    if (exponent > 127u - 15u) {
        return nn::util::Float16::FromBits(
            static_cast<u16>(sign | (exponent - (127u - 15u)) << 10 | mantissa >> 13));
    }
    return nn::util::Float16::FromBits(sign);
}

}  // namespace

void PackPrimitiveVertex(PrimitiveVertex& out,
                         const nn::util::Float3& position,
                         const nn::util::Float3& normal,
                         const nn::util::Float2& uv) {
    out.position[0] = ToHalf(position.x);
    out.position[1] = ToHalf(position.y);
    out.position[2] = ToHalf(position.z);
    out.normal[0] = ToHalf(normal.x);
    out.normal[1] = ToHalf(normal.y);
    out.normal[2] = ToHalf(normal.z);
    out.uv[0] = ToHalf(uv.x);
    out.uv[1] = ToHalf(uv.y);
}

void BuildPrimitiveQuadVertices(PrimitiveVertex out[PrimitiveQuadVertexCount], PrimitiveVertexBufferDesc* pOutDesc) {
    for (u32 i = 0; i < PrimitiveQuadVertexCount; ++i) {
        const f32* v = kQuadVertices[i];
        PackPrimitiveVertex(out[i], {v[0], v[1], v[2]}, {v[3], v[4], v[5]}, {v[6], v[7]});
    }
    if (pOutDesc) InitShapeVertexBufferDesc(*pOutDesc, PrimitiveVertexStride, PrimitiveQuadVertexBytes);
}

void BuildPrimitiveQuadTriangles(u8 out[PrimitiveQuadTriangleIndexCount], PrimitiveIndexMeshDesc* pOutDesc) {
    nn::util::CopyMemory(out, kQuadTriangles, sizeof(kQuadTriangles));
    if (pOutDesc) InitIndexMeshDesc(*pOutDesc, 0u, PrimitiveTopology::kTriangles, PrimitiveQuadTriangleIndexCount);
}

void BuildPrimitiveBoxVertices(PrimitiveVertex out[PrimitiveBoxVertexCount], PrimitiveVertexBufferDesc* pOutDesc) {
    for (u32 i = 0; i < PrimitiveBoxVertexCount; ++i) {
        const f32* v = kBoxVertices[i];
        PackPrimitiveVertex(out[i], {v[0], v[1], v[2]}, {v[3], v[4], v[5]}, {v[6], v[7]});
    }
    if (pOutDesc) InitShapeVertexBufferDesc(*pOutDesc, PrimitiveVertexStride, PrimitiveBoxVertexBytes);
}

void BuildPrimitiveBoxTriangles(u8 out[PrimitiveBoxTriangleIndexCount], PrimitiveIndexMeshDesc* pOutDesc) {
    nn::util::CopyMemory(out, kBoxTriangles, sizeof(kBoxTriangles));
    if (pOutDesc) InitIndexMeshDesc(*pOutDesc, 0u, PrimitiveTopology::kTriangles, PrimitiveBoxTriangleIndexCount);
}

void BuildPrimitiveBoxLines(u8 out[PrimitiveBoxLineIndexCount], PrimitiveIndexMeshDesc* pOutDesc) {
    nn::util::CopyMemory(out, kBoxLines, sizeof(kBoxLines));
    if (pOutDesc) InitIndexMeshDesc(*pOutDesc, 0u, PrimitiveTopology::kLines, PrimitiveBoxLineIndexCount);
}

void BuildPrimitiveCylinderVertices(PrimitiveVertex out[PrimitiveCylinderVertexCount],
                                    PrimitiveVertexBufferDesc* pOutDesc) {
    // The cylinder of radius 0.5 and height 1 about the y axis: its caps' centres, 32 vertices a ring (the caps' rims
    // and 17 side rings from y = 0.5 down to y = -0.5)
    auto writeVertex = [&](u32 k, f32 x, f32 y, f32 z, f32 nx, f32 ny, f32 nz, f32 u, f32 v) {
        PackPrimitiveVertex(out[k], {x, y, z}, {nx, ny, nz}, {u, v});
    };

    writeVertex(0u, 0.0f, 0.5f, 0.0f, 0.0f, 1.0f, 0.0f, 0.5f, 0.5f);
    for (u32 i = 0; i < 32u; ++i) {
        f32 s = 0.0f, c = 0.0f;
        nn::util::SinCos(&s, &c, CylinderRingAngle(i));
        const f32 hc = c * 0.5f;
        const f32 hs = s * 0.5f;
        writeVertex(1u + i, hc, 0.5f, hs, 0.0f, 1.0f, 0.0f, hc + 0.5f, hs + 0.5f);
    }
    for (u32 r = 0; r < 17u; ++r) {
        const f32 y = static_cast<f32>(r) * -0.0625f + 0.5f;
        for (u32 i = 0; i < 32u; ++i) {
            f32 s = 0.0f, c = 0.0f;
            nn::util::SinCos(&s, &c, CylinderRingAngle(i));
            const f32 hc = c * 0.5f;
            const f32 hs = s * 0.5f;
            writeVertex(0x21u + 32u * r + i, hc, y, hs, hc + hc, 0.0f, hs + hs, hc + 0.5f, y + 0.5f);
        }
    }
    for (u32 i = 0; i < 32u; ++i) {
        f32 s = 0.0f, c = 0.0f;
        nn::util::SinCos(&s, &c, CylinderRingAngle(i));
        const f32 hc = c * 0.5f;
        const f32 hs = s * 0.5f;
        writeVertex(0x241u + i, hc, -0.5f, hs, 0.0f, -1.0f, 0.0f, hc + 0.5f, hs + 0.5f);
    }
    writeVertex(0x261u, 0.0f, -0.5f, 0.0f, 0.0f, -1.0f, 0.0f, 0.5f, 0.5f);

    if (pOutDesc) InitShapeVertexBufferDesc(*pOutDesc, PrimitiveVertexStride, PrimitiveCylinderVertexBytes);
}

u32 BuildPrimitiveCylinderIndices(bool lines, u32 level, u16* pOutIndices, u32 capacity,
                                  PrimitiveIndexMeshDesc* pOutDesc) {
    const u32 step = 1u << (level & 31u);
    u32 count = 0u;
    auto push = [&](u16 idx) {
        if (pOutIndices && count < capacity) pOutIndices[count] = idx;
        ++count;
    };

    if (lines) {
        u32 base = 0x21u;
        for (u32 w = 1u; w <= 0x11u; w += step, base += step * 32u) {
            const u32 next = (w << 5) | 1u;
            u32 u = 0u;
            do {
                const u32 a = base + u;
                u += step;
                push(static_cast<u16>(a));
                push(static_cast<u16>((u & 0x1fu) + next));
            } while (u < 0x20u);
        }
        u32 u = 0u;
        do {
            push(0u);
            push(static_cast<u16>(u + 1u));
            push(static_cast<u16>(u + 0x21u));
            push(static_cast<u16>(u + 0x221u));
            push(static_cast<u16>(u + 0x241u));
            push(0x261u);
            u += step;
        } while (u < 0x20u);
    } else {
        // Top fan
        u32 u = 0u;
        do {
            const u32 a = u + 1u;
            u += step;
            push(static_cast<u16>(a));
            push(0u);
            push(static_cast<u16>((u & 0x1fu) + 1u));
        } while (u < 0x20u);
        // Side quads between ring 0 and ring 16
        u = 0u;
        do {
            const u32 a = u + 0x21u;
            const u32 c = u + 0x221u;
            u += step;
            const u32 n = u & 0x1fu;
            push(static_cast<u16>(a));
            push(static_cast<u16>(n + 0x21u));
            push(static_cast<u16>(c));
            push(static_cast<u16>(c));
            push(static_cast<u16>(n + 0x21u));
            push(static_cast<u16>(n + 0x221u));
        } while (u < 0x20u);
        // Bottom fan
        const u32 top = 0x261u - step;
        u32 first = top;
        u = 0u;
        do {
            u += step;
            push(static_cast<u16>(first));
            push(0x261u);
            push(static_cast<u16>(top - (u & 0x1fu)));
            first -= step;
        } while (u < 0x20u);
    }

    if (pOutDesc) {
        InitIndexMeshDesc(*pOutDesc, 1u, lines ? PrimitiveTopology::kLines : PrimitiveTopology::kTriangles, count);
    }
    return count;
}

PrimitiveVertexArrayDesc BuildPrimitiveVertexArray(u32 bufferCount, const PrimitiveVertexBinding* pBindings, u32 count) {
    struct Slot {
        const PrimitiveVertexBufferDesc* pVb = nullptr;
        s8 element = 0;
        s8 buffer = 0;
    };

    Slot slots[16] = {};
    const u32 cappedBuffers = bufferCount <= 16u ? bufferCount : 16u;
    const PrimitiveVertexBufferDesc* buffers[16] = {};

    for (u32 k = 0; k < count; ++k) {
        const PrimitiveVertexBinding& b = pBindings[k];
        if (b.slot < 0 || b.slot >= 16) continue;
        Slot& sl = slots[b.slot];
        if (const PrimitiveVertexBufferDesc* pOld = sl.pVb) {
            sl.pVb = nullptr;
            sl.element = 1;
            bool used = false;
            for (const Slot& o : slots) used = used || (o.pVb == pOld);
            if (!used && cappedBuffers > 0u) {
                const u32 j = static_cast<u32>(static_cast<s32>(sl.buffer));
                buffers[j < cappedBuffers ? j : 0u] = nullptr;
            }
            sl.buffer = -1;
        }
        if (!b.pBuffer) continue;
        sl.pVb = b.pBuffer;
        sl.element = static_cast<s8>(b.element);
        u32 pick = ~0u;
        bool found = false;
        for (u32 j = cappedBuffers; j-- > 0u;) {
            if (buffers[j] == b.pBuffer) {
                pick = j;
                found = true;
                break;
            }
            if (!buffers[j]) pick = j;
        }
        if (!found && cappedBuffers > 0u) buffers[pick < cappedBuffers ? pick : 0u] = b.pBuffer;
        sl.buffer = static_cast<s8>(pick);
    }

    PrimitiveVertexArrayDesc va{};
    va.bufferCount = cappedBuffers;
    for (s32 i = 0; i < 16; ++i) {
        const Slot& sl = slots[i];
        if (!sl.pVb) continue;
        const u32 e = static_cast<u32>(static_cast<s32>(sl.element));
        const PrimitiveVertexElement& el = sl.pVb->elements[e < 16u ? e : 0u];
        va.attribs[i].format = el.format;
        va.attribs[i].offset = el.offset;
        va.attribs[i].stream = sl.buffer;
        if (el.instanced == 1u && sl.buffer >= 0 && sl.buffer < 16) {
            va.streams[sl.buffer].divisor = 1u;
        }
    }
    for (u32 j = 0; j < cappedBuffers; ++j) {
        va.pBuffers[j] = buffers[j];
        if (buffers[j]) va.streams[j].stride = buffers[j]->stride;
    }
    return va;
}

PrimitiveVertexArrayDesc BuildPrimitiveBoxVertexArray(const PrimitiveVertexBufferDesc& box) {
    const PrimitiveVertexBinding bindings[1] = {{0, &box, 0}};
    return BuildPrimitiveVertexArray(1u, bindings, 1u);
}

PrimitiveVertexArrayDesc BuildPrimitiveCylinderVertexArray(const PrimitiveVertexBufferDesc& cylinder) {
    const PrimitiveVertexBinding bindings[2] = {{0, &cylinder, 0}, {1, &cylinder, 1}};
    return BuildPrimitiveVertexArray(1u, bindings, 2u);
}

}  // namespace agl
