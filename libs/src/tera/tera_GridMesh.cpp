#include "tera/tera_GridMesh.h"

#include <limits>

#include "nn/util/util_Memory.h"
#include "nvn/nvn_Procs.h"

namespace tera {

const s32 kGridDims[45][2] = {
    {2, 2},   {4, 4},   {8, 8},   {16, 16}, {32, 32}, {64, 64}, {3, 3},   {5, 5},  {9, 9},
    {17, 17}, {33, 33}, {65, 65}, {3, 3},   {2, 3},   {3, 2},   {2, 4},   {3, 4},  {4, 2},
    {4, 3},   {2, 8},   {3, 8},   {8, 2},   {8, 3},   {2, 16},  {3, 16},  {16, 2}, {16, 3},
    {2, 32},  {3, 32},  {32, 2},  {32, 3},  {2, 64},  {3, 64},  {64, 2},  {64, 3}, {2, 5},
    {5, 2},   {2, 9},   {9, 2},   {2, 17},  {17, 2},  {2, 33},  {33, 2},  {2, 65}, {65, 2},
};

namespace {

constexpr u32 kChunked = 1u;
constexpr u32 kChunk = 7;
constexpr u32 kInitFlags = 0x20000001u;
constexpr u32 kPlaced = 0x40000000u;
constexpr u32 kWritten = 0x80000000u;
constexpr u16 kRestart = 0xffff;
constexpr u32 kPick[2] = {1, 0};

void PutIndex(u16* dst, u32 i, u32 v) {
    dst[i] = static_cast<u16>(v);
}

f32 DivInt(f32 a, f32 b) {
    const f32 r = a / b;
    return (r != r) ? std::numeric_limits<f32>::quiet_NaN() : r;
}

bool StrEqual(const char* a, const char* b) {
    while (*a && *a == *b) {
        ++a;
        ++b;
    }
    return *a == *b;
}

}  // namespace

// ---- Grid Mesh ----

u32 GridIndexCount(u32 cellsX, u32 cellsY, u32 flags) {
    const u32 w = cellsX + 1u;
    const u32 h = cellsY + 1u;
    const u32 hi = w > h ? w : h;
    const u32 lo = w < h ? w : h;
    const u32 runs = hi - 1u;
    if (runs == 0) return 4;
    u32 chunk = (flags & kChunked) ? kChunk : lo;
    const u32 last = lo - 1u;
    u32 start = 0;
    u32 count = 0;
    do {
        u32 span = start + chunk;
        span = span > last ? lo - start : chunk;
        const bool first = start == 0;
        const u32 joint = first ? 4u : 6u;
        chunk -= first ? 1u : 0u;
        u32 body = span > 1u ? (span << 1) - 2u : 0u;
        body += joint;
        const u32 lead = count == 0 ? 0xfffffffeu : 0u;
        start = start > 1u ? start : 1u;
        count = body * runs + (lead + count);
        start = chunk + start;
    } while (start <= last);
    return count;
}

void GridMeshInit(GridMesh* m, u64 vertexStream, IndexBuffer* indexStream, u32 grid, u32* vertexCounter, u32* indexCounter) {
    const u32 w = static_cast<u32>(kGridDims[grid][0]);
    const u32 h = static_cast<u32>(kGridDims[grid][1]);
    m->unk_18 = 0;
    m->vertex_stream = vertexStream;
    m->indices = indexStream;
    m->first_index = *indexCounter;
    m->cells_x = w - 1u;
    m->cells_y = h - 1u;
    m->base_vertex = *vertexCounter;
    m->vertex_count = h * w;
    m->flags = kInitFlags;
    m->index_count = GridIndexCount(m->cells_x, m->cells_y, m->flags);
    m->flags |= kPlaced;
    *vertexCounter += m->vertex_count;
    *indexCounter += m->index_count;
}

void GridWriteVertices(u8* dst, u32 offU, u32 offV, u32 stride, u32 divU, u32 divV, u32 x0, u32 x1, u32 y0, u32 y1,
                       u32 chunk) {
    const f32 su = static_cast<f32>(divU);
    const f32 sv = static_cast<f32>(divV);
    auto store = [&](u32 x, u32 y) {
        const f32 u = DivInt(static_cast<f32>(x), su);
        const f32 v = DivInt(static_cast<f32>(y), sv);
        nn::util::CopyMemory(dst + offU, &u, 4);
        nn::util::CopyMemory(dst + offV, &v, 4);
        dst += stride;
    };
    const u32 xs = x1 - x0;
    const u32 ys = y1 - y0;
    if (!(ys < xs)) {
        if (!(x1 >= x0 && y1 >= y0)) return;
        u32 c = chunk != 0 ? chunk : xs + 1u;
        u32 s = x0;
        do {
            const u32 n = s + c > x1 ? x1 + 1u - s : c;
            if (n != 0) {
                u32 y = y0;
                do {
                    for (u32 i = 0, x = s; i < n; ++i, ++x) store(x, y);
                    ++y;
                } while (y <= y1);
            }
            const bool first = s == x0;
            const u32 next = s + (first ? 1u : 0u);
            c -= first ? 1u : 0u;
            s = next + c;
        } while (s <= x1);
    } else {
        if (!(y1 >= y0 && x1 >= x0)) return;
        u32 c = chunk != 0 ? chunk : ys + 1u;
        u32 s = y0;
        do {
            const u32 n = c + s > y1 ? y1 + 1u - s : c;
            if (n != 0) {
                u32 x = x0;
                do {
                    for (u32 i = 0, y = s; i < n; ++i, ++y) store(x, y);
                    ++x;
                } while (x <= x1);
            }
            const bool first = s == y0;
            const u32 next = s + (first ? 1u : 0u);
            c -= first ? 1u : 0u;
            s = next + c;
        } while (s <= y1);
    }
}

void StripIndices(u16* dst, u32 w1, u32 w2, u32 w3, u32 w4, u32 w5, u32 w6, u32 w7, u8 lead) {
    const u32 sel = kPick[w5 & 1u];
    const bool flag = (w5 & 1u) != 0;
    u32 w9 = w7 != 0 ? w7 : (w2 - w1) + 1u;
    if (w2 < w1) return;
    const u32 w8 = w3 - w4;
    const u32 w10 = w2 + 1u;
    if (w3 >= w4) {
        if (!(lead & 1u)) return;
        u32 w11 = 0;
        u32 w13 = 0;
        do {
            const u32 w12 = w1 + w9 > w2 ? w10 - w1 : w9;
            u32 w14 = w11 * w8 + w6 - 1u;
            const u32 w16 = (w11 == 0 || w14 == 0xffffffffu) ? 1u : 0u;
            w14 = w16 ? w6 : w14;
            PutIndex(dst, w13, w14);
            w14 = w12 - 1u;
            u32 w15;
            if (w14 <= w16) {
                w15 = w13 + 1u;
                if (w14 != w16) goto b38;
            } else {
                u32 k = ~w16 + w12;
                u32 v = w6 + w16;
                do {
                    const u32 a = w13 + 1u;
                    w13 += 2u;
                    --k;
                    PutIndex(dst, a, v);
                    PutIndex(dst, w13, v);
                    ++v;
                } while (k != 0);
                w15 = w13 + 1u;
            }
            PutIndex(dst, w15, w14 + w6);
            w15 = w13 + 2u;
        b38:
            const bool z = w11 == 0;
            w1 = w9 + w1;
            w6 = w9 + w6;
            w13 = w15;
            w9 -= z ? 1u : 0u;
            w11 = w12;
        } while (w1 <= w2);
        return;
    }

    u32 w17 = 0;
    u32 w20 = 0;
    do {
        const u32 w18 = w1 + w9 > w2 ? w10 - w1 : w9;
        u32 w7r = w17 * w8 + w6 - 1u;
        w7r = w17 != 0 ? w7r : 0xffffffffu;
        u32 w19;
        if (lead & 1u) {
            const bool none = w7r == 0xffffffffu;
            PutIndex(dst, w20, none ? w6 : w7r);
            const u32 w22 = none ? 1u : 0u;
            w19 = w18 - 1u;
            u32 w21;
            if (w19 <= w22) {
                w21 = w20 + 1u;
                if (w19 != w22) {
                    w20 = w21;
                    goto b5;
                }
            } else {
                u32 k = ~w22 + w18;
                u32 v = w6 + w22;
                do {
                    const u32 a = w20 + 1u;
                    w20 += 2u;
                    --k;
                    PutIndex(dst, a, v);
                    PutIndex(dst, w20, v);
                    ++v;
                } while (k != 0);
                w21 = w20 + 1u;
            }
            w20 += 2u;
            PutIndex(dst, w21, w19 + w6);
        } else {
            w19 = w18 - 1u;
        }
    b5: {
        u32 w21 = w6 + 1u;
        u32 w23 = w3;
        u32 w22 = w21 + w18;
        do {
            if (w17 != 0) {
                if (w20 != 0) {
                    PutIndex(dst, w20, kRestart);
                    PutIndex(dst, w20 + 1u, kRestart);
                    w20 += 2u;
                }
                const u32 w25 = w7r + w17;
                const u32 w26 = w6 + w18;
                const u32 pa[2] = {w7r, w25};
                const u32 pb[2] = {w6, w26};
                PutIndex(dst, w20 + 1u, flag ? w25 : w7r);
                PutIndex(dst, w20, pa[sel]);
                PutIndex(dst, w20 + 2u, pb[sel]);
                PutIndex(dst, w20 + 3u, flag ? w26 : w6);
                w20 += 4u;
            } else {
                if (w20 != 0) {
                    PutIndex(dst, w20, kRestart);
                    PutIndex(dst, w20 + 1u, kRestart);
                    w20 += 2u;
                }
                const u32 w25 = w6 + w18;
                const u32 pa[2] = {w6, w25};
                PutIndex(dst, w20 + 1u, flag ? w25 : w6);
                PutIndex(dst, w20, pa[sel]);
                w20 += 2u;
            }
            if (w19 != 0) {
                if (flag) {
                    u32 i = 0;
                    do {
                        const u32 pa[2] = {w21 + i, w22 + i};
                        PutIndex(dst, w20 + 1u, w22 + i);
                        PutIndex(dst, w20, pa[sel]);
                        w20 += 2u;
                        ++i;
                    } while (w19 != i);
                } else {
                    u32 a = w21;
                    u32 b = w22;
                    u32 k = w19;
                    do {
                        const u32 pa[2] = {a, b};
                        --k;
                        ++b;
                        PutIndex(dst, w20 + 1u, a);
                        ++a;
                        PutIndex(dst, w20, pa[sel]);
                        w20 += 2u;
                    } while (k != 0);
                }
            }
            ++w23;
            w6 += w18;
            w7r += w17;
            w22 += w18;
            w21 += w18;
        } while (w23 != w4);
    }
        const bool z = w17 == 0;
        w1 = w9 + w1;
        w6 = w6 + w9;
        w9 -= z ? 1u : 0u;
        w17 = w18;
    } while (w1 <= w2);
}

void GridIndices(const GridMesh* m, u16* dst, u32 x0, u32 x1, u32 y0, u32 y1, u32 base) {
    const u32 chunk = (m->flags & 1u) ? kChunk : 0u;
    if (y1 - y0 < x1 - x0) {
        StripIndices(dst, y0, y1, x0, x1, 0, base, chunk, 0);
    } else {
        StripIndices(dst, x0, x1, y0, y1, 1, base, chunk, 0);
    }
}

void GridMeshFill(GridMesh* m, u8* vertices, u16* indices) {
    const u32 baseVertex = m->base_vertex;
    const u32 firstIndex = m->first_index;
    m->flags |= kWritten;
    const u32 chunk = (m->flags & 1u) ? kChunk : 0u;
    GridWriteVertices(vertices + static_cast<u64>(baseVertex) * 8u, 0, 4, 8, m->cells_x, m->cells_y, 0, m->cells_x, 0,
                      m->cells_y, chunk);
    GridIndices(m, indices + firstIndex, 0, m->cells_x, 0, m->cells_y, 0);
}

u64 IndexBuffer::GetBufferAddress() const { return nvn::GetProcs().BufferGetAddress(buffer); }

s32 GridMesh::Draw(agl::DrawHolder& holder, s32 baseInstance) const {
    const s32 count = static_cast<s32>(index_count);
    if (count == 0) return 0;
    const nvn::Procs& nvn = nvn::GetProcs();
    const u64 address = indices->GetBufferAddress() + indices->index_size * first_index;
    const s32 baseVertex = static_cast<s32>(base_vertex);
    void* pCmd = holder.pCommands;
    if (baseInstance != 0) {
        nvn.CommandBufferDrawElementsInstanced(pCmd, indices->mode, indices->index_type, count, address, baseVertex, baseInstance, 1);
    } else if (baseVertex != 0) {
        nvn.CommandBufferDrawElementsBaseVertex(pCmd, indices->mode, indices->index_type, count, address, baseVertex);
    } else {
        nvn.CommandBufferDrawElements(pCmd, indices->mode, indices->index_type, count, address);
    }
    return count;
}

void GridMesh::BeginPrimitiveRestart(agl::DrawHolder& holder) const {
    nvn::GetProcs().CommandBufferSetPrimitiveRestart(holder.pCommands, 1, kRestart);
}
void GridMesh::EndPrimitiveRestart(agl::DrawHolder& holder) const {
    nvn::GetProcs().CommandBufferSetPrimitiveRestart(holder.pCommands, 0, 0);
}

RenderType RenderTypeOption(const char* modelName, const char* shapeName, u32* bit) {
    *bit = 0;
    if (!StrEqual(modelName, "TeraTerrain")) return RenderType::kNone;
    struct Entry {
        const char* name;
        u32 bit;
        RenderType type;
    };
    static constexpr Entry kShapes[] = {
        {"NormalNear", 0x1, RenderType::kNormal},
        {"NormalMiddle", 0x2, RenderType::kNormal},
        {"NormalFar", 0x4, RenderType::kNormal},
        {"DegeneracyX", 0x8, RenderType::kHiatusX},
        {"DegeneracyY", 0x10, RenderType::kHiatusY},
    };
    for (const Entry& en : kShapes) {
        if (StrEqual(shapeName, en.name)) {
            *bit = en.bit;
            return en.type;
        }
    }
    return RenderType::kNone;
}

const char* RenderTypeValue(RenderType t) {
    switch (t) {
        case RenderType::kNormal:
            return "tera_render_normal";
        case RenderType::kHiatusX:
            return "tera_render_hiatus_x";
        case RenderType::kHiatusY:
            return "tera_render_hiatus_y";
        case RenderType::kNone:
            break;
    }
    return nullptr;
}

}  // namespace tera
