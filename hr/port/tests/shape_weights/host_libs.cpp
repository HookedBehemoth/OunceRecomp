// The libs/ variant of host.cpp: runs nn::g3d::ShapeObj::CalculateBlendShape (libs/src/g3d/g3d_ShapeObj.cpp) on the
// cases emu.py wrote and compares with the engine's: the buffer regions after the run (outputs and sources) and the
// map / invalidate / flush log. The ShapeObj, the shape, its vertex data and key shapes are the engine's layouts,
// built from the case's values; nn::gfx::Buffer records carry the case's flags and the NVN buffer id as the handle.
//
// The log and every byte no float attribute covers must be equal. Differences are counted apart (not as "differ"):
//  - inexact: every differing byte lies in an element of a float (32_Float or 16_Float) output attribute whose engine
//    and libs values are near (libs adds the key shapes as key * weight + value without the engine's fused
//    multiply-add, so a 32-bit float sum can be a rounding away; and where a product overflows, the engine's fused
//    sum can stay infinite where libs's unfused one meets the opposite infinity and gives NaN: both non-finite counts
//    as near);
//  - denormal 32_Float sums: at most the smallest denormal apart per key shape (an unfused product is rounded to a
//    multiple of it first; case 1895 of seed 4: half an odd number, then a sum that cancels);
//  - out of range: an integer attribute blended with a weight whose product with the format's largest value is not
//    a finite value within s32 (the engine's fcvtzs saturates, a C++ conversion of such a value is undefined; x86
//    gives 0x80000000). Real weights are within [-1, 1].
// Build and run: LIBS=1 hr/port/tests/run.sh shape_weights [seed]
#include <bit>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "nn/g3d/g3d_ShapeObj.h"
#include "nn/util/util_Float16.h"
#include "port/tests/libs_compare.h"

namespace {

constexpr int kNBI = 5, kNC = 3, kNBX = 80, kNA = 8, kNK = 5, kRsz = 0x400;
constexpr int kNReg = kNBI * kNC + kNBI;
constexpr uint64_t kNvn0 = 0x1000;

struct LogEntry {
    uint32_t kind;
    uint64_t nvn, off, size;
    bool operator==(const LogEntry&) const = default;
};
std::vector<LogEntry> g_log;
uint8_t g_reg[kNReg * kRsz];

uint64_t Id(void* pHandle) { return reinterpret_cast<uintptr_t>(pHandle); }

/// The engine's ShapeObj layout (the libs object is filled by copying it, as engine memory is handed over)
struct ShapeObjImage {
    const nn::g3d::ResShape* pRes;
    uint32_t flags;
    uint8_t bytes0c[4];
    uint8_t reserved10[0x10];
    void* pShapeBlockArray;
    const float* pBlendWeightArray;
    uint8_t reserved30[0x18];
    const nn::gfx::Buffer* const* ppBlendShapeBufferArray;
    const void* pUserArea;
    uint64_t userAreaSize;
    uint8_t reserved60[0x10];
};
static_assert(sizeof(ShapeObjImage) == sizeof(nn::g3d::ShapeObj));

/// An nn::gfx::Buffer record: the flags byte at +1, the NVN buffer at +8
nn::gfx::Buffer MakeBuffer(uint8_t flags, uint64_t nvn) {
    uint8_t bytes[sizeof(nn::gfx::Buffer)] = {};
    bytes[1] = flags;
    std::memcpy(bytes + 8, &nvn, 8);
    nn::gfx::Buffer b;
    std::memcpy(static_cast<void*>(&b), bytes, sizeof bytes);
    return b;
}

bool IsFloatFormat(uint32_t format, int* pSize) {
    switch (format) {
    case 0xa05: case 0x1205: case 0x1505: *pSize = 2; return true;
    case 0x1405: case 0x1705: case 0x1805: case 0x1905: *pSize = 4; return true;
    default: return false;
    }
}

}  // namespace

namespace nn::gfx::detail {
void* MapBufferHandle(void* pHandle) {
    g_log.push_back({0, Id(pHandle), 0, 0});
    const uint64_t k = Id(pHandle) - kNvn0;
    if (k >= (uint64_t)kNReg) std::abort();
    return g_reg + kRsz * k;
}
void FlushBufferHandle(void* pHandle, isize offset, usize size) { g_log.push_back({2, Id(pHandle), (uint64_t)offset, size}); }
void InvalidateBufferHandle(void* pHandle, isize offset, usize size) {
    g_log.push_back({1, Id(pHandle), (uint64_t)offset, size});
}
}  // namespace nn::gfx::detail

int main(int argc, char** argv) {
    libs_compare::hasAddresses = false;   // (only named floats are compared by near, and the inputs make tiny ones)
    if (argc < 2) return 2;
    FILE* f = std::fopen(argv[1], "rb");
    if (!f) return 2;
    auto rd = [&](void* p, size_t sz) { if (std::fread(p, sz, 1, f) != 1) std::exit(2); };
    uint32_t n = 0, bad = 0, inexact = 0, outOfRange = 0, denormals = 0;
    rd(&n, 4);
    for (uint32_t ci = 0; ci < n; ci++) {
        uint8_t flags, nkeys, nb, bidx[kNBI], present[kNBI], out_flags[kNBI][kNC], src_flags[kNBI];
        uint32_t copy, count, sizes[kNBI];
        int32_t strides[kNBI];
        rd(&flags, 1); rd(&copy, 4); rd(&nkeys, 1); rd(&nb, 1); rd(&count, 4);
        rd(bidx, sizeof bidx); rd(present, sizeof present); rd(out_flags, sizeof out_flags); rd(src_flags, sizeof src_flags);
        rd(sizes, sizeof sizes); rd(strides, sizeof strides);
        nn::g3d::ResVertexAttr attrs[kNA];
        for (auto& a : attrs) {
            uint32_t format;
            uint16_t offset;
            uint8_t js;
            rd(&format, 4); rd(&offset, 2); rd(&js, 1);
            a.format = static_cast<nn::gfx::AttributeFormat>(format);
            a.offset = offset;
            a.bufferIndex = bidx[js];
        }
        nn::g3d::ResKeyShape keyShapes[kNK];
        static_assert(sizeof keyShapes == 20 * kNK);
        float weights[4];
        rd(keyShapes, sizeof keyShapes); rd(weights, sizeof weights); rd(g_reg, sizeof g_reg);
        std::vector<uint8_t> e_reg(sizeof g_reg);
        rd(e_reg.data(), e_reg.size());
        uint32_t nlog;
        rd(&nlog, 4);
        std::vector<LogEntry> e_log(nlog);
        for (auto& e : e_log) { rd(&e.kind, 4); rd(&e.nvn, 8); rd(&e.off, 8); rd(&e.size, 8); }

        // the per-buffer-index tables (unlisted indices: null / 0, as in emu.py's zeroed region)
        nn::gfx::Buffer outs[kNBI][kNC], srcs[kNBI];
        const nn::gfx::Buffer* out_ptr[kNBX] = {};
        const nn::gfx::Buffer* src_ptr[kNBX] = {};
        nn::gfx::BufferInfoData infos[kNBX];
        nn::gfx::VertexBufferStateInfoData states[kNBX];
        for (int j = 0; j < kNBI; j++) {
            for (int c = 0; c < kNC; c++) outs[j][c] = MakeBuffer(out_flags[j][c], kNvn0 + j * kNC + c);
            srcs[j] = MakeBuffer(src_flags[j], kNvn0 + kNBI * kNC + j);
            if (present[j]) out_ptr[bidx[j]] = outs[j];
            src_ptr[bidx[j]] = &srcs[j];
            infos[bidx[j]].size = sizes[j];
            states[bidx[j]].stride = strides[j];
        }
        nn::g3d::ResVertex vertex;
        vertex.pVertexAttrArray = attrs;
        vertex.ppVertexBufferArray = src_ptr;
        vertex.pVertexBufferInfoArray = infos;
        vertex.pVertexBufferStateInfoArray = states;
        vertex.vertexBufferCount = nb;
        vertex.vertexCount = count;
        nn::g3d::ResShape res;
        res.pVertex = &vertex;
        res.pKeyShapeArray = keyShapes;
        res.keyShapeCount = nkeys;
        ShapeObjImage image = {};
        image.pRes = &res;
        image.flags = flags;
        image.pBlendWeightArray = weights;
        image.ppBlendShapeBufferArray = out_ptr;
        nn::g3d::ShapeObj shape;
        std::memcpy(static_cast<void*>(&shape), &image, sizeof image);

        g_log.clear();
        shape.CalculateBlendShape(copy);

        if (g_log == e_log && !std::memcmp(g_reg, e_reg.data(), sizeof g_reg)) continue;

        // out of range: a blended integer attribute with a weight past s32 at the format's largest value
        bool range = false;
        if (flags & 2) {
            for (int slot = 0; slot < 18; slot++) {
                const uint8_t idx = keyShapes[0].targetAttribIndices[slot];
                if (!idx) continue;
                int size;
                if (IsFloatFormat(attrs[idx - 1].format, &size)) continue;
                for (int k = 0; k < nkeys; k++) {
                    if (!keyShapes[k].targetAttribIndices[slot] || std::fabs(weights[k]) < 0.001f) continue;
                    if (!(std::fabs(weights[k]) * 65535.0f < 2147483648.0f)) range = true;
                }
            }
        }

        // inexact: every differing byte inside a near element of a float output attribute
        bool near = g_log == e_log;
        for (int r = 0; near && r < kNReg; r++) {
            for (int b = 0; near && b < kRsz; b++) {
                const int at = r * kRsz + b;
                if (g_reg[at] == e_reg[at]) continue;
                bool covered = false;
                const int j = r / kNC, c = r % kNC;
                if (r >= kNBI * kNC || c != (int)copy) { near = false; break; }
                for (int slot = 0; slot < 18 && !covered; slot++) {
                    const uint8_t idx = keyShapes[0].targetAttribIndices[slot];
                    if (!idx || attrs[idx - 1].bufferIndex != bidx[j]) continue;
                    int size;
                    if (!IsFloatFormat(attrs[idx - 1].format, &size)) continue;
                    const int comps = nn::g3d::ShapeObj::GetVertexFormatComponentCount(attrs[idx - 1].format);
                    for (uint32_t v = 0; v < count && !covered; v++) {
                        for (int k = 0; k < comps && !covered; k++) {
                            const int e = attrs[idx - 1].offset + strides[j] * (int)v + size * k;
                            if (b < e || b >= e + size || e + size > kRsz) continue;
                            float x, y;
                            if (size == 4) {
                                uint32_t gx, gy;
                                std::memcpy(&gx, g_reg + r * kRsz + e, 4);
                                std::memcpy(&gy, e_reg.data() + r * kRsz + e, 4);
                                const float fx = std::bit_cast<float>(gx), fy = std::bit_cast<float>(gy);
                                // (denormals: an unfused product loses up to half of the smallest denormal, per key shape)
                                const bool tiny = std::fabs(fx) < 0x1p-126f && std::fabs(fy) < 0x1p-126f &&
                                                  std::fabs(fx - fy) <= nkeys * 0x1p-149f;
                                denormals += tiny && fx != fy;
                                covered = tiny || libs_compare::near(gx, gy) || (!std::isfinite(fx) && !std::isfinite(fy));
                            } else {
                                uint16_t hx, hy;
                                std::memcpy(&hx, g_reg + r * kRsz + e, 2);
                                std::memcpy(&hy, e_reg.data() + r * kRsz + e, 2);
                                x = nn::util::ConvertFloat16ToFloat32(hx);
                                y = nn::util::ConvertFloat16ToFloat32(hy);
                                covered = (std::isnan(x) && std::isnan(y)) || x == y ||
                                          std::fabs(x - y) <= 1e-3f * std::fmax(std::fabs(x), std::fabs(y));
                            }
                        }
                    }
                }
                if (!covered) near = false;
            }
        }
        if (near) { inexact++; continue; }
        if (range) { outOfRange++; continue; }
        if (bad++ < 10) {
            int first = -1;
            for (size_t i = 0; i < sizeof g_reg; i++) if (g_reg[i] != e_reg[i]) { first = (int)i; break; }
            std::printf("case %u differs (keys %u, count %u, first byte %d: %02x / %02x, log %zu / %zu)\n", ci, nkeys,
                        count, first, first >= 0 ? g_reg[first] : 0, first >= 0 ? e_reg[first] : 0, g_log.size(),
                        e_log.size());
        }
    }
    std::printf("out of range: %u cases (integer attributes with weights past s32, counted apart)\n", outOfRange);
    std::printf("denormals: %u bytes in values the rounding of a denormal moves\n", denormals);
    libs_compare::summary(n, bad, inexact);
    return bad != 0;
}
