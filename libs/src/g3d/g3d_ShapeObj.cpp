#include "nn/g3d/g3d_ShapeObj.h"

#include "nn/util/util_BitUtil.h"
#include "nn/util/util_Memory.h"

namespace nn::g3d {

namespace {

inline u32 FloatToBits(f32 v) {
    u32 u = 0;
    nn::util::CopyMemory(&u, &v, sizeof(u));
    return u;
}

inline f32 BitsToFloat(u32 u) {
    f32 v = 0.0f;
    nn::util::CopyMemory(&v, &u, sizeof(v));
    return v;
}

template <typename T>
inline T LoadValue(const u8* p) {
    T v{};
    nn::util::CopyMemory(&v, p, sizeof(v));
    return v;
}

template <typename T>
inline void StoreValue(u8* p, T v) {
    nn::util::CopyMemory(p, &v, sizeof(v));
}

inline f32 Float4Lane(const nn::util::Float4& v, s32 r) {
    switch (r) {
    case 0: return v.x;
    case 1: return v.y;
    case 2: return v.z;
    default: return v.w;
    }
}

inline bool IsNaN(f32 v) {
    return (FloatToBits(v) & 0x7fffffffu) > 0x7f800000u;
}

inline s32 TruncateFloatToS32(f32 v) {
    if (IsNaN(v)) return 0;
    if (v >= 2147483648.0f) return 2147483647;
    if (v <= -2147483648.0f) return static_cast<s32>(0x80000000u);
    return static_cast<s32>(v);
}

inline f32 HalfToFloat(s32 h) {
    const u32 u = static_cast<u32>(h);
    u32 w4 = u << 16;
    u32 w20 = (u & 0x1ffu) << 13;
    const u32 mant = u & 0x3ffu;
    const u32 e = u & 0x7c00u;
    const u32 sign = w4 & 0x80000000u;
    w4 |= 0x7f800000u;
    const u32 lz = static_cast<u32>(nn::util::CountLeadingZeros(mant));
    w20 = w20 | sign | 0x7fc00000u;
    const u32 w23 = lz - 8u;
    const u32 infNan = (mant == 0u) ? w4 : w20;
    u32 norm = (u & 0x3ffu) << 13;
    u32 w21 = mant << (w23 & 31u);
    const u32 w22 = (sign | 0x43000000u) - (lz << 23);
    norm = norm + (e << 13);
    w21 = (w21 & 0x7fffffu) | w22;
    u32 r = (mant == 0u) ? sign : w21;
    norm = norm + sign + 0x38000000u;
    if (e != 0u) r = norm;
    if (e == 0x7c00u) r = infNan;
    return BitsToFloat(r);
}

inline u16 FloatToHalf(f32 f) {
    const u32 b = FloatToBits(f);
    const u32 a = b & 0x7fffffffu;
    u32 r = 0u;
    if (((b >> 23) & 0xffu) > 0x8eu) {
        r = (a < 0x7f800001u) ? 0x7c00u : (0x7e00u | ((b >> 13) & 0x1ffu));
    } else if ((a >> 23) >= 0x71u) {
        r = (a + ((b >> 13) & 1u) + 0xc8000fffu) >> 13;
    } else {
        const u32 t = (b >> 23) | 0xffffff80u;
        if (t >= 0xffffffe6u) {
            const u32 sh = static_cast<u32>(-2 - static_cast<s32>(t));
            const u32 m = ~(0xffffffffu << (static_cast<u32>(-3 - static_cast<s32>(t)) & 31u));
            const u32 w19 = 0x800000u | (b & 0x7fffffu);
            r = (w19 + m + ((w19 >> (sh & 31u)) & 1u)) >> (sh & 31u);
        } else {
            r = 0u;
        }
    }
    return static_cast<u16>(r | ((b >> 31) << 15));
}

struct BlendKernelArgs {
    u8* pDst;
    u64 dstOffset;
    s64 dstStride;
    const u8* pSrc;
    u64 srcOffset;
    s64 srcStride;
    s32 comps;
    u32 count;
    f32 weight;
};

template <typename S, typename U, bool kAdd>
void KernelInt(const BlendKernelArgs& a) {
    if (a.count == 0u || a.comps < 1) return;
    u8* d = a.pDst + a.dstOffset;
    const u8* s = a.pSrc + a.srcOffset;
    for (u32 v = 0; v != a.count; ++v) {
        for (s32 c = 0; c < a.comps; ++c) {
            const f32 x = static_cast<f32>(LoadValue<S>(s + sizeof(S) * static_cast<usize>(c)));
            const s32 p = TruncateFloatToS32(a.weight * x);
            if constexpr (kAdd) {
                const u32 prev = static_cast<u32>(LoadValue<U>(d + sizeof(U) * static_cast<usize>(c)));
                StoreValue<U>(d + sizeof(U) * static_cast<usize>(c), static_cast<U>(prev + static_cast<u32>(p)));
            } else {
                StoreValue<U>(d + sizeof(U) * static_cast<usize>(c), static_cast<U>(p));
            }
        }
        d += a.dstStride;
        s += a.srcStride;
    }
}

template <bool kAdd>
void KernelHalf(const BlendKernelArgs& a) {
    if (a.count == 0u || a.comps < 1) return;
    u8* d = a.pDst + a.dstOffset;
    const u8* s = a.pSrc + a.srcOffset;
    for (u32 v = 0; v != a.count; ++v) {
        for (s32 c = 0; c < a.comps; ++c) {
            f32 r = a.weight * HalfToFloat(LoadValue<s16>(s + 2 * static_cast<usize>(c)));
            if constexpr (kAdd) {
                r = r + HalfToFloat(LoadValue<s16>(d + 2 * static_cast<usize>(c)));
            }
            StoreValue<u16>(d + 2 * static_cast<usize>(c), FloatToHalf(r));
        }
        d += a.dstStride;
        s += a.srcStride;
    }
}

template <s32 kFixed, bool kAdd>
void KernelFloat(const BlendKernelArgs& a) {
    if (a.count == 0u) return;
    if (kFixed == 0 && a.comps < 1) return;
    const s32 n = kFixed ? kFixed : a.comps;
    u8* d = a.pDst + a.dstOffset;
    const u8* s = a.pSrc + a.srcOffset;
    for (u32 v = 0; v != a.count; ++v) {
        f32 x[4];
        f32 y[4];
        for (s32 c = 0; c < n; ++c) {
            if constexpr (kFixed != 0) {
                x[c] = LoadValue<f32>(s + 4 * static_cast<usize>(c));
                if constexpr (kAdd) {
                    y[c] = LoadValue<f32>(d + 4 * static_cast<usize>(c));
                }
            } else {
                const f32 sx = LoadValue<f32>(s + 4 * static_cast<usize>(c));
                const f32 res = kAdd
                    ? (sx * a.weight + LoadValue<f32>(d + 4 * static_cast<usize>(c)))
                    : (a.weight * sx);
                StoreValue<f32>(d + 4 * static_cast<usize>(c), res);
            }
        }
        if constexpr (kFixed != 0) {
            for (s32 c = 0; c < n; ++c) {
                const f32 res = kAdd ? (x[c] * a.weight + y[c]) : (a.weight * x[c]);
                StoreValue<f32>(d + 4 * static_cast<usize>(c), res);
            }
        }
        d += a.dstStride;
        s += a.srcStride;
    }
}

template <bool kAdd>
void Kernel1010102(const BlendKernelArgs& a) {
    if (a.count == 0u) return;
    u8* d = a.pDst + a.dstOffset;
    const u8* s = a.pSrc + a.srcOffset;
    for (u32 v = 0; v != a.count; ++v) {
        const u32 sw = LoadValue<u32>(s);
        const u32 dw = kAdd ? LoadValue<u32>(d) : 0u;
        u32 out = 0u;
        for (s32 c = 0; c < 3; ++c) {
            const s32 field = static_cast<s32>(sw << (22 - 10 * c)) >> 22;
            u32 p = static_cast<u32>(TruncateFloatToS32(a.weight * static_cast<f32>(field)));
            if constexpr (kAdd) {
                p += dw >> (10 * c);
            }
            out |= (p & 0x3ffu) << (10 * c);
        }
        StoreValue<u32>(d, out);
        d += a.dstStride;
        s += a.srcStride;
    }
}

template <bool kAdd>
void DispatchBlend(BlendKernelArgs a, u32 format) {
    a.comps = ShapeObj::GetVertexFormatComponentCount(format);
    if (a.comps <= 0) return;

    switch (format) {
    case 0x201: case 0x203: case 0x901: case 0x903: case 0xb01: case 0xb03:
        KernelInt<u8, u8, kAdd>(a);
        break;
    case 0x202: case 0x902: case 0xb02:
        KernelInt<s8, u8, kAdd>(a);
        break;
    case 0xa01: case 0x1201: case 0x1501:
        KernelInt<u16, u16, kAdd>(a);
        break;
    case 0x1202:
        KernelInt<s16, u16, kAdd>(a);
        break;
    case 0xa05: case 0x1205: case 0x1505:
        KernelHalf<kAdd>(a);
        break;
    case 0x1405: case 0x1705:
        KernelFloat<0, kAdd>(a);
        break;
    case 0x1805:
        KernelFloat<3, kAdd>(a);
        break;
    case 0x1905:
        KernelFloat<4, kAdd>(a);
        break;
    case 0xe02:
        Kernel1010102<kAdd>(a);
        break;
    default:
        break;
    }
}

inline u64 RowDirtyBit(s32 row, s32 copy) {
    return MemberDirtyBit(ShapeMemberTable::SingleMemberBits + row, copy);
}

inline u64 RowDirtyBitsAll(s32 row) {
    return RowDirtyBit(row, 0) | RowDirtyBit(row, 1) | RowDirtyBit(row, 2);
}

constexpr u64 SeedDirtyAllCopies =
    MemberDirtyBit(ShapeMemberTable::Member_Seed, 0) |
    MemberDirtyBit(ShapeMemberTable::Member_Seed, 1) |
    MemberDirtyBit(ShapeMemberTable::Member_Seed, 2);

inline u64 UpdateInstanceRowDirty(u64 x, s32 row, u32 next) {
    x &= ~RowDirtyBitsAll(row);
    if (next == 0u) return x | RowDirtyBit(row, 1) | RowDirtyBit(row, 2);
    if ((next & 0xffu) == 1u) return x | RowDirtyBit(row, 0) | RowDirtyBit(row, 2);
    return x | RowDirtyBit(row, 0) | RowDirtyBit(row, 1);
}

inline u64 UpdateUnitRowDirty(u64 x, s32 row, u32 next) {
    if (next == 0u) return (x & ~(RowDirtyBit(row, 0) | RowDirtyBit(row, 1))) | RowDirtyBit(row, 1) | RowDirtyBit(row, 2);
    if (next == 1u) return (x & ~(RowDirtyBit(row, 0) | RowDirtyBit(row, 1))) | RowDirtyBit(row, 0) | RowDirtyBit(row, 2);
    if (next == 2u) return (x | RowDirtyBit(row, 0) | RowDirtyBit(row, 1)) & ~RowDirtyBit(row, 2);
    return x | RowDirtyBitsAll(row);
}

inline u16 UpdateRingWrittenMask(u32 h) {
    constexpr u32 kWrittenMask = 7u << RingState::WrittenShift;
    return static_cast<u16>((h & ~kWrittenMask & 0xffffu) |
                            (~(0xffffffffu << ((h >> RingState::CountShift) & 3u)) << RingState::WrittenShift));
}

inline s32 GetUnitShapeCount(const ShapeUnit& unit) {
    return unit.countIsDefault ? static_cast<s32>(unit.shapeCount) : unit.countOverride;
}

void WriteInstanceRow(ShapeInstance& inst,
                      const ShapeMemberTable& table,
                      s32 row,
                      const u32 words[4]) {
    const u32 h88 = inst.ring;
    const u32 next = RingNext(h88);
    const u32 slot = ((h88 >> RingState::CountShift) & 3u) * inst.ringIndex + next;
    if (inst.pRingBuffer) {
        if (u8* pBlk = inst.pRingBuffer->MapBlock(slot)) {
            const u32 off = table.offset[ShapeMemberTable::Member_Rows] +
                            ShapeMemberTable::RowStride * static_cast<u32>(row);
            nn::util::CopyMemory(pBlk + off, words, 16);
        }
        inst.pRingBuffer->FlushBlock(slot);
    }
    inst.dirty = UpdateInstanceRowDirty(inst.dirty, row, next);
    inst.flags = static_cast<u16>(inst.flags | ShapeInstance::Flag_SeedStored);
}

void WriteUnitRow(ShapeUnit& unit,
                  const ShapeMemberTable& table,
                  s32 row,
                  const u32 words[4]) {
    const s32 count = GetUnitShapeCount(unit);
    u32 h = unit.ring;
    if (count >= 1) {
        u32 r = static_cast<u8>(unit.ring);
        const u32 off = table.offset[ShapeMemberTable::Member_Rows] +
                        ShapeMemberTable::RowStride * static_cast<u32>(row);
        for (u32 s = 0; s != static_cast<u32>(count); ++s) {
            ShapeObj& item = unit.pItems[s];
            const u32 next = RingNext(r);
            const u32 copyCount = item.GetCopyCount();
            if (copyCount != 0u) {
                for (u32 c = 0; c < copyCount; ++c) {
                    const s32 slotIdx = item.IsPerView()
                        ? static_cast<s32>(c * item.GetViewStride() + next)
                        : static_cast<s32>(next);
                    if (nn::gfx::Buffer* pSlot = item.GetShapeBlockSlot(slotIdx)) {
                        if (auto* pBlk = static_cast<u8*>(pSlot->Map())) {
                            nn::util::CopyMemory(pBlk + off, words, 16);
                        }
                        pSlot->FlushMappedRange(0, ShapeObj::WorldBlockFlushSize);
                    }
                }
            }
            unit.pDirty[2 * s] = UpdateUnitRowDirty(unit.pDirty[2 * s], row, next);
            h = UpdateRingWrittenMask(unit.ring);
            unit.ring = static_cast<u16>(h);
            r = h & 0xffu;
        }
    }
    unit.ring = UpdateRingWrittenMask(h);
}

inline void PackFloatRow(u32 outWords[4], f32 a, f32 b, f32 c, f32 d) {
    outWords[0] = FloatToBits(a);
    outWords[1] = FloatToBits(b);
    outWords[2] = FloatToBits(c);
    outWords[3] = FloatToBits(d);
}

}  // namespace

// ---- ShapeObj ---------------------------------------------------------------

s32 ShapeObj::GetVertexFormatComponentCount(u32 format) {
    switch (format) {
    case 0x201: case 0x202: case 0x203: case 0xa01: case 0xa05: case 0x1405:
        return 1;
    case 0x901: case 0x902: case 0x903: case 0x1201: case 0x1202: case 0x1205: case 0x1705:
        return 2;
    case 0xe02: case 0x1805:
        return 3;
    case 0xb01: case 0xb02: case 0xb03: case 0x1501: case 0x1505: case 0x1905:
        return 4;
    default:
        return 0;
    }
}

void ShapeObj::WriteWorldBlock(void* pOutBlock, const nn::util::MatrixColumnMajor4x3f& worldMtx) const {
    if (!pOutBlock || !m_pRes) return;

    auto* pBlk = static_cast<u8*>(pOutBlock);
    const u32 word30 = m_pRes->blockWord30;
    nn::util::CopyMemory(pBlk + 0x30, &word30, sizeof(word30));

    f32 rows[12];
    for (s32 r = 0; r < 3; ++r) {
        for (s32 j = 0; j < 4; ++j) {
            rows[4 * r + j] = Float4Lane(worldMtx.c[j], r);
        }
    }
    nn::util::CopyMemory(pBlk + 0x00, rows, sizeof(rows));

    const s64 sz = static_cast<s64>(m_StagingSize << 30) >> 30;
    const usize copyBytes = static_cast<usize>(static_cast<u64>(sz) & ~3ull);
    if (copyBytes > 0 && m_pStaging) {
        nn::util::CopyMemory(pBlk + 0x40, m_pStaging, copyBytes);
    }
}

void ShapeObj::CalculateWorldBlock(u32 viewIndex,
                                   const nn::util::MatrixColumnMajor4x3f& worldMtx,
                                   u32 copyIndex) {
    if (m_Enabled == 0) return;

    nn::gfx::Buffer* pSlot = nullptr;
    if ((static_cast<u8>(m_Flags) & Flag_HasSlots) != 0) {
        const s32 idx = m_PerView
            ? static_cast<s32>(viewIndex * m_ViewStride + copyIndex)
            : static_cast<s32>(copyIndex);
        pSlot = m_pShapeBlocks ? &m_pShapeBlocks[idx] : nullptr;
    }

    if (pSlot) {
        if (void* pBlk = pSlot->Map()) {
            WriteWorldBlock(pBlk, worldMtx);
        }
        pSlot->FlushMappedRange(0, WorldBlockFlushSize);
    }
}

void ShapeObj::CalculateKeyShape(u32 copyIndex) const {
    if ((static_cast<u8>(m_Flags) & Flag_KeyShapeEnabled) == 0) return;
    if (!m_pRes || !m_pRes->pVertex || !m_pRes->pKeyTable || !m_ppKeyShapeOutputBuffers) return;

    const s64 c = static_cast<s32>(copyIndex);
    const ResVertex& vd = *m_pRes->pVertex;
    u64 touched[4] = {};

    for (s32 slot = 0; slot != KeyShapeSlotCount; ++slot) {
        const u8 idx = m_pRes->pKeyTable[slot];
        if (!idx) continue;

        const ResVertexAttr& attr = vd.pAttrs[static_cast<u32>(idx - 1)];
        const u32 bi = attr.bufferIndex;
        const nn::gfx::Buffer* pOut = m_ppKeyShapeOutputBuffers[bi];
        if (!pOut) continue;

        const nn::gfx::Buffer& ob = pOut[c];
        auto* pDst = static_cast<u8*>(ob.Map());
        const u64 bit = 1ull << (bi & 63u);
        if ((touched[bi >> 6] & bit) == 0u) {
            touched[bi >> 6] |= bit;
        }

        const u32 keys = m_pRes->keyShapeCount;
        if (keys == 0u || !m_pBlendWeights) continue;

        const u32 format = attr.format;
        const u64 baseOff = attr.offset;
        const s64 baseStride = vd.pBufferStrides[bi];
        bool first = true;

        for (u32 k = 0; k != keys; ++k) {
            const f32 w = m_pBlendWeights[k];
            const f32 aw = BitsToFloat(FloatToBits(w) & 0x7fffffffu);
            if (aw < BitsToFloat(0x3a83126fu)) continue;

            const u8 kidx = m_pRes->pKeyTable[slot + KeyShapeRowBytes * static_cast<s32>(k)];
            if (!kidx) continue;

            const ResVertexAttr& kattr = vd.pAttrs[static_cast<u32>(kidx - 1)];
            const u32 kb = kattr.bufferIndex;
            const nn::gfx::Buffer& sb = *vd.ppSourceBuffers[kb];
            const BlendKernelArgs args{
                pDst,
                baseOff,
                baseStride,
                static_cast<const u8*>(sb.Map()),
                kattr.offset,
                static_cast<s64>(vd.pBufferStrides[kb]),
                0,
                vd.vertexCount,
                w,
            };
            if (first) {
                DispatchBlend<false>(args, format);
            } else {
                DispatchBlend<true>(args, format);
            }
            first = false;
        }
    }

    const u32 nb = vd.bufferCount;
    for (u32 i = 0; i != nb; ++i) {
        if (((touched[i >> 6] >> (i & 63u)) & 1u) == 0u) continue;
        const nn::gfx::Buffer& ob = m_ppKeyShapeOutputBuffers[i][c];
        ob.FlushMappedRange(0, vd.pBufferSizes[i]);
    }
}

// ---- LOD & seed writes ------------------------------------------------------

void WriteShapeUnitSeed(f32 seed,
                        ShapeUnit& unit,
                        const ShapeMemberTable& table) {
    const s32 count = GetUnitShapeCount(unit);
    if (count >= 1) {
        for (u32 s = 0; s != static_cast<u32>(count); ++s) {
            ShapeObj& item = unit.pItems[s];
            u64& dirty = unit.pDirty[2 * s];
            const u32 next = RingNext(static_cast<u8>(unit.ring));
            const u32 copyCount = item.GetCopyCount();
            if (copyCount != 0u) {
                const u32 off = table.offset[ShapeMemberTable::Member_Seed];
                for (u32 c = 0; c < copyCount; ++c) {
                    const s32 slotIdx = item.IsPerView()
                        ? static_cast<s32>(c * item.GetViewStride() + next)
                        : static_cast<s32>(next);
                    if (nn::gfx::Buffer* pSlot = item.GetShapeBlockSlot(slotIdx)) {
                        if (auto* pBlk = static_cast<u8*>(pSlot->Map())) {
                            nn::util::CopyMemory(pBlk + off, &seed, sizeof(seed));
                        }
                        pSlot->FlushMappedRange(0, ShapeObj::WorldBlockFlushSize);
                    }
                }
            }
            u64 x = dirty & ~SeedDirtyAllCopies;
            if (next == 1u) {
                x |= MemberDirtyBit(ShapeMemberTable::Member_Seed, 0) |
                     MemberDirtyBit(ShapeMemberTable::Member_Seed, 2);
            } else if ((next & 0xffu) == 0u) {
                x |= MemberDirtyBit(ShapeMemberTable::Member_Seed, 1) |
                     MemberDirtyBit(ShapeMemberTable::Member_Seed, 2);
            } else {
                x |= MemberDirtyBit(ShapeMemberTable::Member_Seed, 0) |
                     MemberDirtyBit(ShapeMemberTable::Member_Seed, 1);
            }
            dirty = x;
        }
    }
    unit.ring = UpdateRingWrittenMask(unit.ring);
}

void StoreShapeInstanceSeed(ShapeInstance& inst,
                            const ShapeMemberTable& table) {
    const f32 seed = static_cast<f32>(inst.placementHash) * 0x1p-32f;
    const u32 h88 = inst.ring;
    const u32 next = RingNext(h88);
    const u32 slot = ((h88 >> RingState::CountShift) & 3u) * inst.ringIndex + next;
    if (inst.pRingBuffer) {
        if (u8* pBlk = inst.pRingBuffer->MapBlock(slot)) {
            nn::util::CopyMemory(pBlk + table.offset[ShapeMemberTable::Member_Seed], &seed, sizeof(seed));
        }
        inst.pRingBuffer->FlushBlock(slot);
    }
    u64 x = inst.dirty & ~SeedDirtyAllCopies;
    if (next == 0u) {
        x |= MemberDirtyBit(ShapeMemberTable::Member_Seed, 1) |
             MemberDirtyBit(ShapeMemberTable::Member_Seed, 2);
    } else if ((next & 0xffu) == 1u) {
        x |= MemberDirtyBit(ShapeMemberTable::Member_Seed, 0) |
             MemberDirtyBit(ShapeMemberTable::Member_Seed, 2);
    } else {
        x |= MemberDirtyBit(ShapeMemberTable::Member_Seed, 0) |
             MemberDirtyBit(ShapeMemberTable::Member_Seed, 1);
    }
    inst.dirty = x;
    inst.flags = static_cast<u16>(inst.flags | ShapeInstance::Flag_SeedStored);
}

void WriteShapeBlockLodSeed(LodSeedList& list,
                            const ShapeMemberTable& table) {
    if (list.count == 0 || !list.pEntries) return;

    LodSeedEntry* const pEnd = list.pEntries + static_cast<s64>(list.count);
    for (LodSeedEntry* pEntry = list.pEntries; pEntry != pEnd; ++pEntry) {
        ShapeInstance& inst = *pEntry->pInstance;
        LodSeedPlacement& p = *pEntry->pPlacement;

        f32 hi[3];
        f32 lo[3];
        bool fromRadius = (p.pBounds == nullptr);
        if (!fromRadius) {
            const LodSeedBounds& b = *p.pBounds;
            for (s32 i = 0; i < 3; ++i) {
                hi[i] = b.boxMax[i];
                lo[i] = b.boxMin[i];
            }
            fromRadius = (lo[0] == 0.0f && lo[1] == 0.0f && lo[2] == 0.0f &&
                          hi[0] == 0.0f && hi[1] == 0.0f && hi[2] == 0.0f);
        }
        if (fromRadius) {
            const f32 r = inst.pSphere[3];
            for (s32 i = 0; i < 3; ++i) {
                hi[i] = r;
                lo[i] = -r;
            }
        }

        u32 gip[4];
        for (s32 i = 0; i < 4; ++i) {
            gip[i] = FloatToBits(p.generalInstanceParams[i]);
        }

        LodSeedUnit* pUnit = p.pUnit;
        const f32 seed = static_cast<f32>(inst.placementHash) * 0x1p-32f;

        f32 fog = 0.0f;
        bool toInstance = true;
        if (pUnit) {
            if (pUnit->pInfo) {
                LodSeedUnitInfo& info = *pUnit->pInfo;
                if (((info.flags >> LodSeedUnitInfo::Flag_WaterFogTypeBit) & 1u) != 0u) {
                    fog = static_cast<f32>(p.waterFogType);
                }
                info.lodStartDistCoef = p.lodStartDistCoef;
                info.lodMaxLevelDistScale = p.lodMaxLevelDistScale;
            }
            toInstance = pUnit->hasInstanceSet;
        }

        const f32 sx = inst.scale[0];
        const f32 sy = inst.scale[1];
        const f32 sz = inst.scale[2];
        const f32 mxz = (sx > sz) ? sx : sz;
        const f32 myz = (sy > sz) ? sy : sz;
        const f32 smax = (sx > sy) ? mxz : myz;

        u32 r1[4];
        u32 r2[4];
        u32 r3[4];
        u32 r5[4];
        u32 r6[4];
        PackFloatRow(r1, sx, sy, sz, smax);
        PackFloatRow(r2, lo[0], lo[1], lo[2], 0.0f);
        PackFloatRow(r3, hi[0], hi[1], hi[2], 0.0f);
        r5[0] = p.row5[0];
        r5[1] = p.row5[1];
        r5[2] = p.row5[2];
        r5[3] = FloatToBits(fog);
        r6[0] = pEntry->word18;
        r6[1] = 0u;
        r6[2] = 0u;
        r6[3] = 0u;

        if (toInstance) {
            StoreShapeInstanceSeed(inst, table);
            WriteInstanceRow(inst, table, 1, r1);
            WriteInstanceRow(inst, table, 2, r2);
            WriteInstanceRow(inst, table, 3, r3);
            WriteInstanceRow(inst, table, 7, gip);
            WriteInstanceRow(inst, table, 5, r5);
            WriteInstanceRow(inst, table, 6, r6);
        } else {
            ShapeUnit& u = pUnit->shapes;
            WriteShapeUnitSeed(seed, u, table);
            WriteUnitRow(u, table, 1, r1);
            WriteUnitRow(u, table, 2, r2);
            WriteUnitRow(u, table, 3, r3);
            WriteUnitRow(u, table, 7, gip);
            WriteUnitRow(u, table, 5, r5);
            WriteUnitRow(u, table, 6, r6);
        }

        __atomic_fetch_or(&p.flags, LodSeedPlacement::Flag_Written, __ATOMIC_SEQ_CST);
    }
}

// ---- ResMesh / Shape draw state ---------------------------------------------

u32 CalcCrc32cU64(u32 crc, u64 value) {
    for (s32 i = 0; i < 64; ++i) {
        const u32 bit = (crc ^ static_cast<u32>(value >> i)) & 1u;
        crc = (crc >> 1) ^ (bit ? 0x82f63b78u : 0u);
    }
    return crc;
}

void ResMesh::SetDrawState(const ResShapeMaterial& material,
                           const GeometryModeSource* pGeometrySource) {
    const GeometryModeSource* pSrc = nullptr;
    if (slots[0].program != 0u) {
        pSrc = pGeometrySource
            ? pGeometrySource
            : reinterpret_cast<const GeometryModeSource*>(static_cast<uptr>(slots[0].program));
    }

    geometryMode = ShapeGeometryMode_None;
    if (pSrc != nullptr && pSrc->pOwner != nullptr && pSrc->pOwner->pBytes != nullptr) {
        const GeometryModeBytes* pBytes = pSrc->pOwner->pBytes;
        if (pBytes->unk06 != GeometryModeBytes::None) {
            geometryMode = ShapeGeometryMode_FromByte6;
        } else if (pBytes->unk07 != GeometryModeBytes::None) {
            geometryMode = ShapeGeometryMode_FromByte7;
        }
    }

    if (material.programCount >= 1 && material.ppPrograms != nullptr && material.ppPrograms[0] != nullptr) {
        const u32 w = material.ppPrograms[0]->meshKindWord;
        meshKind = static_cast<MeshKind>(static_cast<u8>(w < ResMaterialProgram::MeshKindLimit ? w : 0u));
    }

    const u32 seed = 0xffffffffu;
    handle = static_cast<s32>(seed);

    const u8 mode = geometryMode;
    const u32 geometry = (mode == ShapeGeometryMode_FromByte6)
        ? 0u
        : ((mode == ShapeGeometryMode_FromByte7) ? ShapeStateKey::GeometryFromByte7 : ShapeStateKey::GeometryNone);
    u32 bits = ((material.unk15a & ResShapeMaterial::Unk15aMask) == 1u) ? 0u : ShapeStateKey::Material15a;
    if ((material.unk158 & ResShapeMaterial::Unk158Mask) == 1u) {
        bits += ShapeStateKey::Material158;
    }
    const u32 key = (bits | geometry) << ShapeStateKey::ModeShift;

    for (s32 u = 0; u < SlotCount; ++u) {
        ShapeStateSlot& s = slots[u];
        const u64 program = s.program;
        s.stateKey = key;
        if (program == 0u) continue;

        u32 k = ~CalcCrc32cU64(seed, s.programObject);
        k = (k & ShapeStateKey::ProgramHashMask) << ShapeStateKey::ProgramHashShift;
        k |= key;
        s.stateKey = (nameHash & ShapeStateKey::NameHashMask) | k;
    }
}

}  // namespace nn::g3d
