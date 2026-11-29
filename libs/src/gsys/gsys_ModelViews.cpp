#include "gsys/gsys_ModelViews.h"

#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <utility>

namespace gsys {

namespace {

inline f32 Min2PropagateNaN(f32 a, f32 b) {
    if (std::isnan(a)) return a;
    if (std::isnan(b)) return b;
    return a < b ? a : b;
}

inline f32 Max2PropagateNaN(f32 a, f32 b) {
    if (std::isnan(a)) return a;
    if (std::isnan(b)) return b;
    return a > b ? a : b;
}

inline f32 Min4PropagateNaN(const f32 v[4]) {
    return Min2PropagateNaN(Min2PropagateNaN(v[0], v[1]), Min2PropagateNaN(v[2], v[3]));
}

inline f32 Max4PropagateNaN(const f32 v[4]) {
    return Max2PropagateNaN(Max2PropagateNaN(v[0], v[1]), Max2PropagateNaN(v[2], v[3]));
}

inline f32 PlaneCorner(const f32 p[4], const f32 mn[3], const f32 mx[3]) {
    const f32 sx = p[0] < 0.0f ? mx[0] : mn[0];
    const f32 sy = p[1] < 0.0f ? mx[1] : mn[1];
    const f32 sz = p[2] < 0.0f ? mx[2] : mn[2];
    f32 v = p[0] * sx;
    v = std::fma(sy, p[1], v);
    v = std::fma(sz, p[2], v);
    return p[3] + v;
}

inline u32 RecordViewBits(u8 cameraIndex) {
    return cameraIndex == 0 ? ModelViewMask::kCamera0Views : (1u << (cameraIndex & 31));
}

inline const ViewCamera& CameraOf(const ModelViewRecord& r) {
    return *r.pView->ppCameras[r.pModelParams->cameraIndex];
}

u32 AlignedLodBufferSize(const LodBuffer& b, const LodFlushGlobals& g, bool fieldKnown) {
    const u32 size = b.elementSize;
    u64 fn = b.pVtable ? b.pVtable->alignment : 0;
    u32 s = 0, a = 0;
    if (fn == g.defaultAlignmentFn) {
        s = size + 0xffu;
        a = 0x100u;
    } else {
        u32 a0 = 0;
        if (fieldKnown && fn == g.fieldAlignmentFn) {
            a0 = b.fieldAlignment;
        } else {
            a0 = static_cast<u32>(b.GetAlignment());
            fn = b.pVtable ? b.pVtable->alignment : 0;
        }
        s = size + a0 - 1u;
        if (fn == g.defaultAlignmentFn) {
            a = 0x100u;
        } else if (fieldKnown && fn == g.fieldAlignmentFn) {
            a = b.fieldAlignment;
        } else {
            a = static_cast<u32>(b.GetAlignment());
        }
    }
    return s & (0u - a);
}

inline u32 MergePassedBit(u32 o, u64 res, u32 bit) {
    const bool ne = res != 0 || (o & bit) != 0;
    return ne ? (o | bit) : (o & ~bit);
}

u32 DefaultCascadeBoxBits(const ModelCascadeSet& set, const f32 box[6], u32 activeMask) {
    u32 kept = 0;
    const s32 count = set.cascadeCount;
    for (s32 c = 0; c < count; ++c) {
        const u32 bit = 1u << ((static_cast<u32>(c) + ModelViewMask::kCascade0Bit) & 31);
        if ((activeMask & bit) == 0) continue;
        const u32 idx = static_cast<u32>(c) < set.planesCount ? static_cast<u32>(c) : 0u;
        const ModelCascadePlanes& cp = set.pCascadePlanes[idx];
        bool outside = false;
        for (s32 p = 0; p < cp.planeCount; ++p) {
            const f32* pl = cp.planes[p];
            const f32 sx = pl[0] < 0.0f ? box[3] : box[0];
            const f32 sy = pl[1] < 0.0f ? box[4] : box[1];
            const f32 sz = pl[2] < 0.0f ? box[5] : box[2];
            const f32 d = pl[3] + std::fma(sz, pl[2], std::fma(sy, pl[1], pl[0] * sx));
            if (d > 0.0f) {
                outside = true;
                break;
            }
        }
        if (!outside) kept |= bit;
    }
    return kept;
}

u32 DefaultCascadeSphereBits(const ModelCascadeSet& set, const f32 sphere[4], u32 activeMask) {
    u32 kept = 0;
    const s32 count = set.cascadeCount;
    const f32 sx = sphere[0], sy = sphere[1], sz = sphere[2], r = sphere[3];
    for (s32 c = 0; c < count; ++c) {
        const u32 bit = 1u << ((static_cast<u32>(c) + ModelViewMask::kCascade0Bit) & 31);
        if ((activeMask & bit) == 0) continue;
        const u32 idx = static_cast<u32>(c) < set.planesCount ? static_cast<u32>(c) : 0u;
        const ModelCascadePlanes& cp = set.pCascadePlanes[idx];
        bool outside = false;
        for (s32 p = 0; p < cp.planeCount; ++p) {
            const f32* pl = cp.planes[p];
            const f32 d = pl[3] + std::fma(sz, pl[2], std::fma(sy, pl[1], pl[0] * sx));
            if (d > r) {
                outside = true;
                break;
            }
        }
        if (!outside) kept |= bit;
    }
    return kept;
}

void FlushIfLodChanged(ModelInstance& inst, const ModelInstanceCullGlobals& cg) {
    if ((inst.flags & ModelInstanceFlag::kLodChanged) && inst.pLodBuffer) {
        FlushInstanceLod(inst, *inst.pLodBuffer, cg.lodFlush);
    }
}

template <bool G0, bool G1>
void InstanceRecordTail(const ModelInstanceCullArgs& a, InstanceViewRecord& rec, u32 view,
                        const QueryGlobals& qg) {
    if constexpr (G0 && G1) {
        RotateQueryRecord(a.pModel, rec, view, a.count, true, qg);
    } else if constexpr (G0) {
        RotateQueryRecord(a.pModel, rec, view, a.count, false, qg);
    } else if constexpr (G1) {
        rec.resultSum = 0;
        rec.resultRatio = 0.0f;
        rec.readbackFrame = 0;
        const s32 qcount = a.pModel ? a.pModel->GetQueryCount() : 0;
        const s32 slots = static_cast<s32>(static_cast<u32>(qcount) * static_cast<u32>(a.count));
        rec.querySlotCount = static_cast<u32>(slots);
        rec.queryBlock = (slots >= 1 && qg.pPool && qg.pAlloc)
                             ? reinterpret_cast<u64>(&AllocQueryBlock(*qg.pPool, slots, *qg.pAlloc))
                             : 0;
    } else {
        rec.querySlotCount = 0;
        rec.queryBlock = 0;
        rec.resultSum = 0;
        rec.resultRatio = 0.0f;
        rec.readbackFrame = 0;
    }
}

template <u32 E>
bool CullInstancesViewEntry(const ModelInstanceCullArgs& a, const LodGlobals& lg, const ModelInstanceCullGlobals& cg,
                            const QueryGlobals& qg) {
    constexpr u32 G = E >> 2;
    constexpr bool First = (E & 2u) != 0;
    constexpr bool Last = (E & 1u) != 0;
    constexpr bool G0 = (G & 1u) != 0;
    constexpr bool G1 = (G & 2u) != 0;
    constexpr bool G2 = (G & 4u) != 0;
    constexpr bool G3 = (G & 8u) != 0;
    constexpr bool G4 = (G & 16u) != 0;

    const ModelInstanceCullModel& model = *a.pModel;
    ModelViewRecord& ctx = *a.pRecord;
    const ModelView* pV = ctx.pView;
    const u32 flags16 = a.flags & 0xffffu;
    const u32 view = pV->viewIndex;
    const u8* pT = model.pLodTables + (static_cast<u64>(view) << 8);
    const ViewCamera* pC = pV->ppCameras[model.pParams->cameraIndex];
    [[maybe_unused]] const GridOccluder* pO = nullptr;
    if constexpr (G4) pO = ((a.flags >> ModelCullFlags::kOccluderBit) & 1u) ? pV->pOccluder : nullptr;

    ModelInstanceSet* pM = model.pInstanceSet;
    ModelVisibleList& L = pM->pVisibleLists[pM->viewCount > view ? view : 0u];
    L.pEntries = nullptr;
    L.count = 0;
    L.pEntries = cg.pArenaCursor;
    const s32 n = (flags16 & ModelCullFlags::kLodCount) ? model.lodCount : 1;
    const u32 gate = model.pQueryObject ? model.pQueryObject->Gate() : 0u;

    LodQuery P{};
    P.pLodTable = pT;
    P.pCamera = pC;
    P.pOwner = model.pLodOwner;
    P.viewIndex = view;
    P.lodCount = n;
    P.viewDepthLimit = pV->viewDepthLimit;

    u64 visible = 0;
    const u32 count = pM->instanceCount;
    if (count != 0) {
        const u32 adjust = gate & ((model.queryFlags >> ModelQueryFlag::kMoveSphereBit) & 1u);
        const u32 viewBit = 1u << (view & 31);
        for (u32 k = 0; k < count; ++k) {
            ModelInstance& inst = *pM->ppInstances[k];
            if (!((inst.flags >> ModelInstanceFlag::kHasRecordsBit) & 1u)) continue;
            InstanceViewRecord& rec = inst.pViewRecords[view];
            rec.visibilityMask = 0;
            if constexpr (First) InstanceRecordTail<G0, G1>(a, rec, view, qg);
            if (!(inst.flags & ModelInstanceFlag::kDraw)) {
                if constexpr (Last) FlushIfLodChanged(inst, cg);
                continue;
            }
            if (!(inst.viewMask & viewBit)) {
                if constexpr (Last) FlushIfLodChanged(inst, cg);
                continue;
            }

            ctx.mask = ctx.fullMask;
            const f32* pSp = inst.pWorldSphere;
            f32 copy[4];
            if (adjust != 0) {
                std::memcpy(copy, inst.pWorldSphere, 16);
                pSp = copy;
                InstanceQuery h{};
                h.kind = ModelQueryKind::kSphere;
                h.pModel = &model;
                h.pInstance = &inst;
                h.viewIndex = view;
                h.pCamera = pC;
                h.pSphere = copy;
                if (model.pQueryObject) model.pQueryObject->AdjustInstance(h);
            }

            const f32 z = std::fma(pC->viewRows[2][2], pSp[2],
                                   std::fma(pC->viewRows[2][0], pSp[0], pC->viewRows[2][1] * pSp[1])) +
                          pC->viewRows[2][3];
            rec.viewDepth = z;
            f32 ps = 0.0f;
            if (z >= 0.0f || std::isnan(z)) ps = 3.4028235e38f;
            else ps = -(pC->invTanHalfFovy * pSp[3]) / z;
            rec.screenSize = ps;
            const f32 zr = z + pSp[3];
            P.pSphere = pSp;
            P.pSubject = &inst;
            P.occluderBits = 0;
            P.minLod = ctx.minLod;
            P.subjectIsInstance = 1;
            ctx.maxDepth = ctx.maxDepth > zr ? ctx.maxDepth : zr;
            ctx.screenSize = ctx.screenSize > ps ? ctx.screenSize : ps;

            if constexpr (G4) {
                bool culled = false;
                if (pO != nullptr) {
                    const f32 r = pSp[3];
                    const f32 rz = rec.viewDepth;
                    const f32 d = r - rz;
                    if (pC->nearDistance > d || std::isnan(pC->nearDistance) || std::isnan(d)) {
                        culled = true;
                    } else {
                        const f32 vx =
                            std::fma(pC->viewRows[0][2], pSp[2],
                                     std::fma(pC->viewRows[0][0], pSp[0], pC->viewRows[0][1] * pSp[1])) +
                            pC->viewRows[0][3];
                        const f32 vy =
                            pC->viewRows[1][3] +
                            std::fma(pC->viewRows[1][2], pSp[2],
                                     std::fma(pC->viewRows[1][0], pSp[0], pSp[1] * pC->viewRows[1][1]));
                        f32 m[4];
                        for (s32 i = 0; i < 4; ++i) {
                            m[i] = std::fma(pC->sidePlanes[i][2], rz,
                                            std::fma(pC->sidePlanes[i][1], vy, pC->sidePlanes[i][0] * vx)) -
                                   pC->sidePlanes[i][3];
                        }
                        if (!(Max4PropagateNaN(m) < r)) {
                            culled = true;
                        } else {
                            const f32 nearest = -rz - r;
                            if (nearest < pO->minDepth) {
                                culled = false;
                            } else {
                                const sead::Sphere3f vc{{vx, vy, rz}, r};
                                const u32 t = TestOccluderSphere(*pO, vc, nearest);
                                if (!(t & OccluderResult::kNotProvenVisible)) {
                                    culled = false;
                                } else if (t & OccluderResult::kCellBitsMask) {
                                    P.occluderBits |= (t & OccluderResult::kCellBitsMask);
                                    culled = false;
                                } else {
                                    culled = true;
                                }
                            }
                        }
                    }
                } else {
                    const f32 rz = rec.viewDepth;
                    const f32 r = pSp[3];
                    if (pC->nearDistance - r > -rz) {
                        culled = true;
                    } else {
                        const f32 vx =
                            pC->viewRows[0][3] +
                            std::fma(pC->viewRows[0][2], pSp[2],
                                     std::fma(pC->viewRows[0][1], pSp[1], pC->viewRows[0][0] * pSp[0]));
                        const f32 vy =
                            pC->viewRows[1][3] +
                            std::fma(pC->viewRows[1][2], pSp[2],
                                     std::fma(pC->viewRows[1][1], pSp[1], pC->viewRows[1][0] * pSp[0]));
                        f32 m[4];
                        for (s32 i = 0; i < 4; ++i) {
                            m[i] = std::fma(pC->sidePlanes[i][2], rz,
                                            std::fma(pC->sidePlanes[i][1], vy, pC->sidePlanes[i][0] * vx)) -
                                   pC->sidePlanes[i][3];
                        }
                        culled = !(Max4PropagateNaN(m) < r);
                    }
                }
                if (culled) {
                    const u8 b = ctx.pModelParams->cameraIndex;
                    const u32 keep = b == 0 ? ~ModelViewMask::kCamera0Views : ~(1u << (b & 31));
                    ctx.mask &= keep;
                }
            }

            if constexpr (G2) {
                const u8 cameraIndex = ctx.pModelParams->cameraIndex;
                const u32 vb = RecordViewBits(cameraIndex);
                if ((vb & ctx.mask) != 0 && ((inst.flags >> ModelInstanceFlag::kEntryFrom90Bit) & 1u)) {
                    InstanceConditionalBlock* pQ = inst.pConditionalBlock;
                    if (pQ != nullptr) {
                        const u32 bit = 1u << (ctx.pView->viewIndex & 31);
                        if (ctx.maxDepth < ctx.pView->nearFlagDepth) {
                            pQ->nearViews = static_cast<u16>(pQ->nearViews | bit);
                            ctx.flags |= ModelRecordFlag::kNearDepth;
                        } else {
                            pQ->nearViews = static_cast<u16>(pQ->nearViews & ~bit);
                        }
                    }
                }
            }

            if constexpr (G3) {
                CalcModelCascadeMaskInstance(rec.screenSize, ctx, *a.pCascades, pSp);
            }
            const u32 mask = ctx.mask;
            if (mask == 0) continue;

            rec.visibilityMask = mask;
            ChooseInstanceLod(rec, P, lg);
            StoreModelInstanceLodNibble(inst, rec.lod, view, cg.frameParity);
            if constexpr (Last) FlushIfLodChanged(inst, cg);
            u32 m3 = rec.visibilityMask;
            if (m3 & ModelViewMask::kView) {
                if (rec.occluderBits == 0 && a.pReadback != nullptr) {
                    ReadbackSet* pRb = a.pReadback;
                    const u32 ri = pRb->recordCount > view ? view : 0u;
                    ReadbackRecord& R = pRb->pRecords[ri];
                    if ((kReadbackRequested & ~static_cast<u32>(R.flags)) == 0) {
                        ReadbackQueue& Q = R.pQueues[R.queueIndex];
                        const u32 slot = Q.counter;
                        Q.counter = slot + 1u;
                        if (slot < Q.capacity) {
                            ReadbackEntry& e = Q.pEntries[static_cast<s32>(slot)];
                            e.kind = ReadbackKind::kInstance;
                            e.pSubject = &inst;
                        }
                    }
                }
                m3 = rec.visibilityMask;
            }
            if (m3 == 0) continue;
            visible |= m3;
            AddModelVisibleListEntry(L, inst, static_cast<s32>(view), m3, rec.lod);
            if ((inst.flags >> ModelInstanceFlag::kContextBit) & 1u) {
                ctx.flags |= ModelRecordFlag::kHadFlaggedInstance;
            }
        }
    }
    if (cg.pArena != nullptr) CommitCullArena(L, a.arena, *cg.pArena);
    ctx.mask = static_cast<u32>(visible);
    return visible != 0;
}

using InstanceViewEntryFn = bool (*)(const ModelInstanceCullArgs&, const LodGlobals&, const ModelInstanceCullGlobals&,
                                     const QueryGlobals&);

template <u32... I>
constexpr std::array<InstanceViewEntryFn, sizeof...(I)> MakeInstanceViewTable(std::integer_sequence<u32, I...>) {
    return {&CullInstancesViewEntry<I>...};
}

constexpr auto kInstanceViewTable = MakeInstanceViewTable(std::make_integer_sequence<u32, 128>{});

// ---- Model views template (64 entries) --------------------------------------

template <bool B0, bool B1>
void ModelQueryTail(ViewsModel& model, ModelLodBlock& T, u32 view, s32 count, const ViewsGlobals& g) {
    if constexpr (B0 && B1) {
        RotateQueryRecord(&model, T.record, view, count, true, g.query);
    } else if constexpr (B0) {
        RotateQueryRecord(&model, T.record, view, count, false, g.query);
    } else if constexpr (B1) {
        T.record.resultSum = 0;
        T.record.resultRatio = 0.0f;
        T.record.readbackFrame = 0;
        const s32 qcount = model.GetQueryCount();
        const s32 slots = static_cast<s32>(static_cast<u32>(qcount) * static_cast<u32>(count));
        T.record.querySlotCount = static_cast<u32>(slots);
        T.record.queryBlock = (slots >= 1 && g.query.pPool && g.query.pAlloc)
                                  ? reinterpret_cast<u64>(&AllocQueryBlock(*g.query.pPool, slots, *g.query.pAlloc))
                                  : 0;
    } else {
        T.record.querySlotCount = 0;
        T.record.queryBlock = 0;
        T.record.resultSum = 0;
        T.record.resultRatio = 0.0f;
        T.record.readbackFrame = 0;
    }
}

void RequestModelReadback(const ViewsModel& model, const ModelLodBlock& T, const CullCalc& k, u32 view) {
    if (!(T.record.visibilityMask & ModelViewMask::kView) || T.record.occluderBits != 0) return;
    ReadbackRecord& rr = k.pReadback[k.readbackCount > view ? view : 0u];
    if ((kReadbackRequested & ~static_cast<u32>(rr.flags)) != 0) return;
    ReadbackQueue& q = rr.pQueues[rr.queueIndex];
    const u32 slot = q.counter;
    q.counter = slot + 1u;
    if (slot >= q.capacity) return;
    ReadbackEntry& e = q.pEntries[static_cast<s32>(slot)];
    e.kind = ReadbackKind::kModel;
    e.pSubject = model.pSelf;
}

template <u32 Index>
u32 CullModelViewsEntry(ViewsModel& model, const ModelView* pViews, s32 count, ModelViewRecord* pRecs, CullCalc* pCalc,
                        u32 mask, u64 flags, s32 arena, const ViewsGlobals& g) {
    constexpr bool B0 = (Index & 1u) != 0;
    constexpr bool B1 = (Index & 2u) != 0;
    constexpr bool B2 = (Index & 4u) != 0;
    constexpr bool B3 = (Index & 8u) != 0;
    constexpr bool B4 = (Index & 16u) != 0;
    constexpr bool B5 = (Index & 32u) != 0;
    constexpr u32 kGroup = Index & 31u;
    const u32 F = static_cast<u32>(flags) & 0xffffu;

    s32 idx[64];
    s32 n = 0;
    if (count >= 1 && !((model.flags >> ViewsModelFlag::kNoViewsBit) & 1u)) {
        const ModelView* pV = pViews;
        for (u64 i = 0; i != static_cast<u32>(count); ++i, ++pV) {
            if ((mask >> (pV->viewIndex & 31)) & 1u) idx[n++] = static_cast<s32>(i);
        }
    }

    const s32 lodn = (F & ModelCullFlags::kLodCount) ? model.lodCount : 1;
    const u32 g1 = model.pQueryObject ? model.pQueryObject->Gate() : 0u;
    const u32 flagsA = model.queryFlags;
    const u32 g2 = model.pQueryObject ? model.pQueryObject->Gate() : 0u;
    const u32 flagsB = model.queryFlags;
    ViewsInstanceSet* pX = model.pInstanceSet;
    f32 copy[4] = {};
    if (n - 1 < 0) {
        pRecs[0].pView = nullptr;
        return mask;
    }

    [[maybe_unused]] const u32 moveBox = g2 & ((flagsB & ModelQueryFlag::kMoveBox) >> ModelQueryFlag::kMoveBoxBit);
    const u32 moveSphere = g1 & ((flagsA & ModelQueryFlag::kMoveSphere) >> ModelQueryFlag::kMoveSphereBit);
    u8 baseFlags = 0;
    if constexpr (B5 && B3) baseFlags = ModelRecordFlag::kFlags8Bits;
    else if constexpr (B5) baseFlags = ModelRecordFlag::kFlags8Bit3;
    else if constexpr (B3) {
        baseFlags = ((F >> ModelCullFlags::kRecordFlags8Bit) & 1u) ? ModelRecordFlag::kFlags8Bits : 0u;
    } else {
        baseFlags = static_cast<u8>(((F >> ModelCullFlags::kRecordFlags8Bit) & 1u) << ModelRecordFlag::kFlags8Bit3Bit);
    }

    u32 result = mask;
    s64 cnt = 0;
    for (s64 kk = 0; kk != n; ++kk) {
        const ModelView& V = pViews[idx[kk]];
        const ModelViewCullParams* pParams = model.pParams;
        const u32 view = V.viewIndex;
        const ViewCamera* pC = V.ppCameras[pParams->cameraIndex];
        const f32* pSph = pX ? model.pInstanceSet->sphere : model.pSphere;
        if (moveSphere) {
            std::memcpy(copy, pSph, sizeof copy);
            pSph = copy;
            ModelQuery a{};
            a.kind = ModelQueryKind::kSphere;
            a.pModel = &model;
            a.viewIndex = view;
            a.pCamera = pC;
            a.pSphere = copy;
            if (model.pQueryObject) model.pQueryObject->AdjustModel(a);
            pParams = model.pParams;
        }
        ModelLodBlock* pBlocks = model.pLodBlocks;
        ModelViewRecord& R = pRecs[cnt];
        R.pView = &V;
        R.pModelParams = pParams;
        R.screenSize = 0.0f;
        R.minLod = 0;
        R.occluderBits = 0;
        u32 full = RecordViewBits(pParams->cameraIndex);
        R.fullMask = full;
        const u32 modelBits = pParams->cullBits;
        const u32 viewBits = V.cullBits;
        if (((pParams->flags >> ModelCullFlag::kSecondCameraBit) & 1u) &&
            ((V.flags >> ModelViewFlag::kSecondCameraBit) & 1u)) {
            full |= ModelViewMask::kSecondCamera;
            R.fullMask = full;
        }
        const u32 cullBits = viewBits & modelBits;
        if ((cullBits >> ModelViewCullBit::kCascadesBit) & 1u) {
            full = ((pParams->cullBits & kModelCascadeBits) << ModelViewMask::kCascade0Bit) | full;
            R.fullMask = full;
        }
        if ((cullBits >> ModelViewCullBit::kMaskBit9Bit) & 1u) {
            full |= ModelViewMask::kBit9;
            R.fullMask = full;
        }
        R.lod = 0;
        R.unk18 = V.unk03 & pParams->unk31;
        R.maxDepth = -3.40282347e+38f;
        R.fade = 1.0f;
        R.mask = full;
        R.unk14 = kRecordUnk14Initial;
        R.flags = static_cast<u8>(baseFlags |
                                  (((cullBits >> ModelViewCullBit::kCascadesBit) & 1u) << ModelRecordFlag::kCascadeTestBit) |
                                  (((V.flags >> ModelViewFlag::kRecordFlag5Bit) & 1u) << ModelRecordFlag::kView5Bit));

        const u32 bit = 1u << (view & 31);
        if (model.GetQueryCount() >= 1) {
            s32 j = 0;
            do {
                QueryObject* pO = model.GetQueryObject(j);
                j = j + 1;
                if (pO) {
                    pO->passedViews &= ~bit;
                    pO->passedViewsSecond &= ~bit;
                }
            } while (j < model.GetQueryCount());
        }

        ModelLodBlock& T = pBlocks[view];
        bool keep = false;
        if (pX != nullptr) {
            keep = false;
            if (pX->instanceCount != 0) {
                const f32* pLo = pX->box;
                const f32* pHi = pX->box + 3;
                if constexpr (B4) {
                    if (moveBox) {
                        f32 clo[3], chi[3];
                        std::memcpy(clo, pLo, sizeof clo);
                        std::memcpy(chi, pHi, sizeof chi);
                        ModelQuery a{};
                        a.kind = ModelQueryKind::kBox;
                        a.pModel = &model;
                        a.viewIndex = view;
                        a.pCamera = pC;
                        a.pBoxMin = clo;
                        a.pBoxMax = chi;
                        if (model.pQueryObject) model.pQueryObject->AdjustModel(a);
                    }
                    const u8 cameraIndex = R.pModelParams->cameraIndex;
                    if (!TestCameraAabb5(CameraOf(R).worldBounds, pLo, pHi)) {
                        R.mask &= ~RecordViewBits(cameraIndex);
                    }
                    if ((R.fullMask >> ModelViewMask::kSecondCameraBit) & 1u) {
                        if (!(TestCameraAabb5(R.pView->GetSecondCamera()->worldBounds, pLo, pHi) & 1u)) {
                            R.mask &= ~ModelViewMask::kSecondCamera;
                        }
                    }
                }
                if constexpr (B3 && !B5) {
                    if (!(pLo[0] > pHi[0]) && !(pLo[1] > pHi[1]) && !(pLo[2] > pHi[2])) {
                        CalcModelCascadeMaskBox(1.0f, R, pCalc->cascades, pX->box, static_cast<u32>(arena));
                    }
                }
                T.record.visibilityMask = R.mask;
                if (T.record.visibilityMask != 0 || ((model.pParams->flags >> ModelCullFlag::kKeepEmptyBit) & 1u)) {
                    const u32 entry = kGroup * 4u + (kk == 0 ? 2u : 0u) + (kk == n - 1 ? 1u : 0u);
                    const u32 r = model.CallInstancesView(entry, R, count, pCalc, F, arena);
                    keep = (r & 1u) != 0;
                }
            }
        } else {
            const ViewCamera& c = *pC;
            f32 z = std::fma(c.viewRows[2][0], pSph[0], c.viewRows[2][1] * pSph[1]);
            z = std::fma(c.viewRows[2][2], pSph[2], z);
            z = z + c.viewRows[2][3];
            T.record.viewDepth = z;
            f32 ps = 0.0f;
            if (z < 0.0f) ps = -(c.invTanHalfFovy * pSph[3]) / z;
            else ps = 3.40282347e+38f;
            T.record.screenSize = ps;
            R.screenSize = ps;
            R.maxDepth = z + pSph[3];
            if constexpr (B4) TestModelSphereViewRecord(T.record.viewDepth, R, pSph, F);
            if constexpr (B3 && !B5) {
                CalcModelCascadeMaskSphere(R.screenSize, R, pCalc->cascades, pSph, static_cast<u32>(arena));
            }
            T.record.visibilityMask = R.mask;
            const bool doLod =
                T.record.visibilityMask != 0 || ((model.pParams->flags >> ModelCullFlag::kKeepEmptyBit) & 1u);
            bool tailAndCull = !doLod;
            if (doLod) {
                LodQuery P{};
                P.pLodTable = T.lodTable;
                P.pCamera = pC;
                P.pSphere = pSph;
                P.pOwner = model.pLodOwner;
                P.viewIndex = view;
                P.occluderBits = R.occluderBits;
                P.minLod = R.minLod;
                P.lodCount = lodn;
                P.viewDepthLimit = V.viewDepthLimit;
                P.pSubject = model.pUnit;
                P.subjectIsInstance = 0;
                ChooseInstanceLod(T.record, P, g.lod);
                R.mask = T.record.visibilityMask;
                if (R.mask == 0 && !((model.pParams->flags >> ModelCullFlag::kKeepEmptyBit) & 1u)) {
                    tailAndCull = true;
                }
            }
            if (tailAndCull) {
                ModelQueryTail<B0, B1>(model, T, view, count, g);
                keep = false;
            } else {
                if constexpr (B2) {
                    if (R.maxDepth < R.pView->nearFlagDepth) R.flags |= ModelRecordFlag::kNearDepth;
                }
                RequestModelReadback(model, T, *pCalc, view);
                ModelQueryTail<B0, B1>(model, T, view, count, g);
                keep = true;
            }
        }

        if (!keep) {
            result &= ~bit;
            continue;
        }
        if constexpr (B2 && B4) {
            if (model.pNearViewBits != nullptr && ((R.flags >> ModelRecordFlag::kNearDepthBit) & 1u)) {
                model.pNearViewBits->nearViews =
                    static_cast<u16>(model.pNearViewBits->nearViews | (1u << (R.pView->viewIndex & 31)));
            }
        }
        const u8 lodv = T.record.lod;
        const ViewCamera& C2 = CameraOf(R);
        const f32 t = (C2.nearDistance - R.maxDepth) * C2.fadeScale;
        f32 f = t > 1.0f ? 1.0f : t;
        f = t < 0.0f ? 0.0f : f;
        R.lod = lodv;
        const s32 want = static_cast<s32>(R.pModelParams->lodBias) + static_cast<s32>(lodv);
        const s32 last = static_cast<s32>(model.lodCount) - 1;
        R.biasedLod = static_cast<u8>(want < last ? want : last);
        R.fade = f;
        if ((R.mask & RecordViewBits(R.pModelParams->cameraIndex)) == 0) R.unk14 = kRecordUnk14Culled;
        if (!((R.mask >> ModelViewMask::kSecondCameraBit) & 1u)) R.unk14 &= ~kRecordUnk14Culled;
        cnt = cnt + 1;
    }
    pRecs[static_cast<s32>(cnt)].pView = nullptr;
    return result;
}

using ModelViewsEntryFn = u32 (*)(ViewsModel&, const ModelView*, s32, ModelViewRecord*, CullCalc*, u32, u64, s32,
                                  const ViewsGlobals&);

template <u32... I>
constexpr std::array<ModelViewsEntryFn, sizeof...(I)> MakeModelViewsTable(std::integer_sequence<u32, I...>) {
    return {&CullModelViewsEntry<I>...};
}

constexpr auto kModelViewsTable = MakeModelViewsTable(std::make_integer_sequence<u32, 64>{});

}  // namespace

// ---- Public functions -------------------------------------------------------

bool TestCameraAabb(const CameraWorldBounds& c, const f32 mn[3], const f32 mx[3]) {
    const f32 a[4] = {c.bounds.max.x - mn[0], c.bounds.max.y - mn[1], c.bounds.max.z - mn[2], 0.0f};
    if (Min4PropagateNaN(a) < 0.0f) return false;
    const f32 b[4] = {mx[0] - c.bounds.min.x, mx[1] - c.bounds.min.y, mx[2] - c.bounds.min.z, 0.0f};
    if (Min4PropagateNaN(b) < 0.0f) return false;
    const f32 e[4] = {PlaneCorner(c.planes[0], mn, mx), PlaneCorner(c.planes[1], mn, mx),
                      PlaneCorner(c.planes[2], mn, mx), PlaneCorner(c.planes[3], mn, mx)};
    if (Max4PropagateNaN(e) > 0.0f) return false;
    const f32 e4 = PlaneCorner(c.planes[4], mn, mx), e5 = PlaneCorner(c.planes[5], mn, mx);
    if (Max2PropagateNaN(e4, e5) > 0.0f) return false;
    return true;
}

u32 TestCameraAabb5(const CameraWorldBounds& c, const f32 lo[3], const f32 hi[3]) {
    const f32 d0[4] = {c.bounds.max.x - lo[0], c.bounds.max.y - lo[1], c.bounds.max.z - lo[2], 0.0f};
    if (Min4PropagateNaN(d0) < 0.0f) return 0u;
    const f32 d1[4] = {hi[0] - c.bounds.min.x, hi[1] - c.bounds.min.y, hi[2] - c.bounds.min.z, 0.0f};
    if (Min4PropagateNaN(d1) < 0.0f) return 0u;
    const f32 m[4] = {PlaneCorner(c.planes[0], lo, hi), PlaneCorner(c.planes[1], lo, hi),
                      PlaneCorner(c.planes[2], lo, hi), 0.0f};
    if (Max4PropagateNaN(m) > 0.0f) return 0u;
    const f32 a = PlaneCorner(c.planes[4], lo, hi), b = PlaneCorner(c.planes[5], lo, hi);
    if (Max2PropagateNaN(a, b) > 0.0f) return 0u;
    return 1u;
}

bool TestCubeFaceSphere(const CubeFaceCamera& c, const f32 s[4]) {
    const f32 x = s[0], y = s[1], z = s[2], r = s[3];
    f32 p[4];
    for (s32 i = 0; i < 4; ++i) {
        f32 v = c.viewColumns[0][i] * x;
        v = std::fma(c.viewColumns[1][i], y, v);
        v = std::fma(c.viewColumns[2][i], z, v);
        p[i] = c.viewColumns[3][i] + v;
    }
    const f32 nz = -p[2];
    if (c.nearDistance - r > nz) return false;
    const f32 farD = nz - r;
    if (c.farDistance < farD) return false;
    f32 d[4];
    for (s32 j = 0; j < 4; ++j) {
        f32 v = c.sidePlanes[j][0] * p[0];
        v = std::fma(c.sidePlanes[j][1], p[1], v);
        v = std::fma(c.sidePlanes[j][2], p[2], v);
        d[j] = v - c.sidePlanes[j][3];
    }
    return Max4PropagateNaN(d) < r;
}

QueryBlock& AllocQueryBlock(QueryPool& pool, s32 slots, const QueryAllocGlobals& g) {
    const u32 n = static_cast<u32>(slots);
    const u32 i = (pool.frameSlot + 1u) % 3u;
    const u32 mark = pool.blockMark[i];
    const u32 pending = pool.frameCursor[i];
    const u32 capacity = pool.capacity;
    const u32 ring = pool.blockRingSize;

    const u32 index = pool.blockIndex;
    const bool overflow = index == mark;
    const u32 next = index + 1u;
    const u32 q = ring != 0 ? next / ring : 0u;
    pool.blockIndex = next - q * ring;

    const u32 c = pool.cursor;
    const u32 end = c + n;
    const bool covers = c <= pending && pending < end;
    bool hit = covers;
    u32 start = 0, stored = 0;
    if (end <= capacity) {
        start = c;
        stored = end;
    } else {
        hit = (pending < n) || hit;
        start = 0;
        stored = n;
    }
    pool.cursor = stored;
    if (overflow || hit) pool.status |= kQueryPoolOverflow;

    QueryBlock& B = pool.pBlocks[static_cast<s64>(static_cast<s32>(index < pool.blockCount ? index : 0u))];
    const GpuMemoryPool* pMp = pool.source.pMemory;
    u64 offset = static_cast<u64>(start) << 5;
    u32 word = 0;
    if (pMp != nullptr) {
        u64 base = 0;
        if (pMp->pBase != nullptr) base = pool.source.baseOffset - pMp->pBase->address;
        word = pMp->unk10c;
        offset = base + offset;
    }
    B.reportOffset = offset;
    B.poolWord = word;
    B.pMemory = pMp;
    B.pReportSource = &pool.source;
    u8* pFlags = nullptr;
    if (slots >= 1 && pool.pFlags != nullptr) {
        B.flagCount = n;
        const u32 fs = start < pool.flagCapacity ? start : 0u;
        pFlags = pool.pFlags + static_cast<s64>(static_cast<s32>(fs));
        B.pSlotFlags = pFlags;
    } else {
        pFlags = B.pSlotFlags;
    }
    B.slotsPerRow = static_cast<u16>(n);
    B.unk0e = 1;
    B.reportBytes = n << 5;
    if (pFlags != nullptr && slots > 0) {
        std::memset(pFlags, 0, static_cast<usize>(static_cast<s64>(slots)));
    }

    if (B.state & kQueryBlockBufferLive) {
        B.Finalize();
        if (g.pLiveBuffers) *g.pLiveBuffers -= 1u;
    }
    B.InitializeStorage(g.device, B.pMemory, B.reportOffset, B.reportBytes);
    if (g.pLiveBuffers) *g.pLiveBuffers += 1u;
    B.state = static_cast<u8>(B.state | kQueryBlockBufferLive);
    B.issueFrame = g.frame;
    pool.allocationCount += 1u;
    pool.allocatedSlots += n;
    return B;
}

bool ReadQueryResult(const QueryBlock& b, u64& res, s32 a2, s32 a3) {
    const u32 slot = static_cast<u32>(a2) * b.slotsPerRow + static_cast<u32>(a3);
    const u64 at = b.reportOffset + (static_cast<u64>(slot) << 5);
    if (b.pMemory && ((b.pMemory->GetFlags() >> kMemoryPoolCpuCachedBit) & 1u)) {
        const u64 lo = at & ~0x3full;
        b.pMemory->InvalidateMappedRange(lo, ((at + 0x5fu) & ~0x3full) - lo);
    }
    u64 base = 0;
    if (b.pReportSource && b.pReportSource->pMemory) {
        base = reinterpret_cast<u64>(b.pReportSource->pMemory->pCpuMap);
    }
    std::memcpy(&res, reinterpret_cast<const void*>(base + at), 8);
    return res != 0;
}

void FlushInstanceLod(ModelInstance& inst, const LodBuffer& b, const LodFlushGlobals& g) {
    if (!(inst.flags & ModelInstanceFlag::kLodChanged)) return;
    const u16 h88 = inst.unk88;
    const u32 lo = h88 & 3u;
    const u32 slot = ((static_cast<u32>(h88) >> 2) & 3u) * inst.unk84 + lo;
    const u32 nibbles = inst.lodNibbles;
    u8* const pMap = b.pCpuMap;
    const u32 stride = AlignedLodBufferSize(b, g, false);
    std::memcpy(pMap + static_cast<u64>(stride) * slot + g.lodMemberOffset, &nibbles, 4);

    const u8 b4a = b.unk4a;
    const u16 h48 = b.unk48;
    const u32 stride2 = AlignedLodBufferSize(b, g, true);
    if (b.pPool != nullptr) {
        const u32 size = b.elementSize;
        const u64 data = b.poolOffset;
        if ((b.pPool->GetFlags() >> kMemoryPoolCpuCachedBit) & 1u) {
            const u32 e = static_cast<u32>(b4a >> 4) * h48 + slot;
            const u64 p = data + static_cast<u64>(stride2) * e;
            const u64 a = p & ~0x3full;
            b.pPool->FlushMappedRange(a, ((size + p + 0x3fu) & ~0x3full) - a);
        }
    }
    u64 w = inst.unk78;
    if (lo == 1u) {
        w = (w & ~InstanceStateBit::kSlot0) | InstanceStateBit::kSlot1 | InstanceStateBit::kNotSlot2;
    } else if (lo == 0u) {
        w = (w & ~InstanceStateBit::kSlot1) | InstanceStateBit::kSlot0 | InstanceStateBit::kNotSlot2;
    } else {
        w = w | InstanceStateBit::kSlot0 | InstanceStateBit::kSlot1;
        if (lo == 2u) w &= ~InstanceStateBit::kNotSlot2;
        else w |= InstanceStateBit::kNotSlot2;
    }
    inst.unk78 = w;
    inst.flags = static_cast<u16>(inst.flags & ~ModelInstanceFlag::kLodChanged);
}

void CommitCullArena(const ModelVisibleList& list, s32 arena, const ArenaGlobals& g) {
    if (list.pEntries == nullptr || g.pSlots == nullptr) return;
    CullArenaSlot& s = g.pSlots[static_cast<s64>(arena)];
    s.cursor += static_cast<u64>(static_cast<s64>(list.count) * 0x28);
    s.cursor = (s.cursor + 0x3fu) & ~0x3full;
    const u64 t = g.GetTlsValue(g.coreTlsSlot);
    const s32 core = t != 0 ? static_cast<s32>(static_cast<u32>(t) - 1u) : g.GetCurrentCoreNumber();
    CullArenaSlot* const pC = &g.pSlots[static_cast<s64>(core)];
    const u32 v = pC[1].unk00 + (pC[0].unk08 - static_cast<u32>(pC[0].cursor));
    if (v < pC[1].unk04) pC[1].unk04 = v;
}

void StoreModelInstanceLodNibble(ModelInstance& inst, u8 lod, u32 view, u32 parity) {
    const u32 shift = ((view & 7u) << 2);
    const u32 oldVal = inst.lodNibbles;
    const u32 mask = ~(0xfu << shift);
    const u32 nextVal = (oldVal & mask) | (static_cast<u32>(lod & 0xfu) << shift);
    if (nextVal != oldVal) {
        inst.lodNibbles = nextVal;
        inst.flags = static_cast<u16>(inst.flags | ModelInstanceFlag::kLodChanged);
    }
    (void)parity;
}

void AddModelVisibleListEntry(ModelVisibleList& list, const ModelInstance& inst, s32 view, u32 mask, u8 lod) {
    if (list.pEntries != nullptr) {
        ModelVisibleEntry& e = list.pEntries[static_cast<s64>(list.count)];
        e.visibilityMask = mask;
        e.lod = lod;
        e.unk20 = inst.unk80;
        e.pUniformObject = inst.pUniformObject;
        const u32 h88 = inst.unk88;
        e.slot = static_cast<u16>(((h88 >> 2) & 3u) * static_cast<u32>(inst.unk84) + (h88 & 3u));
        e.pConditionalBlock = (inst.flags & ModelInstanceFlag::kEntryFrom90) ? inst.pConditionalBlock : nullptr;
        e.pQueryBlock = reinterpret_cast<QueryReportBlock*>(
            static_cast<std::uintptr_t>(inst.pViewRecords[static_cast<s64>(view)].queryBlock));
        e.querySlotCount = inst.pViewRecords[static_cast<s64>(view)].querySlotCount;
    }
    list.count = static_cast<s32>(static_cast<s64>(list.count) + 1);
}

namespace {
template <typename ModelT>
void RotateQueryRecordImpl(const ModelT* pModel, InstanceViewRecord& q, u32 view, s32 count,
                           bool pair, const QueryGlobals& g) {
    const u32 frame = g.frame;
    q.resultSum = 0;
    q.resultRatio = 0.0f;
    q.readbackFrame = 0;
    const QueryBlock* pB = q.pPreviousBlock;
    if (pB != nullptr && pB->issueFrame + kQueryReadbackLatency == frame) {
        u64 sum = 0;
        if (pModel && pModel->GetQueryCount() >= 1) {
            const u32 bit = 1u << (view & 31);
            s32 j = 0;
            do {
                QueryObject* pO = pModel->GetQueryObject(j);
                const s32 i7 = static_cast<s32>(static_cast<u32>(pModel->GetQueryCount()) * view);
                const s32 prev = static_cast<s32>(q.previousSlotCount);
                pB = q.pPreviousBlock;
                const s32 u1 = static_cast<s32>(static_cast<u32>(j) + static_cast<u32>(i7));
                const s32 u2 = static_cast<s32>(static_cast<u32>(u1) + static_cast<u32>(prev));
                u32 cnt = pB->slotsPerRow;
                if (u1 >= 0 && static_cast<u32>(u1) < cnt) {
                    u32 i = static_cast<u32>(j) + (static_cast<u32>(pB->row) * cnt + static_cast<u32>(i7));
                    if (!(i < pB->flagCount)) i = 0;
                    if (pB->pSlotFlags[i] & kQuerySlotIssued) {
                        u64 res = 0;
                        ReadQueryResult(*pB, res, 0, u2);
                        if (pO) pO->passedViews = MergePassedBit(pO->passedViews, res, bit);
                        pB = q.pPreviousBlock;
                        cnt = pB->slotsPerRow;
                    }
                }
                if (u2 >= 0 && static_cast<u32>(u2) < cnt) {
                    u32 i = (static_cast<u32>(j) + static_cast<u32>(i7)) +
                            (cnt * static_cast<u32>(pB->row) + static_cast<u32>(prev));
                    if (!(i < pB->flagCount)) i = 0;
                    if (pB->pSlotFlags[i] & kQuerySlotIssued) {
                        u64 res = 0;
                        ReadQueryResult(*pB, res, 0, u2);
                        sum = res + sum;
                        if (pO) pO->passedViewsSecond = MergePassedBit(pO->passedViewsSecond, res, bit);
                    }
                }
                j = j + 1;
            } while (j < pModel->GetQueryCount());
        }
        pB = q.pPreviousBlock;
        const u32 n = pB->slotTotal;
        if (n != 0) {
            const f32 f = static_cast<f32>(sum) / static_cast<f32>(n);
            q.readbackFrame = frame;
            q.resultSum += sum;
            q.resultRatio = f;
        }
    }
    const u64 oldBlock = q.queryBlock;
    const u32 oldCount = q.querySlotCount;
    q.queryBlock = 0;
    q.pPreviousBlock = reinterpret_cast<const QueryBlock*>(static_cast<std::uintptr_t>(oldBlock));
    q.previousSlotCount = oldCount;
    s32 slots = 0;
    if (!pair) {
        q.querySlotCount = 0;
        const s32 qn = pModel ? pModel->GetQueryCount() : 0;
        slots = static_cast<s32>(static_cast<u32>(qn) * static_cast<u32>(count));
    } else {
        q.querySlotCount = 0xffffffffu;
        const s32 n = pModel ? pModel->GetQueryCount() : 0;
        q.querySlotCount = static_cast<u32>(n) * static_cast<u32>(count);
        const s32 n2 = pModel ? pModel->GetQueryCount() : 0;
        slots = static_cast<s32>((static_cast<u32>(n2) + static_cast<u32>(n)) * static_cast<u32>(count));
    }
    q.queryBlock = (slots >= 1 && g.pPool && g.pAlloc)
                       ? reinterpret_cast<u64>(&AllocQueryBlock(*g.pPool, slots, *g.pAlloc))
                       : 0;
}
}  // namespace

void RotateQueryRecord(const ViewsModel* pModel, InstanceViewRecord& q, u32 view, s32 count,
                       bool pair, const QueryGlobals& g) {
    RotateQueryRecordImpl(pModel, q, view, count, pair, g);
}

void RotateQueryRecord(const ModelInstanceCullModel* pModel, InstanceViewRecord& q, u32 view,
                       s32 count, bool pair, const QueryGlobals& g) {
    RotateQueryRecordImpl(pModel, q, view, count, pair, g);
}

s32 AddModelCubeRecord(ModelCubeFaceSet& set, const ModelCubeShape& shape, u32 mask, u32 lod,
                       const ModelCubeGlobals& g) {
    const s32 idx = *set.pRecordCounter;
    *set.pRecordCounter = idx + 1;
    if (idx >= set.pRecordBuffer->capacity) return -1;

    ModelCubeShadowRecord& rec = set.pRecordBuffer->pRecords[idx];
    rec.pShape = &shape;
    rec.faceMask = mask;

    u32 mid = 0;
    if (shape.pVtable && shape.pVtable->keyFn != g.defaultShapeKey) {
        mid = shape.GetKey();
    } else {
        mid = static_cast<u32>(shape.keyMiddle);
    }

    const u64 sortKey = (static_cast<u64>(shape.sortGroup) << 48) | (static_cast<u64>(mid) << 16) |
                        (static_cast<u64>(shape.sortSubKey) << 8) | static_cast<u64>(lod & 0xffu);
    rec.key = sortKey;

    const u32 sel = (shape.drawFlags >> 1) & 1u;
    rec.lodMaterial = static_cast<u16>((lod << 6) | (sel << 4));

    ModelCubeKeyList* pList = set.pKeyLists[sel];
    if (pList != nullptr) {
        const s32 k = pList->count;
        pList->count = k + 1;
        pList->ppEntries[k] = &rec;
    }
    return static_cast<s32>(sel);
}

u32 RunModelCubeCull(ModelCubeModel& model, ModelCubeFaceSet& set, bool box, const ModelCubeGlobals& g) {
    if (set.faceCount == 0) return 0u;
    u32 mask = 0;
    if (!box) {
        mask = ~(0xffffffffu << (static_cast<u32>(set.faceCount) & 31));
    } else if (model.pInstanceSet == nullptr) {
        const u32 gate = model.pQueryObject ? model.pQueryObject->Gate() : 0u;
        if (set.faceCount < 1) return 0u;
        const u32 adjust = gate & ((model.queryFlags >> ModelQueryFlag::kMoveSphereBit) & 1u);
        mask = 0;
        s64 k = 0;
        do {
            const f32* pSp = model.pSphere;
            f32 copy[4] = {};
            if (adjust != 0) {
                std::memcpy(copy, pSp, 16);
                ModelCubeQuery q{};
                q.kind = ModelQueryKind::kSphere;
                q.pModel = &model;
                q.faceIndex = static_cast<u32>(k);
                q.pCamera = set.ppFaceCameras[k];
                q.pSphere = copy;
                if (model.pQueryObject) model.pQueryObject->AdjustCube(q);
                pSp = copy;
            }
            if (TestCubeFaceSphere(*set.ppFaceCameras[k], pSp)) mask |= 1u << (static_cast<u32>(k) & 31);
            ++k;
        } while (k < static_cast<s64>(set.faceCount));
        if (mask == 0) return 0u;
    } else {
        const CubeInstanceSetBounds& X = *model.pInstanceSet;
        const u32 gate = model.pQueryObject ? model.pQueryObject->Gate() : 0u;
        const s32 n = set.faceCount;
        if (n < 1) {
            mask = 0;
        } else if (!((gate & ((model.queryFlags >> ModelQueryFlag::kMoveBoxBit) & 1u)) & 1u)) {
            mask = 0;
            const f32 mn[3] = {X.bounds.min.x, X.bounds.min.y, X.bounds.min.z};
            const f32 mx[3] = {X.bounds.max.x, X.bounds.max.y, X.bounds.max.z};
            for (u64 k = 0; k != static_cast<u64>(static_cast<u32>(n)); ++k) {
                if (TestCameraAabb(set.ppFaceCameras[k]->worldBounds, mn, mx)) {
                    mask |= 1u << (static_cast<u32>(k) & 31);
                }
            }
        } else {
            f32 mn[3] = {X.bounds.min.x, X.bounds.min.y, X.bounds.min.z};
            f32 mx[3] = {X.bounds.max.x, X.bounds.max.y, X.bounds.max.z};
            ModelCubeQuery q{};
            q.kind = ModelQueryKind::kBox;
            q.pModel = &model;
            q.faceIndex = 0;
            q.pCamera = set.ppFaceCameras[0];
            q.pBoxMin = mn;
            q.pBoxMax = mx;
            if (model.pQueryObject) model.pQueryObject->AdjustCube(q);
            mask = TestCameraAabb(set.ppFaceCameras[0]->worldBounds, mn, mx) ? 1u : 0u;
            for (s64 k = 1; k < static_cast<s64>(set.faceCount); ++k) {
                q.faceIndex = static_cast<u32>(k);
                q.pCamera = set.ppFaceCameras[k];
                if (model.pQueryObject) model.pQueryObject->AdjustCube(q);
                if (TestCameraAabb(set.ppFaceCameras[k]->worldBounds, mn, mx)) {
                    mask |= 1u << (static_cast<u32>(k) & 31);
                }
            }
        }
        if (mask == 0) return 0u;
    }

    const s32 lmax = static_cast<s32>(static_cast<u32>(model.lodCount) - 1u);
    const s32 lod = set.lodLimit < lmax ? set.lodLimit : lmax;
    const u32 count = model.shapeCount;
    for (u32 i = 0; i < count; ++i) {
        const ModelCubeShape* pSh = model.GetShapeAt(model.pShapeIndices[i]);
        if (pSh == nullptr) continue;
        if (!(model.pParams->pMaterials[static_cast<u64>(pSh->materialIndex) * 0x20u] & 1u)) continue;
        const s32 sel = AddModelCubeRecord(set, *pSh, mask, static_cast<u32>(lod), g);
        if (sel == -1) continue;
        model.pParams->cubeLists |= 1u << (static_cast<u32>(sel) & 31);
    }
    return 1u;
}

u32 TestModelCascadeBox(const ModelCascadeContext& ctx, f32 sizeMetric, u32 view, const f32 box[6], u32 mask,
                        u32 arena) {
    const u32 idx = view < ctx.setCount ? view : 0u;
    const ModelCascadeSet& set = ctx.pSets[idx];
    u32 active = mask;
    if (ctx.pSkipLimits != nullptr) {
        for (s32 c = 0; c < set.cascadeCount; ++c) {
            if (ctx.pSkipLimits[c] >= sizeMetric) {
                active &= ~(1u << ((static_cast<u32>(c) + ModelViewMask::kCascade0Bit) & 31));
            }
        }
    }
    if ((active & ModelViewMask::kCascades) == 0) return active;

    u64 fn = set.boxFn;
    if (set.boxAdjust & 1) {
        fn = set.GetVtableSlot(fn);
    }
    u32 bits = 0;
    if (fn == ctx.defaultBoxFn || fn == 0) {
        bits = DefaultCascadeBoxBits(set, box, active);
    } else {
        bits = set.CallCascadeTest(fn, box, view, arena);
    }
    return (active & ~ModelViewMask::kCascades) | (bits & active & ModelViewMask::kCascades);
}

u32 TestModelCascadeSphere(const ModelCascadeContext& ctx, u32 view, u32 activeMask, const f32 sphere[4], u32 arena) {
    const u32 idx = view < ctx.setCount ? view : 0u;
    const ModelCascadeSet& set = ctx.pSets[idx];
    u64 fn = set.sphereFn;
    if (set.sphereAdjust & 1) {
        fn = set.GetVtableSlot(fn);
    }
    u32 bits = 0;
    if (fn == ctx.defaultSphereFn || fn == 0) {
        bits = DefaultCascadeSphereBits(set, sphere, activeMask);
    } else {
        bits = set.CallCascadeTest(fn, sphere, view, arena);
    }
    return bits;
}

void TestModelSphereViewRecord(f32 viewZ, ModelViewRecord& rec, const f32 sphere[4], u32 cullFlags) {
    const ModelView* pV = rec.pView;
    const ViewCamera& c = *pV->ppCameras[rec.pModelParams->cameraIndex];
    const GridOccluder* pO = ((cullFlags >> ModelCullFlags::kOccluderBit) & 1u) ? pV->pOccluder : nullptr;

    const f32 x = sphere[0], y = sphere[1], z = sphere[2], r = sphere[3];
    bool culled = false;
    if (pO != nullptr) {
        const f32 d = r - viewZ;
        if (c.nearDistance > d || std::isnan(c.nearDistance) || std::isnan(d)) {
            culled = true;
        } else {
            const f32 vx = std::fma(c.viewRows[0][2], z, std::fma(c.viewRows[0][0], x, c.viewRows[0][1] * y)) +
                           c.viewRows[0][3];
            const f32 vy = c.viewRows[1][3] +
                           std::fma(c.viewRows[1][2], z, std::fma(c.viewRows[1][0], x, y * c.viewRows[1][1]));
            f32 m[4];
            for (s32 i = 0; i < 4; ++i) {
                m[i] = std::fma(c.sidePlanes[i][2], viewZ,
                                std::fma(c.sidePlanes[i][1], vy, c.sidePlanes[i][0] * vx)) -
                       c.sidePlanes[i][3];
            }
            if (!(Max4PropagateNaN(m) < r)) {
                culled = true;
            } else {
                const f32 nearest = -viewZ - r;
                if (nearest < pO->minDepth) {
                    culled = false;
                } else {
                    const sead::Sphere3f vc{{vx, vy, viewZ}, r};
                    const u32 t = TestOccluderSphere(*pO, vc, nearest);
                    if (!(t & OccluderResult::kNotProvenVisible)) {
                        culled = false;
                    } else if (t & OccluderResult::kCellBitsMask) {
                        rec.occluderBits |= (t & OccluderResult::kCellBitsMask);
                        culled = false;
                    } else {
                        culled = true;
                    }
                }
            }
        }
    } else {
        if (c.nearDistance - r > -viewZ) {
            culled = true;
        } else {
            const f32 vx = c.viewRows[0][3] +
                           std::fma(c.viewRows[0][2], z, std::fma(c.viewRows[0][1], y, c.viewRows[0][0] * x));
            const f32 vy = c.viewRows[1][3] +
                           std::fma(c.viewRows[1][2], z, std::fma(c.viewRows[1][1], y, c.viewRows[1][0] * x));
            f32 m[4];
            for (s32 i = 0; i < 4; ++i) {
                m[i] = std::fma(c.sidePlanes[i][2], viewZ,
                                std::fma(c.sidePlanes[i][1], vy, c.sidePlanes[i][0] * vx)) -
                       c.sidePlanes[i][3];
            }
            culled = !(Max4PropagateNaN(m) < r);
        }
    }

    if (culled) {
        rec.mask &= ~RecordViewBits(rec.pModelParams->cameraIndex);
    }
    if ((rec.fullMask >> ModelViewMask::kSecondCameraBit) & 1u) {
        const ViewCamera& c2 = *pV->GetSecondCamera();
        const f32 z2 = std::fma(c2.viewRows[2][2], z, std::fma(c2.viewRows[2][0], x, c2.viewRows[2][1] * y)) +
                       c2.viewRows[2][3];
        bool culled2 = false;
        if (c2.nearDistance - r > -z2) {
            culled2 = true;
        } else {
            const f32 vx = c2.viewRows[0][3] +
                           std::fma(c2.viewRows[0][2], z, std::fma(c2.viewRows[0][1], y, c2.viewRows[0][0] * x));
            const f32 vy = c2.viewRows[1][3] +
                           std::fma(c2.viewRows[1][2], z, std::fma(c2.viewRows[1][1], y, c2.viewRows[1][0] * x));
            f32 m[4];
            for (s32 i = 0; i < 4; ++i) {
                m[i] = std::fma(c2.sidePlanes[i][2], z2,
                                std::fma(c2.sidePlanes[i][1], vy, c2.sidePlanes[i][0] * vx)) -
                       c2.sidePlanes[i][3];
            }
            culled2 = !(Max4PropagateNaN(m) < r);
        }
        if (culled2) rec.mask &= ~ModelViewMask::kSecondCamera;
    }
}

void CalcModelCascadeMaskSphere(f32 sizeMetric, ModelViewRecord& rec, const ModelCascadeContext& ctx,
                                const f32 sphere[4], u32 arena) {
    if (!((rec.flags >> ModelRecordFlag::kCascadeTestBit) & 1u)) return;
    const u32 view = rec.pView->viewIndex;
    const u32 idx = view < ctx.setCount ? view : 0u;
    const ModelCascadeSet& set = ctx.pSets[idx];
    u32 active = rec.mask;
    if (ctx.pSkipLimits != nullptr) {
        for (s32 c = 0; c < set.cascadeCount; ++c) {
            if (ctx.pSkipLimits[c] >= sizeMetric) {
                active &= ~(1u << ((static_cast<u32>(c) + ModelViewMask::kCascade0Bit) & 31));
            }
        }
    }
    if ((active & ModelViewMask::kCascades) == 0) {
        rec.mask = active;
        return;
    }
    const u32 bits = TestModelCascadeSphere(ctx, view, active, sphere, arena);
    rec.mask = (active & ~ModelViewMask::kCascades) | (bits & active & ModelViewMask::kCascades);
}

void CalcModelCascadeMaskBox(f32 sizeMetric, ModelViewRecord& rec, const ModelCascadeContext& ctx, const f32 box[6],
                             u32 arena) {
    if (!((rec.flags >> ModelRecordFlag::kCascadeTestBit) & 1u)) return;
    rec.mask = TestModelCascadeBox(ctx, sizeMetric, rec.pView->viewIndex, box, rec.mask, arena);
}

void CalcModelCascadeMaskInstance(f32 sizeMetric, ModelViewRecord& rec, const ModelCascadeContext& ctx,
                                  const f32 sphere[4]) {
    CalcModelCascadeMaskSphere(sizeMetric, rec, ctx, sphere, 0u);
}

u32 CallModelInstancesView(u32 entry, const ModelInstanceCullArgs& args, const LodGlobals& lg,
                           const ModelInstanceCullGlobals& cg, const QueryGlobals& qg) {
    return kInstanceViewTable[entry & 127u](args, lg, cg, qg) ? 1u : 0u;
}

u32 CallModelViews(u32 index, ViewsModel& model, const ModelView* pViews, s32 count, ModelViewRecord* pRecs,
                   CullCalc* pCalc, u32 mask, u64 flags, s32 arena, const ViewsGlobals& g) {
    return kModelViewsTable[index & 63u](model, pViews, count, pRecs, pCalc, mask, flags, arena, g);
}

}  // namespace gsys
