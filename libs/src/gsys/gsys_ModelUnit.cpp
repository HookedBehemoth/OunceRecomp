#include "gsys/gsys_ModelUnit.h"

#include "nn/util/util_Memory.h"

namespace gsys {

namespace {

inline bool StringEqual(const char* a, const char* b) {
    if (a == b) return true;
    if (!a || !b) return false;
    while (*a && *a == *b) {
        ++a;
        ++b;
    }
    return *a == *b;
}

constexpr u32 RingCopyMax = 3;

u32 GetRingCopy(const nn::g3d::ShapeInstance& inst) { return inst.ring & nn::g3d::RingState::CopyMask; }
u32 GetRingCopyCount(const nn::g3d::ShapeInstance& inst) { return (inst.ring >> nn::g3d::RingState::CountShift) & 3u; }
/// The slot of the instance's copy in the ring buffer
u32 GetRingSlot(const nn::g3d::ShapeInstance& inst, u32 copy) { return GetRingCopyCount(inst) * inst.ringIndex + copy; }

/// A member's floats into the instance's copy; the member is then out of date in the other copies
void WriteRingMember(nn::g3d::ShapeInstance& inst, const nn::g3d::ShapeMemberTable& tab, s32 member, const f32* pSrc,
                     u32 count, u32 copy) {
    const u32 slot = GetRingSlot(inst, copy);
    nn::util::CopyMemory(inst.pRingBuffer->MapBlock(slot) + tab.offset[member], pSrc, count * sizeof(f32));
    inst.pRingBuffer->FlushBlock(slot);
    for (u32 other = 0; other < RingCopyMax; ++other) {
        const u64 bit = nn::g3d::MemberDirtyBit(member, static_cast<s32>(other));
        inst.dirty = other == copy ? (inst.dirty & ~bit) : (inst.dirty | bit);
    }
}

// ---- Pass bits & cascade mask helpers ---------------------------------------

constexpr u32 kClassMask = 7u;
constexpr u32 kClassPerView = 2u;
constexpr u32 kClassCasterEnd = 6u;
constexpr u32 kClass3 = 3u;
constexpr u32 kClass4 = 4u;
/// MaterialSetEntry::passBits / MaterialViewEntry::passBits: bit 31 the material's base pass (cleared when a class
/// bit takes over or the view drops it), bit 30 the summary exclusion, bit 29 MaterialState::Summary2Bit, bits 17..28
/// the material's and the view's pass flags; bits 0..15 the class bits (meanings unknown beyond their sources).
constexpr u32 kPassBase = 0x80000000u;
constexpr u32 kPassBit31Clear = ~kPassBase;
constexpr u32 kPassSummaryExcluded = 1u << 30;
constexpr s32 kPassSummary2Bit = 29;
constexpr s32 kPassFirstFlagBit = 17;
constexpr s32 kPassState13Bit = 6;    // class 0 / 1: MaterialState bit 13
constexpr s32 kPassState14Bit = 15;   // MaterialState bit 14
constexpr s32 kPassViewBit2Bit = 2;   // class 0 / 1: ViewEntryFlag::PassBit2Bit
/// ViewEntryFlag::PassFirstBit..PassLastBit
constexpr u32 kViewPassFlagsMask = ((1u << (ViewEntryFlag::PassLastBit + 1)) - 1u) & ~((1u << ViewEntryFlag::PassFirstBit) - 1u);

/// MaterialViewEntry::drawFlags (named by their sources)
namespace ViewDrawFlag {
constexpr u8 kVisible = 0x01;          // the view parameter is >= 1
constexpr u8 kSummaryExcluded = 0x02;  // pass bit 30
constexpr u8 kTranslucent = 0x04;      // ViewEntryFlag::TranslucentBit with a parameter > 0
constexpr u8 kPerView = 0x08;          // a class 0 / 1 material
constexpr u8 kPass9 = 0x10;            // pass bit 9 (class 0 / 1), or bit 5 or 9 (the other classes)
constexpr u8 kKeptOnClear = kSummaryExcluded | kPerView | kPass9;   // MaterialState::DrawClear keeps these
}  // namespace ViewDrawFlag

/// PassShape::flags: the shape's kind
constexpr u16 kShapeKindMain = 0x4000u;
constexpr u32 kStatePair = 0x48000u;
constexpr f32 kFltMax = 3.40282346638528859812e+38f;

inline u32 InsertBit1(u32 dst, u32 src, s32 lsb) {
    return (dst & ~(1u << lsb)) | ((src & 1u) << lsb);
}

inline f32 MaxGt(f32 a, f32 b) { return a > b ? a : b; }

inline f32 Largest3(f32 ex, f32 ey, f32 ez) {
    const f32 xz = MaxGt(ex, ez);
    const f32 yz = MaxGt(ey, ez);
    return ex > ey ? xz : yz;
}

inline bool ShapeReaches(const ShadowQuality& q, s32 c, f32 size, f32 ratio) {
    return !(size < q.minExtent[c] && ratio < q.minRatio[c]);
}

u32 CalcShapeCascades(const ShadowQuality& q, f32 modelExtent, f32 size, f32 ratio) {
    u32 bits = 0;
    for (s32 c = 0; c < QualityCascadeCount; ++c) {
        if (q.minExtent[c] <= modelExtent && ShapeReaches(q, c, size, ratio)) {
            bits |= 1u << c;
        }
    }
    return bits;
}

u32 PerShapeSpheres(const ShadowQuality& q, PassUnit& unit, s64 k, f32 extent, f32 invExtent) {
    u32 bits = 0;
    s32 n = unit.GetShapeCount();
    if (n < 1) return 0;
    for (s32 i = 0; i < n;) {
        PassShape* shape = unit.GetShape(i);
        if (shape && k == shape->material) {
            f32 s[4];
            shape->GetSphere(s);
            const f32 size = s[3] + s[3];
            const f32 ratio = size * invExtent;
            bits |= CalcShapeCascades(q, extent, size, ratio);
        }
        ++i;
        n = unit.GetShapeCount();
    }
    return bits;
}

u32 PerShapeBox(const ShadowQuality& q, PassUnit& unit, s64 k, f32 extent, f32 invExtent) {
    s32 n = unit.GetShapeCount();
    if (n < 1) return 0;
    f32 minX = kFltMax, minY = kFltMax, minZ = kFltMax;
    f32 maxX = -kFltMax, maxY = -kFltMax, maxZ = -kFltMax;
    for (s32 i = 0; i < n;) {
        PassShape* shape = unit.GetShape(i);
        if (shape && k == shape->material) {
            f32 s[4];
            shape->GetSphere(s);
            const f32 hx = s[0] + s[3], hy = s[1] + s[3], hz = s[2] + s[3];
            const f32 lx = s[0] - s[3], ly = s[1] - s[3], lz = s[2] - s[3];
            const f32 ax = minX > hx ? hx : minX;
            const f32 ay = minY > hy ? hy : minY;
            const f32 az = minZ > hz ? hz : minZ;
            const f32 bx = maxX < hx ? hx : maxX;
            const f32 by = maxY < hy ? hy : maxY;
            const f32 bz = maxZ < hz ? hz : maxZ;
            minX = ax > lx ? lx : ax;
            minY = ay > ly ? ly : ay;
            minZ = az > lz ? lz : az;
            maxX = bx < lx ? lx : bx;
            maxY = by < ly ? ly : by;
            maxZ = bz < lz ? lz : bz;
        }
        ++i;
        n = unit.GetShapeCount();
    }
    if (minX > maxX || minY > maxY || minZ > maxZ) return 0;
    const f32 size = Largest3(maxX - minX, maxY - minY, maxZ - minZ);
    const f32 ratio = size * invExtent;
    return CalcShapeCascades(q, extent, size, ratio);
}

struct MaterialPass {
    u32 passBits = 0;
    bool perView = false;
    bool caster = false;
    u16 shapeKind = 0;
};

MaterialPass CalcMaterialPass(const MaterialSetEntry& m) {
    MaterialPass out;
    u32 p = kPassBase;
    for (s32 b = MaterialFlag::PassFirstBit; b <= MaterialFlag::PassLastBit; ++b) {
        if ((m.flags >> b) & 1u) p |= 1u << (b - MaterialFlag::PassFirstBit + kPassFirstFlagBit);
    }
    const u32 cls = m.stateClass & kClassMask;
    const u32 s = m.state;
    if (cls < kClassPerView) {
        p = InsertBit1(p, s >> 13, kPassState13Bit);
        p = InsertBit1(p, s >> 14, kPassState14Bit);
        p = InsertBit1(p, s >> MaterialState::Summary2Bit, kPassSummary2Bit);
        if ((s >> 7) & 1u) p = (p & kPassBit31Clear) | 0x100u;
        else if ((s >> 8) & 1u) p = (p & kPassBit31Clear) | 0x8u;
        else if ((s >> 5) & 1u) p |= 0x2u;
        else if ((s >> 15) & 1u) p |= 0x200u;
        out.perView = true;
        out.caster = false;
        out.shapeKind = static_cast<u16>(kShapeKindMain & ~(s >> 10));
    } else if (cls >= kClassCasterEnd) {
        out.shapeKind = kShapeKindMain;
    } else {
        p = InsertBit1(p, s >> 14, kPassState14Bit);
        p = InsertBit1(p, s >> MaterialState::Summary2Bit, kPassSummary2Bit);
        if ((s >> 16) & 1u) {
            const u32 hi = (s & 0x20000u) ? 0x2000u : 0x1000u;
            p = (p & kPassBit31Clear) | ((s & 0x40000u) ? hi : 0x800u);
        }
        const bool pair = (s & kStatePair) == kStatePair;
        out.caster = true;
        out.shapeKind = kShapeKindMain;
        if (cls == kClass3) {
            p &= kPassBit31Clear;
            p |= pair ? 0x200u : 0x100u;
        } else if (cls == kClass4) {
            if (!pair && ((s >> 7) & 1u)) p = (p & kPassBit31Clear) | 0x400u;
        } else if (pair) {
            p |= ((s >> 19) & 1u) ? 0x60u : 0x20u;
            if ((s >> 8) & 1u) p |= 0x80u;
        } else {
            if ((s >> 23) & 1u) p = (p & kPassBit31Clear) | 0x4000u;
            if ((s >> 8) & 1u) p = (p & kPassBit31Clear) | 0x1u;
            if ((s >> 9) & 1u) p = (p & kPassBit31Clear) | 0x2u;
            if ((s >> 10) & 1u) p = (p & kPassBit31Clear) | 0x4u;
            if ((s >> 11) & 1u) p = (p & kPassBit31Clear) | 0x8u;
            if ((s & 0x1100u) == 0x1000u) p = (p & kPassBit31Clear) | 0x10u;
        }
    }
    if ((s >> MaterialState::SummaryExcludedBit) & 1u) p |= kPassSummaryExcluded;
    out.passBits = p;
    return out;
}

void BuildViewEntry(PassMaterialSet& set, PassUnit& unit, u64 k, u32 v, const MaterialPass& mp,
                    u8 cascadeAny) {
    MaterialSetEntry& m = set.pMaterials[k];
    MaterialViewEntry& e = set.pViews[k * set.viewCount + v];
    const u32 ef = e.flags;
    const f32 param = unit.GetViewParam(static_cast<s32>(k), static_cast<s32>(v));
    const u32 p = m.passBits;
    e.drawFlags = 0;
    e.castBits = 0;
    e.passBits = p;
    const u8 base = (p & kPassSummaryExcluded) != 0 ? ViewDrawFlag::kSummaryExcluded : 0;
    u8 df = base;
    e.drawFlags = df;
    if (mp.perView) {
        df = static_cast<u8>(base | ViewDrawFlag::kPerView);
        e.drawFlags = df;
        if ((p >> 9) & 1u) df = static_cast<u8>(ViewDrawFlag::kPerView | ViewDrawFlag::kPass9 | base);
    } else if ((static_cast<u16>(p) & 0x220u) != 0) {
        df = static_cast<u8>(ViewDrawFlag::kPass9 | base);
    }
    e.drawFlags = df;
    u32 pass = p;
    bool castPathPerView;
    if (param >= 1.0f) {
        df = static_cast<u8>(df | ViewDrawFlag::kVisible);
        e.drawFlags = df;
        if (p & kPassBase) {
            if (mp.perView) {
                u32 w10 = InsertBit1(p, ef >> ViewEntryFlag::PassBit2Bit, kPassViewBit2Bit);
                e.passBits = w10;
                if (!((ef >> ViewEntryFlag::TranslucentBit) & 1u)) {
                    pass = w10 & kPassBit31Clear;
                    e.passBits = pass;
                } else {
                    const u32 s = m.state;
                    if (((p & 0x108u) | (s & 0x200000u)) == 0) {
                        w10 |= (s & 0x100000u) ? 0x20u : 0x10u;
                        e.passBits = w10;
                    }
                    if ((ef >> ViewEntryFlag::Pass0Bit) & 1u) w10 |= 0x1u;
                    const u32 low = w10 & 0x203u;
                    pass = (low == 0) ? w10 : (w10 & kPassBit31Clear);
                    if ((low | (ef & 4u)) != 0) e.passBits = pass;
                }
                castPathPerView = true;
            } else {
                if ((p >> 5) & 1u) {
                    pass = p & kPassBit31Clear;
                    e.passBits = pass;
                } else if (!((ef >> ViewEntryFlag::TranslucentBit) & 1u)) {
                    pass = p & kPassBit31Clear;
                    e.passBits = pass;
                }
                castPathPerView = false;
            }
        } else {
            castPathPerView = mp.perView;
        }
    } else {
        if ((ef >> ViewEntryFlag::TranslucentBit) & 1u) {
            const u32 positive = set.pMaterials[static_cast<s64>(static_cast<s32>(k))].flags & MaterialFlag::PositiveParam;
            if (param > 0.0f || positive != 0) {
                df = static_cast<u8>(df | ViewDrawFlag::kTranslucent);
                e.drawFlags = df;
            }
        }
        castPathPerView = mp.perView;
    }
    if (castPathPerView) {
        if (m.state & MaterialState::CastMask) e.castBits = CastBits::StaticCast;
        if (ef & ViewEntryFlag::CastMask) {
            e.castBits = static_cast<u8>((cascadeAny & m.cascadeMask) | CastBits::Cascades);
        }
    } else if (mp.caster && ((m.state >> MaterialState::CasterClassBit) & 1u) && (ef & ViewEntryFlag::CastMask)) {
        e.castBits = static_cast<u8>((cascadeAny & m.cascadeMask) | CastBits::Cascades);
    }
    const bool clear = (m.state & MaterialState::DrawClear) != 0 || ((ef >> ViewEntryFlag::DrawClearBit) & 1u) != 0;
    if (clear) e.drawFlags = static_cast<u8>(df & ViewDrawFlag::kKeptOnClear);
    for (s32 b = ViewEntryFlag::PassFirstBit; b <= ViewEntryFlag::PassLastBit; ++b) {
        if ((ef >> b) & 1u) pass |= 1u << (b - ViewEntryFlag::PassFirstBit + kPassFirstFlagBit);
    }
    if ((ef & kViewPassFlagsMask) != 0) e.passBits = pass;
}

void MarkMaterialShapes(PassUnit& unit, u64 k, u16 kind) {
    const s32 n = unit.GetShapeCount();
    if (n < 1) return;
    const u64 count = static_cast<u32>(n);
    for (u64 i = 0; i != count; ++i) {
        PassShape* shape = unit.GetShape(static_cast<s32>(i));
        if (!shape || k != shape->material) continue;
        shape->flags = static_cast<u16>((shape->flags & ShapeKindKeep) | kind);
        if (!shape->pUnit) continue;
        PassMaterialSet* other = shape->pUnit->pMaterialSet;
        if (!other || other->viewCount == 0) continue;
        u64 off = ViewCacheRebuildOffset;
        u64 j = 0;
        do {
            ++j;
            other->pViewCaches[off] |= 1u;
            off += ViewCacheStride;
        } while (j < other->viewCount);
    }
}


}  // namespace

// ---- Material parameter setters ---------------------------------------------

s32 MaterialParamTable::FindParamIndex(const char* pName) const {
    if (!pRecords || !pName) return NoMaterialParam;
    for (u16 i = 0; i < count; ++i) {
        if (StringEqual(pRecords[i].pName, pName)) return static_cast<s32>(i);
    }
    return NoMaterialParam;
}

s32 Material::FindParamIndex(const char* pName) const {
    if (!pShading || !pShading->ppTable || !*pShading->ppTable) return NoMaterialParam;
    return (*pShading->ppTable)->FindParamIndex(pName);
}

void PassShape::GetSphere(f32 out[4]) const {
    out[0] = out[1] = out[2] = out[3] = 0.0f;
    const PassUnit& owner = *pUnit;
    if (owner.pSphereOverride) {
        for (s32 i = 0; i < 4; ++i) out[i] = owner.pSphereOverride[i];
        return;
    }
    const f32* s = owner.pShapeRecords[record].pWorldSphere;
    out[0] = s[0];
    out[1] = s[1];
    out[2] = s[2];
    out[3] = s[4];
}

f32 PassUnit::GetViewParam(s32 material, s32 view) const {
    return GetUnitViewParamDefault(*this, material, view);
}

u32 PassUnit::GetMaterialStateOption(s32 material, u32 bit) const {
    const Material& mat = ppMaterials ? *ppMaterials[material] : pMaterials[material];
    const MaterialResource& options = *mat.pShading->pParams;
    switch (bit) {
        case 0: return (options.flags160 >> 2) & 1u;
        case 1: return (options.flags160 >> 3) & 1u;
        case 2: return (options.flags160 >> 4) & 1u;
        case 3: return (options.flags160 >> 5) & 1u;
        case 4: return options.flags161 & 1u;
        case 7: return options.flags15d == 2 ? 1u : 0u;
        case 8: return (options.flags208 >> 2) & 1u;
        case 10: return (options.flags208 >> 5) & 1u;
        case 12: return (options.flags208 >> 6) & 1u;
        case 13: return (options.flags208 >> 3) & 1u;
        case 15: return (options.flags209 >> 1) & 1u;
        case 16: return (options.flags208 >> 7) & 1u;
        case 17: return options.flags209 & 1u;
        case 18: return (options.flags209 >> 2) & 1u;
        case 19: return (options.flags209 >> 3) & 1u;
        case 20: return (options.flags209 >> 4) & 1u;
        case 24: return 0;
        default: return (pMaterialSet->pMaterials[material].state >> (bit & 31u)) & 1u;
    }
}

u32 PassUnit::GetMaterialViewFlag(s32 material, u32 flag, s32 view) const {
    const Material& mat = ppMaterials ? *ppMaterials[material] : pMaterials[material];
    const MaterialResource& options = *mat.pShading->pParams;
    if (flag == ViewEntryFlag::ParamCast) return options.flags160 & 1u;
    if (flag == ViewEntryFlag::FarCast) return (options.flags160 >> 1) & 1u;
    const s32 index = material * pMaterialSet->viewCount + view;
    return (pMaterialSet->pViews[index].flags >> (flag & 31u)) & 1u;
}

void SetModelUnitMaterialParam(ModelUnit& unit, f32 value, s32 material, s32 param) {
    const u32 h = unit.ring;
    const u32 copies = ~(0xffffffffu << ((h >> nn::g3d::RingState::CountShift) & 3u));
    unit.ring = static_cast<u16>((h & ~ModelDirtyCopiesMask) | (copies << ModelDirtyCopiesShift));
    Material* pMat = unit.GetMaterial(material);
    const MaterialShading* pShading = pMat->pShading;
    const MaterialParamRecord* pRecs = (*pShading->ppTable)->pRecords;
    if (pShading->pBlockOffsets[param] >= 0) {
        pMat->dirty.pShared[param >> 5] |= 1u << (param & 31);
        pMat->dirty.flags |= MaterialDirtyFlag::SharedPending;
    }
    nn::util::CopyMemory(pMat->pValues + pRecs[param].valueOffset, &value, 4);
}

void SetModelUnitMaterialParamByName(ModelUnit& unit, s32 materialCount, f32 value, const char* pName) {
    if (materialCount < 1) return;
    for (s32 i = 0; i != materialCount; ++i) {
        Material* pMat = unit.GetMaterial(i);
        if (!pMat) continue;
        const s32 p = pMat->FindParamIndex(pName);
        if (p == NoMaterialParam) continue;
        SetModelUnitMaterialParam(unit, value, i, p);
    }
}

// ---- World matrix & ring copies ---------------------------------------------

void SetModelWorldMatrixFull(f32 radius,
                             nn::g3d::ShapeInstance& inst,
                             const f32* pCenter,
                             const f32* pModelMtx,
                             u32 flags,
                             const nn::g3d::ShapeMemberTable& tab) {
    using nn::g3d::ShapeInstance;
    using nn::g3d::ShapeMemberTable;

    // the instance's rows, scaled
    f32 local[12];
    f32* pWorld = inst.pWorldOut ? inst.pWorldOut : local;
    const f32* pScale = inst.scale;
    for (s32 row = 0; row < 3; ++row) {
        for (s32 column = 0; column < 3; ++column) pWorld[4 * row + column] = inst.rows[4 * row + column] * pScale[column];
        pWorld[4 * row + 3] = inst.rows[4 * row + 3];
    }

    // the world sphere
    f32* pSphere = inst.pSpheresOut + ((inst.flags & ShapeInstance::Flag_SecondSphere) ? ShapeInstance::SecondSphere : 0);
    if (inst.flags & ShapeInstance::Flag_KeepSphere) {
        for (s32 i = 0; i < 4; ++i) pSphere[i] = inst.pSphere[i];
    } else {
        for (s32 row = 0; row < 3; ++row) {
            const f32* pRow = &pWorld[4 * row];
            pSphere[row] = pRow[0] * pCenter[0] + pRow[1] * pCenter[1] + pRow[2] * pCenter[2] + pRow[3];
        }
        const f32 xz = pScale[0] > pScale[2] ? pScale[0] : pScale[2];
        const f32 yz = pScale[1] > pScale[2] ? pScale[1] : pScale[2];
        pSphere[3] = radius * (pScale[0] > pScale[1] ? xz : yz);
    }

    // the translation, kept apart when it is split off
    if (flags & WorldMatrixSplitOffset) {
        for (s32 row = 0; row < 3; ++row) pWorld[4 * row + 3] = 0.0f;
        inst.flags |= ShapeInstance::Flag_SplitOffset;
    } else {
        inst.flags = static_cast<u16>(inst.flags & ~ShapeInstance::Flag_SplitOffset);
    }

    // then the model's matrix
    for (s32 row = 0; row < 3; ++row) {
        f32* pRow = &pWorld[4 * row];
        const f32 x = pRow[0], y = pRow[1], z = pRow[2], translation = pRow[3];
        for (s32 column = 0; column < 4; ++column) {
            pRow[column] = x * pModelMtx[column] + y * pModelMtx[4 + column] + z * pModelMtx[8 + column];
        }
        pRow[3] += translation;
    }
    inst.flags = static_cast<u16>(inst.flags & ~ShapeInstance::Flag_WorldPending);

    // into the ring's next copy
    const u32 copy = nn::g3d::RingNext(inst.ring);
    inst.ring = static_cast<u16>((inst.ring & ~nn::g3d::RingState::CopyMask) | copy);
    static constexpr f32 Identity[12] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0};
    static constexpr f32 Zero[3] = {0, 0, 0};
    const f32 rowTranslation[3] = {inst.rows[3], inst.rows[7], inst.rows[11]};
    const f32 worldTranslation[3] = {pWorld[3], pWorld[7], pWorld[11]};
    const bool identity = inst.flags & ShapeInstance::Flag_Identity;
    const bool split = inst.flags & ShapeInstance::Flag_SplitOffset;
    WriteRingMember(inst, tab, ShapeMemberTable::Member_World, identity ? Identity : pWorld, 12, copy);
    WriteRingMember(inst, tab, ShapeMemberTable::Member_Offset, !identity && split ? rowTranslation : Zero, 3, copy);
    WriteRingMember(inst, tab, ShapeMemberTable::Member_Translation, identity ? Zero : worldTranslation, 3, copy);

    const u64 outdated = ShapeMemberTable::CopyMemberBits << (ShapeMemberTable::MemberBitsPerCopy * copy);
    if ((inst.dirty & outdated) && GetRingCopyCount(inst) >= 2) RefreshRingCopies(inst, tab);
    inst.flags = static_cast<u16>(inst.flags & ~ShapeInstance::Flag_SeedStored);
}

void RefreshRingCopies(nn::g3d::ShapeInstance& inst,
                       const nn::g3d::ShapeMemberTable& tab) {
    using nn::g3d::MemberDirtyBit;
    using nn::g3d::ShapeMemberTable;

    const u32 count = GetRingCopyCount(inst);
    const u32 current = GetRingCopy(inst);
    const u64 outdated = ShapeMemberTable::CopyMemberBits << (ShapeMemberTable::MemberBitsPerCopy * current);

    // the other copies, newest first
    for (u32 back = 1; back < count; ++back) {
        const u32 other = (current + count - back) % count;
        bool written = false;
        for (s32 member = 0; member < ShapeMemberTable::MemberBitsPerCopy; ++member) {
            const u64 currentBit = MemberDirtyBit(member, static_cast<s32>(current));
            if (!(inst.dirty & currentBit) || (inst.dirty & MemberDirtyBit(member, static_cast<s32>(other)))) continue;
            u32 offset, size;
            if (member < ShapeMemberTable::SingleMemberBits) {
                offset = tab.offset[member];
                size = ShapeMemberTable::SingleMemberBytes[member];
            } else {
                const u32 row = static_cast<u32>(member - ShapeMemberTable::SingleMemberBits);
                offset = tab.offset[ShapeMemberTable::Member_Rows] + ShapeMemberTable::RowStride * row;
                size = ShapeMemberTable::RowStride;
            }
            const u8* pSrc = inst.pRingBuffer->MapBlock(GetRingSlot(inst, other));
            u8* pDst = inst.pRingBuffer->MapBlock(GetRingSlot(inst, current));
            nn::util::CopyMemory(pDst + offset, pSrc + offset, size);
            inst.dirty &= ~currentBit;
            written = true;
        }
        if (written) inst.pRingBuffer->FlushBlock(GetRingSlot(inst, current));
        if (!(inst.dirty & outdated)) return;
    }
}

// ---- Variant flags, pass bits, cascade masks --------------------------------

void MarkMaterialChanged(PassMaterialSet& set, s32 material) {
    set.flags |= MaterialSetRebuildFlag;
    set.pMaterials[static_cast<s64>(material)].flags |= MaterialFlag::Rebuild;
}

void SetModelVariantFlag(PassMaterialSet& set, s32 material, u32 flag, u32 value, s32 view) {
    const u32 bit = 1u << (flag & 31u);
    if (view != AllViews) {
        const s32 index = static_cast<s32>(static_cast<u32>(material) * set.viewCount + static_cast<u32>(view));
        MaterialViewEntry& e = set.pViews[static_cast<s64>(index)];
        const u32 word = e.flags;
        const bool want = (value & 1u) != 0;
        if (want == ((word & bit) != 0)) return;
        e.flags = want ? (word | bit) : (word & ~bit);
        MarkMaterialChanged(set, material);
        return;
    }
    u32 count = set.viewCount;
    if (count == 0) return;
    for (u64 v = 0; static_cast<u32>(v) < count; ++v) {
        const s64 index = static_cast<s64>(v) + static_cast<s64>(static_cast<s32>(count * static_cast<u32>(material)));
        MaterialViewEntry& e = set.pViews[index];
        const u32 word = e.flags;
        if (value & 1u) {
            if (word & bit) continue;
            e.flags = word | bit;
        } else {
            if (!(word & bit)) continue;
            e.flags = word & ~bit;
        }
        MarkMaterialChanged(set, material);
        count = set.viewCount;
    }
}

u64 GetParamTypeSize(u32 type) {
    if (static_cast<s32>(type) <= 0xf) return ((type & 3u) << 2) + 4u;
    if (type <= 0x1bu) return static_cast<u64>(((type - 0x10u) >> 2) + 2u) << 4;
    static constexpr u64 kSrtSizes[3] = {0x18ull, 0x30ull, 0x18ull};
    const u32 idx = type - 0x1cu;
    return idx < 3u ? kSrtSizes[idx] : 0ull;
}

f32 GetUnitViewParamDefault(const PassUnit& unit, s32 material, s32 view) {
    const s64 k = material;
    const Material& mat = unit.ppMaterials ? *unit.ppMaterials[k] : unit.pMaterials[k];
    const s16 index = mat.pShading->pParams->viewParam;
    if (index == -1) return 1.0f;
    const MaterialParamRecord& rec = (*mat.pShading->ppTable)->pRecords[index];
    const u64 size = GetParamTypeSize(rec.type);
    const u32 words = static_cast<u32>(size >> 2);
    const s32 component = view < static_cast<s32>(words) ? view : 0;
    f32 value = 0.0f;
    const u8* at = mat.pValues + rec.valueOffset + static_cast<s64>(component) * 4;
    nn::util::CopyMemory(&value, at, 4);
    return value;
}

bool SetUnitViewParamDefault(ModelUnit& unit, s32 material, s32 view, f32 value) {
    const Material& mat = *unit.GetMaterial(material);
    const s16 index = mat.pShading->pParams->viewParam;
    if (index == NoMaterialParam) return false;
    const MaterialParamRecord& record = (*mat.pShading->ppTable)->pRecords[index];
    const u32 components = static_cast<u32>(GetParamTypeSize(record.type) / sizeof(f32));
    f32* pValue = reinterpret_cast<f32*>(mat.pValues + record.valueOffset) + (static_cast<u32>(view) < components ? view : 0);
    if (*pValue == value) return false;
    if (mat.pShading->pBlockOffsets[index] >= 0) {
        mat.dirty.pShared[index >> 5] |= 1u << (index & 31);
        unit.GetMaterial(material)->dirty.flags |= MaterialDirtyFlag::SharedPending;
    }
    *pValue = value;
    const u32 copies = (1u << ((unit.ring >> nn::g3d::RingState::CountShift) & 3u)) - 1u;
    unit.ring = static_cast<u16>((unit.ring & ~ModelDirtyCopiesMask) | (copies << ModelDirtyCopiesShift));
    return true;
}

void BuildModelShapePassBits(PassMaterialSet& set, PassUnit& unit) {
    const u32 n = set.materialCount;
    set.summary = 0;
    set.passFlagsAny = 0;
    set.cullBits = 0;
    if (n == 0) return;
    for (u64 k = 0; k != n; ++k) {
        MaterialSetEntry& m = set.pMaterials[k];
        if (m.flags & MaterialFlag::Rebuild) {
            const u8 cascadeAny = set.cascadeMaskAny & CastBits::CascadeMask;
            const MaterialPass mp = CalcMaterialPass(m);
            m.passBits = mp.passBits;
            const u32 views = set.viewCount;
            for (u32 v = 0; v != views; ++v) {
                BuildViewEntry(set, unit, k, v, mp, cascadeAny);
            }
            MarkMaterialShapes(unit, k, mp.shapeKind);
            m.flags &= ~MaterialFlag::Rebuild;
        }
        if (!((m.state >> MaterialState::SummaryExcludedBit) & 1u)) {
            if (m.flags & MaterialFlag::Summary8) set.summary |= 0x8u;
            if (m.flags & MaterialFlag::Summary10) set.summary |= 0x10u;
            if (m.state & MaterialState::Summary20) set.summary |= 0x20u;
            if ((m.state >> MaterialState::Summary2Bit) & 1u) set.summary |= 0x2u;
            if ((m.state >> MaterialState::Summary40Bit) & 1u) set.summary |= 0x40u;
            for (s32 b = MaterialFlag::PassFirstBit; b <= MaterialFlag::PassLastBit; ++b) {
                if ((m.flags >> b) & 1u) set.summary |= 1u << (b + 1);
            }
        }
        const u32 views = set.viewCount;
        const MaterialViewEntry* e = set.pViews + k * views;
        for (u32 c = views; c != 0; --c, ++e) {
            set.cullBits |= e->castBits;
            if ((e->drawFlags & ViewDrawFlag::kSummaryExcluded) != 0) set.summary |= 0x4u;
            if ((e->drawFlags >> 2) & 1u) set.summary |= 0x100000u;
            if ((e->drawFlags & 9u) == 1u && (((e->passBits >> 8) & 0x30u) != 0)) set.summary |= 0x1u;
        }
        set.passFlagsAny |= m.passFlags;
    }
}

void BuildModelCascadeMask(const ShadowQuality& q, PassUnit& unit, const f32 box[6]) {
    const ModelInfo& info = *unit.pInfo;
    const bool farActors = (q.flags8a & ShadowQualityFarActors) != 0;

    if ((info.flags & ModelInfoFlag::FarActor) && !farActors) {
        s32 n = unit.GetMaterialCount();
        if (n < 1) return;
        for (s32 k = 0; k < n;) {
            SetModelVariantFlag(*unit.pMaterialSet, k, ViewEntryFlag::ParamCast, 0, AllViews);
            SetModelVariantFlag(*unit.pMaterialSet, k, ViewEntryFlag::FarCast, 0, AllViews);
            ++k;
            n = unit.GetMaterialCount();
        }
        return;
    }

    const f32 extent = Largest3(box[3] - box[0], box[4] - box[1], box[5] - box[2]);
    u32 modelMask = 0;
    for (s32 c = 0; c < QualityCascadeCount; ++c) {
        if (q.minExtent[c] <= extent) modelMask |= 1u << c;
    }

    u32 any = 0;
    s32 count = unit.GetMaterialCount();
    if (count >= 1) {
        const f32 invExtent = 1.0f / extent;
        const u32 last = (q.flags & ShadowQualityFlag::ThreeCascades) ? 2u : 3u;
        const u32 lastBit = 1u << last;
        const u32 cascades = last + 1u;
        for (s64 k = 0;;) {
            const s64 option = static_cast<u64>(k) < info.recordCount ? k : 0;
            bool clear = false;
            PassMaterialSet* set = unit.pMaterialSet;
            if (!(set->pMaterials[k].state & MaterialState::CastMask) &&
                (set->pViews[k * set->viewCount].flags & ViewEntryFlag::CastMask)) {
                const ModelInfoRecord* pRecords = info.pRecords;
                const u32 flag = unit.GetMaterialViewFlag(static_cast<s32>(k), ViewEntryFlag::ParamCast, 0);
                SetModelVariantFlag(*unit.pMaterialSet, static_cast<s32>(k), ViewEntryFlag::ParamCast, flag & 1u, 0);
                set = unit.pMaterialSet;
                const ModelInfoRecord& opt = pRecords[option];
                if (set->pMaterials[k].state & MaterialState::SkipCascades) {
                    clear = true;
                } else if (!farActors &&
                           (opt.flags & MaterialShadowOption::FarModelMaterial) == MaterialShadowOption::FarModelMaterial) {
                    clear = true;
                } else if (set->pViews[k * set->viewCount].flags & ViewEntryFlag::CastMask) {
                    u32 h = opt.flags;
                    u32 mask = (h & MaterialShadowOption::ModelShading) ? 0u : modelMask;
                    if ((h & MaterialShadowOption::ModelShading) && modelMask != 0) {
                        mask = modelMask;
                        const u32 qf = q.flags;
                        if (qf & ShadowQualityFlag::PerShape) {
                            const u32 shapes = (qf & ShadowQualityFlag::PerShapeBox)
                                                   ? PerShapeBox(q, unit, k, extent, invExtent)
                                                   : PerShapeSpheres(q, unit, k, extent, invExtent);
                            mask = shapes & modelMask;
                            h = opt.flags;
                        }
                    }
                    if ((h & MaterialShadowOption::AllCascades) ||
                        ((info.flags & ModelInfoFlag::AllCascades) && q.unk20 == 1)) {
                        for (u32 c = 0; c != cascades; ++c) mask |= 1u << (c & 31u);
                    }
                    const u32 onlyLast = (h & MaterialShadowOption::LastOnly) ? lastBit : 0xffffffffu;
                    const u32 notLast = (h & MaterialShadowOption::NotLast) ? ~lastBit : 0xffffffffu;
                    mask = notLast & onlyLast & mask;
                    if ((q.flags & ShadowQualityFlag::OptionNoCast) && (h & MaterialShadowOption::NoCast)) mask = 0;
                    set = unit.pMaterialSet;
                    if ((h & MaterialShadowOption::ModelShading) && (q.flags & ShadowQualityFlag::PerShapeClass1) &&
                        ((mask & lastBit & 0xffu) != 0)) {
                        const u32 keep = (set->pMaterials[k].stateClass & 7u) == 1u ? ~lastBit : 0xffffffffu;
                        mask &= keep;
                    }
                    MaterialSetEntry& m = set->pMaterials[static_cast<s64>(static_cast<s32>(k))];
                    if (m.cascadeMask != static_cast<u8>(mask)) {
                        m.cascadeMask = static_cast<u8>(mask);
                        set->flags |= MaterialSetRebuildFlag;
                        set->pMaterials[static_cast<s64>(static_cast<s32>(k))].flags |= MaterialFlag::Rebuild;
                    }
                    any |= mask;
                    if ((mask & 0xffu) == 0) clear = true;
                }
            }
            if (clear) {
                SetModelVariantFlag(*unit.pMaterialSet, static_cast<s32>(k), ViewEntryFlag::ParamCast, 0, AllViews);
            }
            ++k;
            count = unit.GetMaterialCount();
            if (k >= static_cast<s64>(count)) break;
        }
    }

    PassMaterialSet& set = *unit.pMaterialSet;
    if (set.cascadeMaskAny != static_cast<u8>(any)) {
        const u32 n = set.materialCount;
        set.cascadeMaskAny = static_cast<u8>(any);
        for (u32 i = 0; i != n; ++i) {
            set.flags |= MaterialSetRebuildFlag;
            set.pMaterials[i].flags |= MaterialFlag::Rebuild;
        }
    }
}

}  // namespace gsys
