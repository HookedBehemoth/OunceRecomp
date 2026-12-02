#include "gsys/gsys_ModelViews.h"

#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <utility>

namespace gsys {

namespace {

/// The plane's distance to the box corner furthest along its normal (> 0: the box is outside).
inline f32 PlaneCorner(const nn::util::Float4& p, const f32 mn[3], const f32 mx[3]) {
    const f32 x = p.x < 0.0f ? mx[0] : mn[0];
    const f32 y = p.y < 0.0f ? mx[1] : mn[1];
    const f32 z = p.z < 0.0f ? mx[2] : mn[2];
    return p.x * x + p.y * y + p.z * z + p.w;
}

/// The sphere centre's view-space coordinate on the camera's view matrix row.
inline f32 ViewRow(const ViewCamera& c, s32 row, const f32 s[3]) {
    return c.view.m[row][0] * s[0] + c.view.m[row][1] * s[1] + c.view.m[row][2] * s[2] + c.view.m[row][3];
}

/// Whether a view-space sphere centre (x, y, z) lies within the radius of all four side planes of the camera.
inline bool InsideSidePlanes(const ViewCamera& c, f32 x, f32 y, f32 z, f32 radius) {
    for (s32 i = 0; i < 4; ++i) {
        const f32 d = c.sidePlanes[i].x * x + c.sidePlanes[i].y * y + c.sidePlanes[i].z * z - c.sidePlanes[i].w;
        if (!(d < radius)) return false;
    }
    return true;
}

/// The view test of a world sphere whose view depth is viewZ: the near plane, the side planes and, with an occluder,
/// the occluder grid. Returns true when the sphere is culled; the occluder's cell bits go to occluderBits.
bool IsSphereCulled(const ViewCamera& c, const GridOccluder* pOccluder, const f32 sphere[4], f32 viewZ,
                    u32& occluderBits) {
    const f32 radius = sphere[3];
    if (pOccluder == nullptr) {
        if (c.nearZ - radius > -viewZ) return true;
        return !InsideSidePlanes(c, ViewRow(c, 0, sphere), ViewRow(c, 1, sphere), viewZ, radius);
    }
    if (!(c.nearZ <= radius - viewZ)) return true;
    const f32 x = ViewRow(c, 0, sphere);
    const f32 y = ViewRow(c, 1, sphere);
    if (!InsideSidePlanes(c, x, y, viewZ, radius)) return true;
    const f32 nearest = -viewZ - radius;
    if (nearest < pOccluder->minDepth) return false;
    const sead::Sphere3f viewSphere{{x, y, viewZ}, radius};
    const u32 t = TestOccluderSphere(*pOccluder, viewSphere, nearest);
    if (!(t & OccluderResult::kNotProvenVisible)) return false;
    if (t & OccluderResult::kCellBitsMask) {
        occluderBits |= t & OccluderResult::kCellBitsMask;
        return false;
    }
    return true;
}

/// The test of the view's second camera: the near plane and the side planes, by the camera's 4x4 view matrix.
bool IsSphereInSecondCamera(const ViewCamera& c, const f32 s[4]) {
    f32 p[3];
    for (s32 i = 0; i < 3; ++i) {
        p[i] = c.view44.m[0][i] * s[0] + c.view44.m[1][i] * s[1] + c.view44.m[2][i] * s[2] + c.view44.m[3][i];
    }
    if (c.nearZ - s[3] > -p[2]) return false;
    return InsideSidePlanes(c, p[0], p[1], p[2], s[3]);
}

inline u32 RecordViewBits(u8 cameraIndex) {
    return cameraIndex == 0 ? ModelViewMask::kCamera0Views : (1u << (cameraIndex & 31));
}

inline const ViewCamera& CameraOf(const ModelViewRecord& r) {
    return *r.pView->ppCameras[r.pModelParams->cameraIndex];
}

/// The buffer's element size aligned up to its alignment.
u32 AlignedLodBufferSize(const LodBuffer& b) {
    return (b.elementSize + b.GetAlignment() - 1u) & (0u - static_cast<u32>(b.GetAlignment()));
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
        const ShadowCascadePlanes& cp = set.pCascadePlanes[idx];
        bool outside = false;
        for (s32 p = 0; p < cp.planeCount; ++p) {
            const f32* pl = cp.planes[p];
            const f32 sx = pl[0] < 0.0f ? box[3] : box[0];
            const f32 sy = pl[1] < 0.0f ? box[4] : box[1];
            const f32 sz = pl[2] < 0.0f ? box[5] : box[2];
            const f32 d = pl[0] * sx + pl[1] * sy + pl[2] * sz + pl[3];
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
        const ShadowCascadePlanes& cp = set.pCascadePlanes[idx];
        bool outside = false;
        for (s32 p = 0; p < cp.planeCount; ++p) {
            const f32* pl = cp.planes[p];
            const f32 d = pl[0] * sx + pl[1] * sy + pl[2] * sz + pl[3];
            if (d > r) {
                outside = true;
                break;
            }
        }
        if (!outside) kept |= bit;
    }
    return kept;
}

/// The sphere is inside the cascade's planes: no plane has it farther out than its radius.
bool IsSphereInsideCascade(const ShadowCascadePlanes& cascade, const f32 sphere[4]) {
    for (s32 p = 0; p < cascade.planeCount; ++p) {
        const f32* plane = cascade.planes[p < MaxCascadePlanes ? p : 0];
        const f32 d = plane[0] * sphere[0] + plane[1] * sphere[1] + plane[2] * sphere[2] - plane[3];
        if (sphere[3] < d) return false;
    }
    return true;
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
        rec.pQueryBlock = (slots >= 1 && qg.pPool && qg.pAlloc) ? &AllocQueryBlock(*qg.pPool, slots, *qg.pAlloc) : nullptr;
    } else {
        rec.querySlotCount = 0;
        rec.pQueryBlock = nullptr;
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
    const LodTable* pT = &model.pLodBlocks[view].lodTable;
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

            const f32 z = ViewRow(*pC, 2, pSp);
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
                if (IsSphereCulled(*pC, pO, pSp, rec.viewDepth, P.occluderBits)) {
                    ctx.mask &= ~RecordViewBits(ctx.pModelParams->cameraIndex);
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
        T.record.pQueryBlock = (slots >= 1 && g.query.pPool && g.query.pAlloc)
                                   ? &AllocQueryBlock(*g.query.pPool, slots, *g.query.pAlloc)
                                   : nullptr;
    } else {
        T.record.querySlotCount = 0;
        T.record.pQueryBlock = nullptr;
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
                    if (!TestCameraAabb5(CameraOf(R), pLo, pHi)) {
                        R.mask &= ~RecordViewBits(cameraIndex);
                    }
                    if ((R.fullMask >> ModelViewMask::kSecondCameraBit) & 1u) {
                        if (!(TestCameraAabb5(*R.pView->GetSecondCamera(), pLo, pHi) & 1u)) {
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
            const f32 z = ViewRow(c, 2, pSph);
            T.record.viewDepth = z;
            f32 ps = 0.0f;
            if (z < 0.0f) ps = -(c.invTanHalfFovy * pSph[3]) / z;
            else ps = 3.40282347e+38f;
            T.record.screenSize = ps;
            R.screenSize = ps;
            R.maxDepth = z + pSph[3];
            if constexpr (B4) TestModelSphereView(T.record.viewDepth, R, pSph, F);
            if constexpr (B3 && !B5) {
                CalcModelCascadeMaskSphere(R.screenSize, R, pCalc->cascades, pSph, static_cast<u32>(arena));
            }
            T.record.visibilityMask = R.mask;
            const bool doLod =
                T.record.visibilityMask != 0 || ((model.pParams->flags >> ModelCullFlag::kKeepEmptyBit) & 1u);
            bool tailAndCull = !doLod;
            if (doLod) {
                LodQuery P{};
                P.pLodTable = &T.lodTable;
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
        const f32 t = (C2.nearZ - R.maxDepth) * C2.invDepthRange;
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


// ---- Instance LOD selection (helpers) ----------------------------------------

constexpr f32 kDeviationEpsilon = 1e-7f;
constexpr f32 kDistanceRampScale = 0.02f;

/// The LOD of a ramp position; saturates like the conversion of the engine (NaN gives 0).
s32 RampToLod(f32 x) {
    if (std::isnan(x)) return 0;
    if (x >= 2147483648.0f) return 0x7fffffff;
    if (x <= -2147483648.0f) return static_cast<s32>(0x80000000u);
    return static_cast<s32>(x);
}

bool IsResourceReady(u8 flags, const ResourceLoadState* pState, const LodGlobals& g) {
    if (pState != nullptr) {
        const bool loaderThread = g.loaderTlsLow <= g.currentTls && g.currentTls <= g.loaderTlsHigh;
        if (pState->stage >= ResourceStage::FirstBusy && pState->stage != ResourceStage::Settled) return false;
        if (!loaderThread && pState->stage != ResourceStage::One) {
            if (pState->unk04 & ResourceStateBit::AltStage) {
                if (pState->unk163 >= ResourceStage::FirstBusy && pState->unk163 != ResourceStage::Settled) return false;
            } else if (pState->state == ResourceState::Busy) {
                return false;
            }
        }
    }
    if (!(flags & ResourceFlag::HasState) || pState == nullptr) return false;
    if (pState->state == ResourceState::Complete) return true;
    if (pState->state != ResourceState::HasData || pState->unk30 == 0) return false;
    if (!(pState->unk0e & ResourceStateBit::CheckPending)) return true;
    return (pState->unk04 & ResourceStateBit::Pending) == 0;
}

/// The LOD parameters of the query's subject: the model unit's, or those of the instance's loaded resource.
const ModelLodParams* GetSubjectLodParams(const LodQuery& query, const LodGlobals& g) {
    const ModelUnit* pUnit = nullptr;
    if (query.subjectIsInstance == 0) {
        pUnit = static_cast<const ModelUnit*>(query.pSubject);
    } else {
        const ModelInstance* pInstance = static_cast<const ModelInstance*>(query.pSubject);
        const ResourceSlot* pSlot = pInstance->pResource->pSlot;
        if (pSlot == nullptr) return nullptr;
        if (pSlot->pOwner == nullptr || *pSlot->pOwner->pLoaded == 0) return nullptr;
        const ResourceHandle* pHandle = pSlot->pHandle;
        if (pHandle == nullptr) return nullptr;
        bool ready = (pHandle->flags & ResourceFlag::Tested) && !(pHandle->unk20 != 0 && pHandle->unk18 == 1) &&
                     IsResourceReady(pHandle->flags, pHandle->pState, g);
        for (s32 i = 0; i < pHandle->dependencyCount; ++i) {
            const ResourceDependency& dep = pHandle->pDependencies[i];
            if (!(dep.flags & ResourceFlag::Tested)) continue;
            const bool ok = !(dep.unk18 != 0 && dep.unk10 == 1) && IsResourceReady(dep.flags, dep.pState, g);
            ready = ready && ok;
        }
        if (!ready || !(pSlot->status & ResourceSlotReady)) return nullptr;
        pUnit = pHandle->pUnit;
    }
    if (pUnit == nullptr || pUnit->pParams == nullptr) return nullptr;
    return pUnit->pParams->pLod;
}

/// The scene's LOD rule: the gates, then the screen-size rule or the distance rule.
s32 EvalSceneLodRule(InstanceViewRecord& rec, const LodQuery& query, const LodGlobals& g) {
    s32 lod = query.minLod;
    const SceneLodSettings& scene = *query.pOwner;
    if (!scene.useDefaultOwnerRule) return lod;

    const s32 last = query.lodCount - 1;
    if (last == 0) return lod;
    if (scene.lodFlags & SceneLodFlag::KeepStartLod) return lod;
    const u32 mask = rec.visibilityMask;
    if ((mask & (LodViewMask::View | LodViewMask::Cascade0)) == 0) return last;
    if ((query.occluderBits & LodOccluderTestBits) != 0 && !(mask & LodViewMask::Cascade0)) return last;

    const ModelLodParams* pParams = GetSubjectLodParams(query, g);
    if (pParams == nullptr) return lod;
    const ModelLodParams& params = *pParams;

    bool forceLast = false;
    switch (params.kind) {
        case ModelLodKind::Kind0: forceLast = (scene.forcedMaxKinds & SceneLodFlag::ForceKind0) != 0; break;
        case ModelLodKind::Kind1: forceLast = (scene.forcedMaxKinds & SceneLodFlag::ForceKind1) != 0; break;
        case ModelLodKind::Kind2: forceLast = (scene.forcedMaxKinds & SceneLodFlag::ForceKind2) != 0; break;
        case ModelLodKind::Kind3: forceLast = (scene.forcedMaxKinds & SceneLodFlag::ForceKind3) != 0; break;
        default: break;
    }
    if (forceLast) return query.lodCount;

    if (params.raiseStart == 1 && params.raisedStartLod > lod) lod = params.raisedStartLod;
    const s32 forced = static_cast<s8>(params.forcedLod);
    if (forced != NoForcedLod) return forced < last ? forced : last;

    // the screen-size rule: the first LOD whose allowed deviation still projects below the screen size
    const s32 kind = static_cast<s8>(params.kind);
    if (kind != ModelLodKind::Kind3 && (scene.renderFlags & SceneLodFlag::ScreenSizeRule) != 0 &&
        !(params.maxDeviation[0] < 0.0f || std::isnan(params.maxDeviation[0]))) {
        const f32 screenSize = rec.screenSize;
        if (screenSize > 1.0f) return lod;
        const f32 kindFactor =
            static_cast<u32>(kind) < ModelLodKind::Count ? scene.kindSizeFactor[kind] : scene.kindSizeFactor[0];
        const f32 height = (params.flags & ModelLodFlag::Handheld1080) ? 1080.0f : scene.screenHeight;
        if (lod >= last) return last;
        const f32 size = (height * screenSize) / (kindFactor * scene.screenScale);
        const f32 diameter = query.pSphere[3] + query.pSphere[3];
        for (; lod != last; ++lod) {
            const u32 k = static_cast<u32>(lod);
            const f32 deviation = params.maxDeviation[k < MaxDeviationLods ? k : 0];
            if (deviation < 0.0f) return lod;
            if (!(deviation < kDeviationEpsilon) && diameter / deviation < size) return lod;
        }
        return last;
    }

    // the distance rule: a ramp from the table's start distance to the scene's limit
    if (scene.forcedMaxKinds & SceneLodFlag::ForceKind3) return query.lodCount;
    const f32 distance = query.pLodTable->distance;
    const f32 ramp = distance * kDistanceRampScale - 1.0f;
    const f32 start = params.startCoefficient * scene.startScale - 1.0f;
    const f32 weight = ramp < 0.0f ? 1.0f : 1.0f - (ramp > 1.0f ? 1.0f : ramp);
    const f32 depth = (weight * start + 1.0f) * distance + rec.viewDepth;

    const agl::utl::ParameterNode* pNode = scene.pParams->pModelLodParam;
    f32 limit = scene.distanceLimit;
    if ((params.flags & ModelLodFlag::FovyRule) && scene.fovy != 0.0f) {
        // (the engine reads the inherited static offset twice: once into the limit, once into the offset)
        const f32 offsetLimit =
            scene.distanceOffset + limit + *agl::utl::GetInheritedStaticOffset(pNode, g.paramType, g.paramCast);
        const f32 offset = *agl::utl::GetInheritedStaticOffset(pNode, g.paramType, g.paramCast) + scene.distanceOffset;
        const f32 fovyScale = *agl::utl::GetInheritedFovyScale(pNode, g.paramType, g.paramCast);
        limit = (fovyScale * offsetLimit) / scene.fovy - offset;
    }
    if (depth > limit) return lod;

    const s32 n = query.lodCount;
    const s32 cubeAdjust = (params.flags & ModelLodFlag::CubeMapLod) ? -1 : 0;
    const s32 rampLods = (n < 5 ? n : 5) + cubeAdjust;
    const f32 levelScale =
        params.maxLevelScale * *agl::utl::GetInheritedMaxLevelDistScale(pNode, g.paramType, g.paramCast);
    const f32 stepWidth = rampLods > 3 ? levelScale * 3.0f : levelScale;
    const f32 x = query.pLodTable->stepScale * (limit - depth);
    const s32 rampLod = stepWidth < x ? rampLods - 1
                                       : RampToLod(x * static_cast<f32>(rampLods - 2) / stepWidth + 1.0f);
    if (rampLod > lod) lod = rampLod;
    if (n < 6) return lod;

    // six LODs or more: the ramp's LODs 1..4 spread over the upper LODs
    const s32 count = n + cubeAdjust;
    switch (lod) {
        case 1: return count - 5;
        case 2: return count - 3;
        case 3: return count - 2;
        case 4: return count - 1;
        default: return lod;
    }
}

}  // namespace

// ---- Public functions -------------------------------------------------------

bool TestCameraAabb(const sead::Frustum& c, const f32 mn[3], const f32 mx[3]) {
    if (c.worldBox.max.x < mn[0] || c.worldBox.max.y < mn[1] || c.worldBox.max.z < mn[2]) return false;
    if (mx[0] < c.worldBox.min.x || mx[1] < c.worldBox.min.y || mx[2] < c.worldBox.min.z) return false;
    for (s32 i = 0; i < 6; ++i) {
        if (PlaneCorner(c.worldPlanes[i], mn, mx) > 0.0f) return false;
    }
    return true;
}

u32 TestCameraAabb5(const sead::Frustum& c, const f32 lo[3], const f32 hi[3]) {
    if (c.worldBox.max.x < lo[0] || c.worldBox.max.y < lo[1] || c.worldBox.max.z < lo[2]) return 0u;
    if (hi[0] < c.worldBox.min.x || hi[1] < c.worldBox.min.y || hi[2] < c.worldBox.min.z) return 0u;
    // plane 3 is not tested
    if (PlaneCorner(c.worldPlanes[0], lo, hi) > 0.0f || PlaneCorner(c.worldPlanes[1], lo, hi) > 0.0f ||
        PlaneCorner(c.worldPlanes[2], lo, hi) > 0.0f) {
        return 0u;
    }
    if (PlaneCorner(c.worldPlanes[4], lo, hi) > 0.0f || PlaneCorner(c.worldPlanes[5], lo, hi) > 0.0f) return 0u;
    return 1u;
}

bool TestCubeFaceSphere(const CubeFaceCamera& c, const f32 s[4]) {
    f32 p[3];
    for (s32 i = 0; i < 3; ++i) {
        p[i] = c.view44.m[0][i] * s[0] + c.view44.m[1][i] * s[1] + c.view44.m[2][i] * s[2] + c.view44.m[3][i];
    }
    const f32 r = s[3];
    const f32 depth = -p[2];
    if (c.nearZ - r > depth) return false;
    if (c.farZ < depth - r) return false;
    return InsideSidePlanes(c, p[0], p[1], p[2], r);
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
    const agl::detail::MemoryPool* pMemoryPool = pool.reportMemory.GetMemoryPool();
    u64 offset = static_cast<u64>(start) << 5;
    u32 serial = 0;
    if (pMemoryPool != nullptr) {
        serial = pMemoryPool->GetSerial();
        offset = pool.reportMemory.GetMemoryPoolOffset() + offset;
    }
    B.reportOffset = offset;
    B.poolWord = serial;
    B.pMemory = pMemoryPool;
    B.pReportMemory = &pool.reportMemory;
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
        FinalizeQueryBuffer(B);
        if (g.pLiveBuffers) *g.pLiveBuffers -= 1u;
    }
    InitializeQueryBuffer(B, g.device, B.pMemory, B.reportOffset, B.reportBytes);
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
    if (b.pMemory && IsCpuCached(*b.pMemory)) {
        const u64 lo = at & ~0x3full;
        InvalidateMappedRange(*b.pMemory, lo, ((at + 0x5fu) & ~0x3full) - lo);
    }
    const u8* pReports = nullptr;
    if (b.pReportMemory && b.pReportMemory->GetMemoryPool()) {
        pReports = static_cast<const u8*>(b.pReportMemory->GetMemoryPool()->GetCpuAddress());
    }
    std::memcpy(&res, pReports + at, 8);
    return res != 0;
}

void FlushInstanceLod(ModelInstance& inst, const LodBuffer& b, const LodFlushGlobals& g) {
    if (!(inst.flags & ModelInstanceFlag::kLodChanged)) return;
    const u32 copy = inst.unk88 & 3u;
    const u32 slot = ((inst.unk88 >> 2) & 3u) * inst.unk84 + copy;
    std::memcpy(b.pCpuMap + static_cast<u64>(AlignedLodBufferSize(b)) * slot + g.lodMemberOffset, &inst.lodNibbles, 4);

    const u32 stride = AlignedLodBufferSize(b);
    if (b.pPool != nullptr && IsCpuCached(*b.pPool)) {
        const u32 element = static_cast<u32>(b.unk4a >> 4) * b.unk48 + slot;
        const u64 start = b.poolOffset + static_cast<u64>(stride) * element;
        const u64 alignedStart = start & ~0x3full;
        FlushMappedRange(*b.pPool, alignedStart, ((start + b.elementSize + 0x3fu) & ~0x3full) - alignedStart);
    }

    // the copies of the instance's uniform block to update
    u64 state = inst.unk78;
    if (copy == 1u) {
        state = (state & ~InstanceStateBit::kSlot0) | InstanceStateBit::kSlot1 | InstanceStateBit::kNotSlot2;
    } else if (copy == 0u) {
        state = (state & ~InstanceStateBit::kSlot1) | InstanceStateBit::kSlot0 | InstanceStateBit::kNotSlot2;
    } else {
        state |= InstanceStateBit::kSlot0 | InstanceStateBit::kSlot1;
        if (copy == 2u) state &= ~InstanceStateBit::kNotSlot2;
        else state |= InstanceStateBit::kNotSlot2;
    }
    inst.unk78 = state;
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

void ChooseInstanceLod(InstanceViewRecord& rec, const LodQuery& query, const LodGlobals& globals) {
    rec.occluderBits = static_cast<u8>(query.occluderBits);
    if (!(rec.flags & LodViewRecordFlag::KeepLod)) {
        s32 lod = query.minLod;
        if (rec.pLodSource != &rec.lod) {
            // a forced LOD
            const s32 forced = *rec.pLodSource;
            lod = forced < query.lodCount - 1 ? forced : query.lodCount - 1;
        } else if (query.pOwner == nullptr) {
            if (globals.ownerlessDistanceRule == 1) {
                // a ramp over the view depth
                const f32 depth = rec.viewDepth + query.pLodTable->distance;
                if (depth < query.viewDepthLimit && query.lodCount >= 2) {
                    const f32 f = (query.viewDepthLimit - depth) * query.pLodTable->stepScale;
                    lod = f <= 1.0f ? RampToLod(f * static_cast<f32>(query.lodCount - 2) + 1.0f) : query.lodCount - 1;
                }
            } else {
                // the size table: the last LOD whose threshold the screen size is below
                for (s32 k = query.lodCount; k >= 1; --k) {
                    if (rec.screenSize < query.pLodTable->sizeThresholds[k - 1]) {
                        lod = k;
                        break;
                    }
                }
            }
        } else {
            lod = EvalSceneLodRule(rec, query, globals);
        }
        if (lod < query.minLod) lod = query.minLod;
        rec.lod = static_cast<u8>(lod);
    }
    // at or past the cascade cut, the instance casts into no cascade
    if (rec.lod >= query.pLodTable->cascadeCut) rec.visibilityMask &= ~LodViewMask::Cascades;
}

void StoreModelInstanceLodNibble(ModelInstance& inst, u8 lod, u32 view, u32 parity) {
    // 4 bits per view, the frame parity selects the upper half
    const u32 shift = (((parity & 1u) << 4) + (view << 2)) & 31u;
    const u32 mask = 0xfu << shift;
    const u32 value = static_cast<u32>(lod & 0xfu) << shift;
    if ((inst.lodNibbles & mask) != value) {
        inst.lodNibbles = (inst.lodNibbles & ~mask) | value;
        inst.flags = static_cast<u16>(inst.flags | ModelInstanceFlag::kLodChanged);
    }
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
        e.pQueryBlock = inst.pViewRecords[view].pQueryBlock;
        e.querySlotCount = inst.pViewRecords[view].querySlotCount;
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
    q.pPreviousBlock = q.pQueryBlock;
    q.previousSlotCount = q.querySlotCount;
    q.pQueryBlock = nullptr;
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
    q.pQueryBlock = (slots >= 1 && g.pPool && g.pAlloc) ? &AllocQueryBlock(*g.pPool, slots, *g.pAlloc) : nullptr;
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
    const s32 index = (*set.pRecordCounter)++;
    ModelCubeRecordBuffer& buffer = *set.pRecordBuffer;
    if (buffer.capacity <= index) return -1;

    ModelCubeShadowRecord& rec = buffer.pRecords[index];
    const s32 keyMiddle =
        shape.pVtable && shape.pVtable->keyFn != g.defaultShapeKey ? shape.GetKey() : shape.keyMiddle;
    rec.pShape = &shape;
    rec.faceMask = mask;
    rec.unk0c = 0;
    const u32 middle = static_cast<u32>(shape.sortSubKey) | (static_cast<u32>(keyMiddle) << 8);
    rec.key = (static_cast<u64>(shape.sortGroup) << 48) | (static_cast<u64>(middle) << 12);

    const u8 stateClass = shape.pModel->pParams->pMaterials[shape.materialIndex].stateClass;
    rec.lodMaterial = static_cast<u16>(((shape.drawFlags << 2) & 0x10u) | ((lod & 0xfu) << 6) | (stateClass & 0xfu));

    const u32 sel = (stateClass & 6u) != 0 ? 1u : 0u;
    ModelCubeKeyList& list = *set.pKeyLists[sel];
    list.ppEntries[list.count++] = &rec;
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
                if (TestCameraAabb(*set.ppFaceCameras[k], mn, mx)) {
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
            mask = TestCameraAabb(*set.ppFaceCameras[0], mn, mx) ? 1u : 0u;
            for (s64 k = 1; k < static_cast<s64>(set.faceCount); ++k) {
                q.faceIndex = static_cast<u32>(k);
                q.pCamera = set.ppFaceCameras[k];
                if (model.pQueryObject) model.pQueryObject->AdjustCube(q);
                if (TestCameraAabb(*set.ppFaceCameras[k], mn, mx)) {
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
        if (!(model.pParams->pMaterials[pSh->materialIndex].state & MaterialCastsIntoCube)) continue;
        const s32 sel = AddModelCubeRecord(set, *pSh, mask, static_cast<u32>(lod), g);
        if (sel == -1) continue;
        model.pParams->cubeLists |= CubeListBit0 << sel;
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

void TestModelSphereView(f32 viewZ, ModelViewRecord& rec, const f32 sphere[4], u32 cullFlags) {
    const ModelView& view = *rec.pView;
    const ViewCamera& camera = *view.ppCameras[rec.pModelParams->cameraIndex];
    const GridOccluder* pOccluder = (cullFlags & ModelCullFlags::kOccluder) ? view.pOccluder : nullptr;
    if (IsSphereCulled(camera, pOccluder, sphere, viewZ, rec.occluderBits)) {
        rec.mask &= ~RecordViewBits(rec.pModelParams->cameraIndex);
    }
    if ((rec.fullMask & ModelViewMask::kSecondCamera) && !IsSphereInSecondCamera(*view.GetSecondCamera(), sphere)) {
        rec.mask &= ~ModelViewMask::kSecondCamera;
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
    if (!((rec.flags >> ModelRecordFlag::kCascadeTestBit) & 1u)) return;
    const u32 view = rec.pView->viewIndex;
    const ModelCascadeSet& set = ctx.pSets[view < ctx.setCount ? view : 0u];
    // The view's own cascade set: cascade c when the model casts into it and the instance is larger than the
    // cascade's skip limit; a sphere without radius is in none.
    const u32 casts = rec.pModelParams->cullBits;
    u32 bits = 0;
    if (!(sphere[3] <= 0.0f)) {
        for (s32 c = 0; c < set.cascadeCount; ++c) {
            const u32 bit = 1u << (c & 31);
            if ((casts & bit) == 0 || !(ctx.pSkipLimits[2 * c] < sizeMetric)) continue;
            const u32 idx = static_cast<u32>(c) < set.planesCount ? static_cast<u32>(c) : 0u;
            if (IsSphereInsideCascade(set.pCascadePlanes[idx], sphere)) bits |= bit;
        }
    }
    rec.mask = (rec.mask & ~ModelViewMask::kCascades) | ((bits & 0xffu) << ModelViewMask::kCascade0Bit);
}

u32 CallModelInstancesView(u32 entry, const ModelInstanceCullArgs& args, const LodGlobals& lg,
                           const ModelInstanceCullGlobals& cg, const QueryGlobals& qg) {
    return kInstanceViewTable[entry & 127u](args, lg, cg, qg) ? 1u : 0u;
}

u32 CallModelViews(u32 index, ViewsModel& model, const ModelView* pViews, s32 count, ModelViewRecord* pRecs,
                   CullCalc* pCalc, u32 mask, u64 flags, s32 arena, const ViewsGlobals& g) {
    return kModelViewsTable[index & 63u](model, pViews, count, pRecs, pCalc, mask, flags, arena, g);
}

// The NVN procs' defaults (an integration without NVN pools: the pool's creation flags, nothing to flush)
__attribute__((weak)) u32 GetMemoryPoolFlags(const agl::detail::MemoryPool& pool) {
    return pool.GetNvnFlags();
}
__attribute__((weak)) void FlushMappedRange(const agl::detail::MemoryPool&, u64, u64) {}
__attribute__((weak)) void InvalidateMappedRange(const agl::detail::MemoryPool&, u64, u64) {}

}  // namespace gsys
