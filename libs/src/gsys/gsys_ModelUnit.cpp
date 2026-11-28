#include "gsys/gsys_ModelUnit.h"

#include "nn/util/util_Memory.h"

namespace gsys {

namespace {

inline u32 FloatToBits(f32 v) { return __builtin_bit_cast(u32, v); }
inline f32 BitsToFloat(u32 u) { return __builtin_bit_cast(f32, u); }
inline bool IsNaN(f32 v) { return (FloatToBits(v) & 0x7fffffffu) > 0x7f800000u; }
inline bool IsNaN(f64 v) { return (__builtin_bit_cast(u64, v) & 0x7fffffffffffffffull) > 0x7ff0000000000000ull; }

inline s32 TruncateToS32(f32 v) {
    if (IsNaN(v)) return 0;
    if (v >= 2147483648.0f) return 0x7fffffff;
    if (v <= -2147483648.0f) return static_cast<s32>(0x80000000u);
    return static_cast<s32>(v);
}

inline s32 TruncateToS32(f64 v) {
    if (IsNaN(v)) return 0;
    if (v >= 2147483648.0) return 0x7fffffff;
    if (v <= -2147483649.0) return static_cast<s32>(0x80000000u);
    return static_cast<s32>(v);
}

inline void PutFloat(u8* pBlk, u32 off, f32 v) { nn::util::CopyMemory(pBlk + off, &v, 4); }
inline u64 Lsl64(u64 v, u32 n) { return v << (n & 63u); }
inline u64 Lsr64(u64 v, u32 n) { return v >> (n & 63u); }

inline s64 MemberOffset(const nn::g3d::ShapeMemberTable& tab, s32 entry) {
    return static_cast<s64>(static_cast<s32>(tab.offset[entry]));
}

inline void MoveMemory(void* pDst, const void* pSrc, usize size) {
    auto* d = static_cast<u8*>(pDst);
    const auto* s = static_cast<const u8*>(pSrc);
    if (d < s) {
        for (usize i = 0; i < size; ++i) d[i] = s[i];
    } else if (d > s) {
        for (usize i = size; i > 0; --i) d[i - 1] = s[i - 1];
    }
}

inline bool StringEqual(const char* a, const char* b) {
    if (a == b) return true;
    if (!a || !b) return false;
    while (*a && *a == *b) {
        ++a;
        ++b;
    }
    return *a == *b;
}

inline void MarkMemberOtherCopiesDirty(u64& dirty, s32 member, u32 copy) {
    using nn::g3d::MemberDirtyBit;
    if (copy == 0) {
        dirty = ((dirty & ~MemberDirtyBit(member, 0)) | MemberDirtyBit(member, 1)) | MemberDirtyBit(member, 2);
    } else if (copy == 1) {
        dirty = ((dirty & ~MemberDirtyBit(member, 1)) | MemberDirtyBit(member, 0)) | MemberDirtyBit(member, 2);
    } else {
        dirty |= MemberDirtyBit(member, 0) | MemberDirtyBit(member, 1);
        if (copy == 2) dirty &= ~MemberDirtyBit(member, 2);
        else dirty |= MemberDirtyBit(member, 2);
    }
}

void WriteRingMat34(const nn::g3d::RingBuffer& ring, u64 slotBase, u64& dirty,
                    const nn::g3d::ShapeMemberTable& tab, s32 member, const f32* pSrc, u32 copy) {
    const u32 slot = static_cast<u32>(slotBase + copy);
    if (u8* pBlk = ring.MapBlock(slot)) {
        MoveMemory(pBlk + tab.offset[member], pSrc, 0x30);
        ring.FlushBlock(slot);
    }
    MarkMemberOtherCopiesDirty(dirty, member, copy);
}

void WriteRingVec3(const nn::g3d::RingBuffer& ring, u64 slotBase, u64& dirty,
                   const nn::g3d::ShapeMemberTable& tab, s32 member, const f32* pSrc, u32 copy) {
    const u32 slot = static_cast<u32>(slotBase + copy);
    if (u8* pBlk = ring.MapBlock(slot)) {
        PutFloat(pBlk, tab.offset[member] + 0, pSrc[0]);
        PutFloat(pBlk, tab.offset[member] + 4, pSrc[1]);
        PutFloat(pBlk, tab.offset[member] + 8, pSrc[2]);
        ring.FlushBlock(slot);
    }
    MarkMemberOtherCopiesDirty(dirty, member, copy);
}

constexpr s32 kSecondSphereBit = 9;
constexpr u64 kWorldDirtyAllCopies =
    nn::g3d::MemberDirtyBit(nn::g3d::ShapeMemberTable::Member_World, 0) |
    nn::g3d::MemberDirtyBit(nn::g3d::ShapeMemberTable::Member_World, 1) |
    nn::g3d::MemberDirtyBit(nn::g3d::ShapeMemberTable::Member_World, 2);

// ---- Pass bits & cascade mask helpers ---------------------------------------

constexpr u32 kClassMask = 7u;
constexpr u32 kClassPerView = 2u;
constexpr u32 kClassCasterEnd = 6u;
constexpr u32 kClass3 = 3u;
constexpr u32 kClass4 = 4u;
constexpr u32 kPassBase = 0x80000000u;
constexpr u32 kPassBit31Clear = 0x7fffffffu;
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
        if ((m.flags >> b) & 1u) p |= 1u << (b + 11);
    }
    const u32 cls = m.stateClass & kClassMask;
    const u32 s = m.state;
    if (cls < kClassPerView) {
        p = InsertBit1(p, s >> 13, 6);
        p = InsertBit1(p, s >> 14, 15);
        p = InsertBit1(p, s >> MaterialState::Summary2Bit, 29);
        if ((s >> 7) & 1u) p = (p & 0x7ffffeffu) | 0x100u;
        else if ((s >> 8) & 1u) p = (p & kPassBit31Clear) | 0x8u;
        else if ((s >> 5) & 1u) p |= 0x2u;
        else if ((s >> 15) & 1u) p |= 0x200u;
        out.perView = true;
        out.caster = false;
        out.shapeKind = static_cast<u16>(0x4000u & ~(s >> 10));
    } else if (cls >= kClassCasterEnd) {
        out.shapeKind = 0x4000u;
    } else {
        p = InsertBit1(p, s >> 14, 15);
        p = InsertBit1(p, s >> MaterialState::Summary2Bit, 29);
        if ((s >> 16) & 1u) {
            const u32 hi = (s & 0x20000u) ? 0x2000u : 0x1000u;
            p = (p & kPassBit31Clear) | ((s & 0x40000u) ? hi : 0x800u);
        }
        const bool pair = (s & kStatePair) == kStatePair;
        out.caster = true;
        out.shapeKind = 0x4000u;
        if (cls == kClass3) {
            p &= kPassBit31Clear;
            p |= pair ? 0x200u : 0x100u;
        } else if (cls == kClass4) {
            if (!pair && ((s >> 7) & 1u)) p = (p & 0x7ffffbffu) | 0x400u;
        } else if (pair) {
            p |= ((s >> 19) & 1u) ? 0x60u : 0x20u;
            if ((s >> 8) & 1u) p |= 0x80u;
        } else {
            if ((s >> 23) & 1u) p = (p & kPassBit31Clear) | 0x4000u;
            if ((s >> 8) & 1u) p = (p & 0x7ffffffeu) | 0x1u;
            if ((s >> 9) & 1u) p = (p & 0x7ffffffdu) | 0x2u;
            if ((s >> 10) & 1u) p = (p & 0x7ffffffbu) | 0x4u;
            if ((s >> 11) & 1u) p = (p & kPassBit31Clear) | 0x8u;
            if ((s & 0x1100u) == 0x1000u) p = (p & 0x7fffffefu) | 0x10u;
        }
    }
    if ((s >> MaterialState::SummaryExcludedBit) & 1u) p |= 0x40000000u;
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
    const u8 base = static_cast<u8>((p >> 29) & 2u);
    u8 df = base;
    e.drawFlags = df;
    if (mp.perView) {
        df = static_cast<u8>(base | 0x8u);
        e.drawFlags = df;
        if ((p >> 9) & 1u) df = static_cast<u8>(0x18u | base);
    } else if ((static_cast<u16>(p) & 0x220u) != 0) {
        df = static_cast<u8>(0x10u | base);
    }
    e.drawFlags = df;
    u32 pass = p;
    bool castPathPerView;
    if (param >= 1.0f) {
        df = static_cast<u8>(df | 0x1u);
        e.drawFlags = df;
        if (p & kPassBase) {
            if (mp.perView) {
                u32 w10 = InsertBit1(p, ef >> ViewEntryFlag::PassBit2Bit, 2);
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
                df = static_cast<u8>(df | 0x4u);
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
    if (clear) e.drawFlags = static_cast<u8>(df & 0x1au);
    for (s32 b = ViewEntryFlag::PassFirstBit; b <= ViewEntryFlag::PassLastBit; ++b) {
        if ((ef >> b) & 1u) pass |= 1u << (b + 12);
    }
    if (ef & 0x1ffe0u) e.passBits = pass;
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

void MarkMaterialChanged(PassMaterialSet& set, s32 material) {
    set.flags |= MaterialSetRebuildFlag;
    set.pMaterials[static_cast<s64>(material)].flags |= MaterialFlag::Rebuild;
}

// ---- LOD helpers ------------------------------------------------------------

inline f32 LodTableFloat(const u8* pTable, u32 offset) {
    f32 v = 0.0f;
    nn::util::CopyMemory(&v, pTable + offset, 4);
    return v;
}

const LodParamNode* LodParentNode(const LodParamNode* pNode) {
    if (!pNode || pNode->hasParent == 0) return nullptr;
    const LodParamNodeLink* pLink = pNode->pParentLink;
    if (!pLink || pLink->generation != pNode->linkGeneration || !pLink->pObject) return nullptr;
    return pLink->pObject;
}

const f32* InheritedStaticOffset(const LodParamNode* pNode) {
    while (pNode && !(pNode->ownStaticOffset & LodParamOwnValue)) {
        const LodParamNode* pParent = LodParentNode(pNode);
        if (!pParent) break;
        pNode = pParent;
    }
    return &pNode->staticOffset;
}

const f32* InheritedFovyScale(const LodParamNode* pNode) {
    while (pNode && !(pNode->ownFovyScale & LodParamOwnValue)) {
        const LodParamNode* pParent = LodParentNode(pNode);
        if (!pParent) break;
        pNode = pParent;
    }
    return &pNode->fovyScale;
}

bool IsResourceReady(const u8& flags, const ResourceLoadState* const& pState, const LodGlobals& g) {
    const u64 tls = g.currentTls;
    const ResourceLoadState* s = pState;
    if (g.loaderTlsLow > tls || g.loaderTlsHigh < tls) {
        if (s) {
            u8 b = s->stage;
            if (b >= ResourceStage::FirstBusy) {
                if (b != ResourceStage::Settled) return false;
                b = s->stage;
            }
            if (b != ResourceStage::One) {
                if (s->unk04 & ResourceStateBit::AltStage) {
                    const u8 c = s->unk163;
                    if (c >= ResourceStage::FirstBusy) {
                        if (c != ResourceStage::Settled) return false;
                    }
                } else if (s->state == ResourceState::Busy) {
                    return false;
                }
            }
        }
    } else if (s) {
        const u8 b = s->stage;
        if (b >= ResourceStage::FirstBusy) {
            if (b != ResourceStage::Settled) return false;
        }
    }
    if (!(flags & ResourceFlag::HasState)) return false;
    const ResourceLoadState* s2 = pState;
    if (!s2) return false;
    if (s2->state == ResourceState::Complete) return true;
    if (s2->state != ResourceState::HasData || s2->unk30 == 0) return false;
    if (!(s2->unk0e & ResourceStateBit::CheckPending)) return true;
    return (s2->unk04 & ResourceStateBit::Pending) == 0;
}

s32 EvalSceneLodRule(InstanceViewRecord& rec, const LodQuery& query, const LodGlobals& g) {
    const f32 kDeviationEpsilon = BitsToFloat(0x33d6bf95u);
    const f32 kDistanceRampScale = BitsToFloat(0x3ca3d70au);

    s32 lod = query.minLod;
    const SceneLodSettings* S = query.pOwner;
    if (!S->useDefaultOwnerRule) return lod;

    const s32 last = query.lodCount - 1;
    if (last == 0) return lod;
    if (S->lodFlags & SceneLodFlag::KeepStartLod) return lod;
    const u32 mask = rec.visibilityMask;
    const u32 inCascade =
        (static_cast<u8>(query.occluderBits) & LodOccluderTestBits) != 0 ? ((mask >> LodViewMask::Cascade0Bit) & 1u) : 1u;
    if ((mask & (LodViewMask::View | LodViewMask::Cascade0)) == 0) return last;
    if (!(inCascade & 1u)) return last;

    const LodModelUnit* pUnit = nullptr;
    if (query.subjectIsInstance == 0) {
        pUnit = static_cast<const LodModelUnit*>(query.pSubject);
    } else {
        const auto* pInst = static_cast<const LodInstance*>(query.pSubject);
        const ResourceSlot* pSlot = pInst->pResource->pSlot;
        if (!pSlot) return lod;
        const ResourceOwner* pOwner = pSlot->pOwner;
        if (!pOwner || *pOwner->pLoaded == 0) return lod;
        const ResourceHandle* pHandle = pSlot->pHandle;
        if (!pHandle) return lod;
        bool ready;
        if (!(pHandle->flags & ResourceFlag::Tested) || (pHandle->unk20 != 0 && pHandle->unk18 == 1)) {
            ready = false;
        } else {
            ready = IsResourceReady(pHandle->flags, pHandle->pState, g);
        }
        const s32 count = pHandle->dependencyCount;
        if (count != 0) {
            for (s32 i = 0; i < count; ++i) {
                const ResourceDependency& dep = pHandle->pDependencies[i];
                if (dep.flags & ResourceFlag::Tested) {
                    bool ok;
                    if (dep.unk18 != 0 && dep.unk10 == 1) ok = false;
                    else ok = IsResourceReady(dep.flags, dep.pState, g);
                    ready = ready && ok;
                }
            }
        }
        if (!ready) return lod;
        if (!(pSlot->status & ResourceSlotReady)) return lod;
        pUnit = pSlot->pHandle->pUnit;
    }
    if (!pUnit || !pUnit->pParams || !pUnit->pParams->pLod) return lod;
    const ModelLodParams* Q = pUnit->pParams->pLod;

    const u8 kind = Q->kind;
    bool forceLast = false;
    if (static_cast<s32>(kind) > 0) {
        if (kind == ModelLodKind::Kind3) forceLast = ((S->forcedMaxKinds >> SceneLodFlag::ForceKind3Bit) & 1u) != 0;
        else if (kind == ModelLodKind::Kind1) forceLast = ((S->forcedMaxKinds >> SceneLodFlag::ForceKind1Bit) & 1u) != 0;
        else if (kind == ModelLodKind::Kind2) forceLast = ((S->forcedMaxKinds >> SceneLodFlag::ForceKind2Bit) & 1u) != 0;
    } else if (kind == ModelLodKind::Kind0) {
        forceLast = ((S->forcedMaxKinds >> SceneLodFlag::ForceKind0Bit) & 1u) != 0;
    }
    if (forceLast) return query.lodCount;

    if (Q->raiseStart == 1) lod = lod > Q->raisedStartLod ? lod : Q->raisedStartLod;
    const s32 forced = static_cast<s8>(Q->forcedLod);
    if (forced != NoForcedLod) {
        const s32 m = query.lodCount - 1;
        return forced < m ? forced : m;
    }

    const s32 kindSigned = static_cast<s8>(kind);
    if (kindSigned != ModelLodKind::Kind3 && (S->renderFlags & SceneLodFlag::ScreenSizeRule) != 0) {
        const f32 firstDeviation = Q->maxDeviation[0];
        if (!(firstDeviation < 0.0f || IsNaN(firstDeviation))) {
            const f32 ps = rec.screenSize;
            if (ps > 1.0f) return lod;
            const f32* K = static_cast<u32>(kindSigned) < ModelLodKind::Count ? &S->kindSizeFactor[kindSigned]
                                                                              : &S->kindSizeFactor[0];
            const f32 H = (Q->flags & ModelLodFlag::Handheld1080) ? 1080.0f : S->screenHeight;
            const s32 m = query.lodCount - 1;
            if (lod >= m) return m;
            const f32 s = (H * ps) / (*K * S->screenScale);
            const f32 d = query.pSphere[3] + query.pSphere[3];
            do {
                const u32 k = static_cast<u32>(lod);
                const f32 T = Q->maxDeviation[k < MaxDeviationLods ? k : 0];
                if (T < 0.0f) return lod;
                if (!(T < kDeviationEpsilon)) {
                    if (d / T < s) return lod;
                }
                lod = lod + 1;
            } while (m != lod);
            return m;
        }
    }

    if (S->forcedMaxKinds & SceneLodFlag::ForceKind3) return query.lodCount;
    const f32 D = LodTableFloat(query.pLodTable, LodTableDistance);
    const f32 g1 = D * kDistanceRampScale - 1.0f;
    const f32 s2 = Q->startCoefficient * S->startScale - 1.0f;
    f32 c = g1 > 1.0f ? 1.0f : g1;
    c = 1.0f - c;
    c = g1 < 0.0f ? 1.0f : c;
    const f32 v = (c * s2 + 1.0f) * D + rec.viewDepth;
    f32 L = S->distanceLimit;
    if ((Q->flags & ModelLodFlag::FovyRule) && S->fovy != 0.0f) {
        L = S->distanceOffset + L;
        L = L + *InheritedStaticOffset(S->pParams->pModelLodParam);
        const f32 fovy = S->fovy;
        f32 off = S->distanceOffset;
        off = *InheritedStaticOffset(S->pParams->pModelLodParam) + off;
        const f32 F = *InheritedFovyScale(S->pParams->pModelLodParam);
        L = (F * L) / fovy - off;
    }
    if (v > L) return lod;
    const s32 n = query.lodCount;
    const s32 cube = static_cast<s32>(Q->flags << (31 - ModelLodFlag::CubeMapLodBit)) >> 31;
    const s32 n5 = (n < 5 ? n : 5) + cube;

    const LodParamNode* pNode = S->pParams->pModelLodParam;
    while (pNode && !(pNode->ownMaxLevelDistScale & LodParamOwnValue)) {
        const LodParamNode* pParent = LodParentNode(pNode);
        if (!pParent) break;
        pNode = pParent;
    }
    const f32 W0 = Q->maxLevelScale * pNode->maxLevelDistScale;
    const f32 W = n5 > 3 ? W0 * 3.0f : W0;
    const f32 x = LodTableFloat(query.pLodTable, LodTableStepScale) * (L - v);
    const f32 xs = x * static_cast<f32>(n5 - 2);
    const s32 t = TruncateToS32(static_cast<f64>(xs) / static_cast<f64>(W) + 1.0);
    const s32 r = W < x ? n5 - 1 : t;
    lod = r > lod ? r : lod;
    if (query.lodCount < 6) return lod;
    const s32 nn = n + cube;
    if (lod > 2) {
        if (lod == 3) return nn - 2;
        if (lod == 4) return nn - 1;
        return lod;
    }
    if (lod == 1) return nn - 5;
    if (lod == 2) return nn - 3;
    return lod;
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

u32 PassUnit::GetMaterialViewFlag(s32 material, u32 flag, s32 view) const {
    if (!pMaterialSet || !pMaterialSet->pViews || pMaterialSet->viewCount == 0) return 0u;
    const u64 index = static_cast<u64>(material) * pMaterialSet->viewCount + static_cast<u64>(view);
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
    using nn::g3d::MemberDirtyBit;
    using nn::g3d::ShapeInstance;
    using nn::g3d::ShapeMemberTable;

    f32 local[12];
    f32* R = inst.pWorldOut ? inst.pWorldOut : local;
    const f32* r = inst.rows;
    const f32* sc = inst.scale;
    R[0] = r[0] * sc[0];
    R[1] = r[1] * sc[1];
    R[2] = r[2] * sc[2];
    R[4] = r[4] * sc[0];
    R[5] = r[5] * sc[1];
    R[6] = r[6] * sc[2];
    R[8] = r[8] * sc[0];
    R[9] = r[9] * sc[1];
    R[10] = r[10] * sc[2];
    R[3] = r[3];
    R[7] = r[7];
    R[11] = r[11];

    u32 h86 = inst.flags;
    f32* sph = inst.pSpheresOut + (((h86 >> 2) & (1u << (kSecondSphereBit - 2))) / 4u);
    if (h86 & ShapeInstance::Flag_KeepSphere) {
        nn::util::CopyMemory(sph, inst.pSphere, 16);
    } else {
        for (s32 k = 0; k < 3; ++k) {
            f32 t = R[4 * k + 1] * pCenter[1];
            t = R[4 * k + 0] * pCenter[0] + t;
            t = R[4 * k + 2] * pCenter[2] + t;
            sph[k] = R[4 * k + 3] + t;
        }
        const f32 sx = sc[0], sy = sc[1], sz = sc[2];
        const f32 mXz = sx > sz ? sx : sz;
        const f32 mYz = sy > sz ? sy : sz;
        const f32 m = sx > sy ? mXz : mYz;
        sph[3] = radius * m;
    }
    if (flags & 1u) {
        R[11] = 0.0f;
        R[7] = 0.0f;
        R[3] = 0.0f;
        h86 = inst.flags | ShapeInstance::Flag_SplitOffset;
    } else {
        h86 = inst.flags & ~static_cast<u32>(ShapeInstance::Flag_SplitOffset);
    }
    inst.flags = static_cast<u16>(h86);

    f32 P[12];
    for (s32 k = 0; k < 3; ++k) {
        for (s32 l = 0; l < 4; ++l) {
            f32 p = pModelMtx[l] * R[4 * k + 0];
            p = pModelMtx[4 + l] * R[4 * k + 1] + p;
            p = pModelMtx[8 + l] * R[4 * k + 2] + p;
            P[4 * k + l] = (l == 3 ? R[4 * k + 3] : 0.0f) + p;
        }
    }
    nn::util::CopyMemory(R, P, sizeof(P));

    const u32 f = inst.flags;
    inst.flags = static_cast<u16>(f & ~static_cast<u32>(ShapeInstance::Flag_WorldPending));

    const u32 h88 = inst.ring;
    const u64 base = static_cast<u64>((h88 >> nn::g3d::RingState::CountShift) & 3u) * inst.ringIndex;
    const u32 next = nn::g3d::RingNext(h88);
    inst.ring = static_cast<u16>((h88 & (0xffffu & ~nn::g3d::RingState::CopyMask)) | next);

    const nn::g3d::RingBuffer* pRing = inst.pRingBuffer;
    if (pRing) {
        if (f & ShapeInstance::Flag_Identity) {
            static constexpr f32 kIdentity[12] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0};
            static constexpr f32 kZero[3] = {0, 0, 0};
            WriteRingMat34(*pRing, base, inst.dirty, tab, ShapeMemberTable::Member_World, kIdentity, next);
            const u32 curCopy = inst.ring & nn::g3d::RingState::CopyMask;
            WriteRingVec3(*pRing, base, inst.dirty, tab, ShapeMemberTable::Member_Offset, kZero, curCopy);
            WriteRingVec3(*pRing, base, inst.dirty, tab, ShapeMemberTable::Member_Translation, kZero, curCopy);
        } else {
            const u32 s0slot = static_cast<u32>(base + next);
            MoveMemory(pRing->MapBlock(s0slot) + tab.offset[ShapeMemberTable::Member_World], R, 0x30);
            pRing->FlushBlock(s0slot);
            u64 x = inst.dirty;
            if (next == 0) {
                x = (x & ~kWorldDirtyAllCopies) | MemberDirtyBit(ShapeMemberTable::Member_World, 1) |
                    MemberDirtyBit(ShapeMemberTable::Member_World, 2);
            } else if ((next & 0xffu) == 1u) {
                x = (x & ~kWorldDirtyAllCopies) | MemberDirtyBit(ShapeMemberTable::Member_World, 0) |
                    MemberDirtyBit(ShapeMemberTable::Member_World, 2);
            } else {
                x = (x & ~MemberDirtyBit(ShapeMemberTable::Member_World, 2)) |
                    MemberDirtyBit(ShapeMemberTable::Member_World, 0) |
                    MemberDirtyBit(ShapeMemberTable::Member_World, 1);
            }
            inst.dirty = x;

            const u32 cur5 = inst.ring & nn::g3d::RingState::CopyMask;
            const u32 s5 = static_cast<u32>(base + cur5);
            u8* pBlk5 = pRing->MapBlock(s5);
            if (inst.flags & ShapeInstance::Flag_SplitOffset) {
                PutFloat(pBlk5, tab.offset[ShapeMemberTable::Member_Offset] + 0, r[3]);
                PutFloat(pBlk5, tab.offset[ShapeMemberTable::Member_Offset] + 4, r[7]);
                PutFloat(pBlk5, tab.offset[ShapeMemberTable::Member_Offset] + 8, r[11]);
            } else {
                const u32 z = 0;
                const u64 zz = 0;
                nn::util::CopyMemory(pBlk5 + tab.offset[ShapeMemberTable::Member_Offset] + 8, &z, 4);
                nn::util::CopyMemory(pBlk5 + tab.offset[ShapeMemberTable::Member_Offset] + 0, &zz, 8);
            }
            pRing->FlushBlock(s5);
            MarkMemberOtherCopiesDirty(inst.dirty, ShapeMemberTable::Member_Offset, cur5);

            const u32 cur7 = inst.ring & nn::g3d::RingState::CopyMask;
            const u32 s7 = static_cast<u32>(base + cur7);
            u8* pBlk7 = pRing->MapBlock(s7);
            PutFloat(pBlk7, tab.offset[ShapeMemberTable::Member_Translation] + 0, R[3]);
            PutFloat(pBlk7, tab.offset[ShapeMemberTable::Member_Translation] + 4, R[7]);
            PutFloat(pBlk7, tab.offset[ShapeMemberTable::Member_Translation] + 8, R[11]);
            pRing->FlushBlock(s7);
            MarkMemberOtherCopiesDirty(inst.dirty, ShapeMemberTable::Member_Translation, cur7);
        }
    }

    const u32 h = inst.ring;
    const u32 cur = h & nn::g3d::RingState::CopyMask;
    const u32 shift = (cur << 1) | (cur << 4);
    if ((ShapeMemberTable::CopyMemberBits << shift) & inst.dirty) {
        if (((h >> nn::g3d::RingState::CountShift) & 3u) >= 2u) {
            RefreshRingCopies(inst, tab);
        }
    }
    inst.flags = static_cast<u16>(inst.flags & ~static_cast<u32>(ShapeInstance::Flag_SeedStored));
}

void RefreshRingCopies(nn::g3d::ShapeInstance& inst,
                       const nn::g3d::ShapeMemberTable& tab) {
    using nn::g3d::ShapeMemberTable;

    const nn::g3d::RingBuffer* pRing = inst.pRingBuffer;
    if (!pRing) return;

    const u32 h = inst.ring;
    const u32 cur = h & nn::g3d::RingState::CopyMask;
    const u32 shift = (cur << 1) | (cur << 4);
    const u64 curStale = ShapeMemberTable::CopyMemberBits << shift;
    const u32 count = (h >> nn::g3d::RingState::CountShift) & 3u;
    const u32 base = static_cast<u32>(static_cast<u64>(count) * inst.ringIndex);
    u64 d = inst.dirty;

    u64 curBit[ShapeMemberTable::MemberBitsPerCopy];
    for (s32 b = 0; b < ShapeMemberTable::MemberBitsPerCopy; ++b) {
        curBit[b] = Lsl64(1ull << b, shift);
    }

    u32 back = cur - 1u;
    u32 i = 1u;
    for (;;) {
        const u32 wrap = i > cur ? count : 0u;
        const u32 other = wrap + back;
        const u32 oshift = (other + (other << 3)) << 1;
        const u32 todo = static_cast<u32>(Lsr64(d, shift)) & ~static_cast<u32>(Lsr64(d, oshift));
        if (todo & ShapeMemberTable::CopyMemberBits) {
            const u8* pSrc = pRing->MapBlock(back + wrap + base);
            const u32 dstSlot = base + cur;
            u8* pDst = pRing->MapBlock(dstSlot);
            d = inst.dirty;
            for (s32 b = 0; b < ShapeMemberTable::SingleMemberBits; ++b) {
                if ((Lsr64(d, oshift) >> b) & 1u) continue;
                if (!(d & curBit[b])) continue;
                const s64 o = MemberOffset(tab, b);
                const u32 bytes = ShapeMemberTable::SingleMemberBytes[b];
                if (b == ShapeMemberTable::Member_World) {
                    MoveMemory(pDst + o, pSrc + o, bytes);
                } else if (bytes == 0xcu) {
                    u64 lo = 0;
                    u32 hi = 0;
                    nn::util::CopyMemory(&lo, pSrc + o, 8);
                    nn::util::CopyMemory(&hi, pSrc + o + 8, 4);
                    nn::util::CopyMemory(pDst + o + 8, &hi, 4);
                    nn::util::CopyMemory(pDst + o, &lo, 8);
                } else {
                    u32 w = 0;
                    nn::util::CopyMemory(&w, pSrc + o, 4);
                    nn::util::CopyMemory(pDst + o, &w, 4);
                }
                inst.dirty &= ~curBit[b];
                d = inst.dirty;
            }
            for (s32 b = ShapeMemberTable::SingleMemberBits; b < ShapeMemberTable::MemberBitsPerCopy; ++b) {
                if (!(d & curBit[b])) continue;
                if (d & Lsl64(1ull << b, oshift)) continue;
                const s64 o = static_cast<s64>(static_cast<s32>(
                    tab.offset[ShapeMemberTable::Member_Rows] +
                    ShapeMemberTable::RowStride * static_cast<u32>(b - ShapeMemberTable::SingleMemberBits)));
                u64 q[2];
                nn::util::CopyMemory(q, pSrc + o, 16);
                nn::util::CopyMemory(pDst + o, q, 16);
                inst.dirty &= ~curBit[b];
                if (b != ShapeMemberTable::MemberBitsPerCopy - 1) d = inst.dirty;
            }
            pRing->FlushBlock(dstSlot);
            d = inst.dirty;
            if (!(d & curStale)) return;
        }
        --back;
        ++i;
        if (count == i) return;
    }
}

// ---- Variant flags, pass bits, cascade masks --------------------------------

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
            if ((e->drawFlags >> 1) & 1u) set.summary |= 0x4u;
            if ((e->drawFlags >> 2) & 1u) set.summary |= 0x100000u;
            if ((e->drawFlags & 9u) == 1u && (((e->passBits >> 8) & 0x30u) != 0)) set.summary |= 0x1u;
        }
        set.passFlagsAny |= m.passFlags;
    }
}

void BuildModelCascadeMask(const ShadowQuality& q, PassUnit& unit, const f32 box[6]) {
    const UnitInfo& info = *unit.pInfo;
    const bool farActors = (q.flags8a & ShadowQualityFarActors) != 0;

    if ((info.flags & UnitInfoFlag::FarActor) && !farActors) {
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
            const s64 option = static_cast<u64>(k) < info.optionCount ? k : 0;
            bool clear = false;
            PassMaterialSet* set = unit.pMaterialSet;
            if (!(set->pMaterials[k].state & MaterialState::CastMask) &&
                (set->pViews[k * set->viewCount].flags & ViewEntryFlag::CastMask)) {
                const MaterialOptions* pOptions = info.pOptions;
                const u32 flag = unit.GetMaterialViewFlag(static_cast<s32>(k), ViewEntryFlag::ParamCast, 0);
                SetModelVariantFlag(*unit.pMaterialSet, static_cast<s32>(k), ViewEntryFlag::ParamCast, flag & 1u, 0);
                set = unit.pMaterialSet;
                const MaterialOptions& opt = pOptions[option];
                if (set->pMaterials[k].state & MaterialState::SkipCascades) {
                    clear = true;
                } else if (!farActors &&
                           (opt.shadow & MaterialShadowOption::FarModelMaterial) == MaterialShadowOption::FarModelMaterial) {
                    clear = true;
                } else if (set->pViews[k * set->viewCount].flags & ViewEntryFlag::CastMask) {
                    u32 h = opt.shadow;
                    u32 mask = (h & MaterialShadowOption::ModelShading) ? 0u : modelMask;
                    if ((h & MaterialShadowOption::ModelShading) && modelMask != 0) {
                        mask = modelMask;
                        const u32 qf = q.flags;
                        if (qf & ShadowQualityFlag::PerShape) {
                            const u32 shapes = (qf & ShadowQualityFlag::PerShapeBox)
                                                   ? PerShapeBox(q, unit, k, extent, invExtent)
                                                   : PerShapeSpheres(q, unit, k, extent, invExtent);
                            mask = shapes & modelMask;
                            h = opt.shadow;
                        }
                    }
                    if ((h & MaterialShadowOption::AllCascades) ||
                        ((info.flags & UnitInfoFlag::AllCascades) && q.unk20 == 1)) {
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

// ---- Instance LOD selection -------------------------------------------------

void ChooseInstanceLod(InstanceViewRecord& rec,
                       const LodQuery& query,
                       const LodGlobals& globals) {
    rec.occluderBits = static_cast<u8>(query.occluderBits);
    u32 lod8;
    if (rec.flags & LodViewRecordFlag::KeepLod) {
        lod8 = rec.lod;
    } else {
        s32 floor = query.minLod;
        s32 lod;
        if (rec.pLodSource != &rec.lod) {
            const s32 forced = *rec.pLodSource;
            const s32 m = query.lodCount - 1;
            lod = forced < m ? forced : m;
        } else if (query.pOwner == nullptr) {
            if (globals.ownerlessDistanceRule == 1) {
                const f32 a = rec.viewDepth + LodTableFloat(query.pLodTable, LodTableDistance);
                const f32 V = query.viewDepthLimit;
                if (a < V) {
                    const s32 n = query.lodCount;
                    if (static_cast<s64>(n) - 2 < 0) {
                        lod = floor;
                    } else {
                        const f32 f = (V - a) * LodTableFloat(query.pLodTable, LodTableStepScale);
                        if (f <= 1.0f) lod = TruncateToS32(f * static_cast<f32>(static_cast<u32>(n - 2)) + 1.0f);
                        else lod = n - 1;
                    }
                } else {
                    lod = floor;
                }
            } else {
                s32 k = query.lodCount;
                const f32 ps = rec.screenSize;
                for (;;) {
                    if (static_cast<s64>(k) - 1 < 0) {
                        lod = floor;
                        break;
                    }
                    const f32 T = LodTableFloat(query.pLodTable, LodTableSizeThresholds + 4u * static_cast<u32>(k));
                    k = k - 1;
                    if (ps < T) {
                        lod = k + 1;
                        break;
                    }
                }
            }
        } else {
            lod = EvalSceneLodRule(rec, query, globals);
            floor = query.minLod;
        }
        lod = lod > floor ? lod : floor;
        rec.lod = static_cast<u8>(lod);
        lod8 = static_cast<u32>(lod) & 0xffu;
    }
    if (lod8 >= query.pLodTable[LodTableCascadeCut]) {
        rec.visibilityMask &= ~LodViewMask::Cascades;
    }
}

}  // namespace gsys
