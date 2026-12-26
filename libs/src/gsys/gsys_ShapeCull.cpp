#include "gsys/gsys_ModelGroup.h"
#include "gsys/gsys_ShapeCull.h"
#include "agl/agl_CubeMap.h"
#include "engine/engine_Calls.h"
#include "nn/os/os_Atomic.h"
#include "gsys/gsys_ViewCreate.h"
#include "gsys/gsys_GeometryCulling.h"
#include "gsys/gsys_ModelInstance.h"
#include "gsys/gsys_RenderPipeline.h"
#include "nn/g3d/g3d_MaterialObj.h"
#include "nn/g3d/g3d_ModelObj.h"
#include "nn/g3d/g3d_SkeletonObj.h"
#include "nn/util/util_Math.h"

#include <cfloat>

#include <cstdint>
#include <cstring>

namespace gsys {

namespace {

constexpr f32 kMinSphereGap = 1e-4f;

inline f32 F32FromBits(u32 u) {
    f32 f = 0.0f;
    std::memcpy(&f, &u, sizeof f);
    return f;
}

inline u64 Lsl64(u64 v, u32 s) { return v << (s & 63u); }
inline u64 Lsr64(u64 v, u32 s) { return v >> (s & 63u); }

inline void CopySphere(ShapeSphere& dst, const ShapeSphere& src) { std::memcpy(&dst, &src, sizeof dst); }

// shape_sphere_world_update fuses the first two columns' products into the first (fmla), then adds the translation.
void CenterThrough(const f32* pM, const f32* pSph, f32 out[4]) {
    for (s32 i = 0; i < 4; ++i) {
        const f32 t = nn::util::math::fma(pM[4 + i], pSph[1], pM[i] * pSph[0]);
        out[i] = nn::util::math::fma(pM[8 + i], pSph[2], t) + pM[12 + i];
    }
}

// The length of each of the first three columns, all four lanes squared and summed in pairs ((2 + 0) + (3 + 1)), then
// the largest of the three lengths.
f32 MaxColumnLength(const f32* pM) {
    f32 len[3];
    for (s32 c = 0; c < 3; ++c) {
        const f32* pCol = pM + 4 * c;
        f32 q[4];
        for (s32 i = 0; i < 4; ++i) q[i] = pCol[i] * pCol[i];
        len[c] = nn::util::math::sqrt((q[2] + q[0]) + (q[3] + q[1]));
    }
    f32 best = len[0];
    if (best < len[1]) best = len[1];
    if (best < len[2]) best = len[2];
    return best;
}

// ---- Region A helpers -------------------------------------------------------

void ReportModelEvent(ModelUnit& model, ShapePrepareFrame& fr) {
    if (!model.HasListeners()) return;
    ModelEvent& r = fr.event;
    r.kind = ModelEventKind::Model;
    r.pModel = &model;
    r.pInstance = nullptr;
    r.unk18 = 0;
    r.pCamera = nullptr;
    r.pSphere = r.pBoxMin = r.pBoxMax = nullptr;
    r.viewIndex = -1;
    model.Invoke(r);
}

void AnimListStep(ModelUnit& model, AnimController& a, AnimItem* const* ppList, u32 n, f32 step) {
    for (u32 i = 0; i < n; ++i) {
        AnimItem* pT = ppList[i];
        if (&model == a.pOwner) {
            pT->pParam->step = step;
            AnimParam* pP = pT->pParam;
            const f32 s0 = pP->value + pP->step;
            pP->value = CallAnimCurve(pP->pFunction, s0, pP->unk04, pP->unk08, pP->functionArg);
            pT->StepOwner();
        }
        pT->Apply(model.animTarget);
    }
}

}  // namespace

void AnimController::Construct() {
    pVtable = engine::pAnimControllerVtable;
    pOwner = nullptr;
    list0Count = list0Capacity = 0;
    ppList0 = nullptr;
    list1Count = list1Capacity = 0;
    ppList1 = nullptr;
    list2Count = list2Capacity = 0;
    ppList2 = nullptr;
    rate = 1.0f;
    flags = 1u << AnimFlag::kEnabledBit;
}

void StepModelAnim(ModelUnit& model, f32 timeStep) {
    if (model.pAnim != nullptr) StepAnimController(model.pAnim, &model, timeStep);
}

void StepAnimController(AnimController* pController, ModelUnit* pModel, f32 timeStep) {
    AnimController* pA = pController;
    ModelUnit& model = *pModel;
    if (!((pA->flags >> AnimFlag::kEnabledBit) & 1u)) return;
    const f32 step = timeStep * pA->rate;
    if (!((pA->flags >> AnimFlag::kSkipList0Bit) & 1u) && pA->list0Count >= 1) {
        AnimListStep(model, *pA, pA->ppList0, static_cast<u32>(pA->list0Count), step);
        model.state = static_cast<u16>(model.state | ShapeModelState::kAnimStepped);
    }
    if (pA->list1Count >= 1 && !((pA->flags >> AnimFlag::kSkipList1Bit) & 1u)) {
        AnimListStep(model, *pA, pA->ppList1, static_cast<u32>(pA->list1Count), step);
        const u32 h = model.ring;
        const u32 kept = h & ~ShapeModelCycle::kStepBits;
        const u32 n = (h >> ShapeModelCycle::kLengthShift) & ShapeModelCycle::kLengthMask;
        const u32 low = ~(0xffffffffu << n);
        model.ring = static_cast<u16>(kept | (low << ShapeModelCycle::kStepBitsShift));
    }
    if (pA->list2Count >= 1 && !((pA->flags >> AnimFlag::kSkipList2Bit) & 1u)) {
        AnimListStep(model, *pA, pA->ppList2, static_cast<u32>(pA->list2Count), step);
    }
}

namespace {

void AddModelOffset(const ModelUnit& model, f32 v[4]) {
    const f32 o[4] = {model.offset[0], model.offset[1], model.offset[2], 0.0f};
    for (s32 i = 0; i < 4; ++i) v[i] += o[i];
}

void OffsetLodBoxes(const ModelUnit& model, const nn::g3d::ShapeObj& e, u32 k, sead::CullBox*& pBox) {
    const u32 n = e.GetResource()->pMeshArray[k].submeshCount;
    if (n == 0) return;
    u32 j = 0;
    do {
        ++j;
        pBox->min.x += model.offset[0];
        pBox->min.y += model.offset[1];
        pBox->min.z += model.offset[2];
        pBox->max.x += model.offset[0];
        pBox->max.y += model.offset[1];
        pBox->max.z += model.offset[2];
        ++pBox;
    } while (j < e.GetResource()->pMeshArray[k].submeshCount);
}

void UpdateShapeWorld(ModelUnit& model, u32 idx, const ShapeListItem* pDef, bool first) {
    nn::g3d::ShapeObj& e = model.pShapeEntries[idx];
    const nn::g3d::SkeletonObj& skeleton = *model.pSkeleton;
    UpdateShapeWorldSphere(e, skeleton);
    ShapeSphere* pRec = e.GetWorldSphere();
    if ((model.placementFlags >> ShapePlacementFlag::kAddOffsetBit) & 1u) AddModelOffset(model, pRec->center);
    ShapeSphere& acc = *model.pSphereAccumulator;
    if (first) {
        ShapeSphere t;
        std::memcpy(&t, pRec, sizeof t);
        std::memcpy(&acc, &t, sizeof t);
    } else {
        MergeShapeSphere(acc, acc, *pRec);
    }
    sead::CullBox* pBoxes = e.GetWorldBoxes();
    if (pBoxes != nullptr && (pDef->drawFlags & ShapeItemFlag::kWorldBoxes) != 0) {
        const u32 n = e.GetResource()->meshCount;
        if (n != 0) {
            sead::CullBox* pBox = pBoxes;
            u32 k = 0;
            do {
                UpdateSubmeshWorldBoxes(pBoxes, *e.GetResource(), &skeleton.GetWorldMatrix(0).c[0].x, static_cast<s32>(k));
                if ((model.placementFlags >> ShapePlacementFlag::kAddOffsetBit) & 1u) OffsetLodBoxes(model, e, k, pBox);
                ++k;
            } while (k != n);
        }
    }
}

}  // namespace

void UpdateModelShapeSpheres(ModelUnit& model) {
    model.state = static_cast<u16>(model.state & ~ShapeModelState::kSpheresDirty);
    if (model.shapeIndexCount == 0) return;
    bool first = true;
    u64 i = 0;
    do {
        const u32 entry = model.pShapeIndices[i];
        const u32 idx = model.GetShapeItem(static_cast<u16>(entry))->entryIndex;
        const ShapeListItem* pDef = model.ppShapes[idx];
        UpdateShapeWorld(model, idx, pDef, first);
        for (const ShapeLink* pL = model.pShapeEntries[idx].GetResource()->pUserPtr->pLinks; pL; pL = pL->pNext) {
            const u32 li = pL->pTarget->index;
            UpdateShapeWorld(model, li, model.ppShapes[li], false);
        }
        ++i;
        first = false;
    } while (i < model.shapeIndexCount);
    const ShapeSphere& acc = *model.pSphereAccumulator;
    f32* pS = model.pSphere;
    pS[0] = acc.center[0];
    pS[1] = acc.center[1];
    pS[2] = acc.center[2];
    model.pSphere[3] = acc.radius;
}

namespace {

void UpdateInstanceSet(ModelUnit& model, ModelInstanceSet& X, const nn::g3d::ShapeMemberTable& table,
                       ShapePrepareFrame& fr) {
    u32 setFlags = X.flags;
    if (setFlags & ModelInstanceSetFlag::Done) {
        X.liveEnd = X.liveEndNext;
        model.state = static_cast<u16>(model.state & ~ShapeModelState::kAnimStepped);
        return;
    }
    ModelUnit* pM = &model;
    ModelEvent& r = fr.event;
    r.unk18 = 0;
    r.pCamera = nullptr;
    r.pSphere = r.pBoxMin = r.pBoxMax = nullptr;
    r.kind = ModelEventKind::Instance;
    r.viewIndex = -1;
    r.pModel = pM;
    r.pInstance = nullptr;
    if (pM->state & ShapeModelState::kScaleRows) {
        f32 sc[3] = {};
        pM->GetInstanceSetScale(&X.rows[0], sc, 0);
        const f32 s0 = sc[0], s1 = sc[1], s2 = sc[2];
        setFlags = X.flags | ModelInstanceSetFlag::RebuildAll;
        X.flags = static_cast<u8>(setFlags);
        X.rows[0] *= s0;
        X.rows[1] *= s1;
        X.rows[2] *= s2;
        X.rows[4] *= s0;
        X.rows[5] *= s1;
        X.rows[6] *= s2;
        X.rows[8] *= s0;
        X.rows[9] *= s1;
        X.rows[10] *= s2;
    }
    u32 mode = setFlags & ModelInstanceSetFlag::RebuildAll;
    const ModelUnit* pPlacement = pM->AsPlacementModel();
    if (pPlacement != nullptr) mode |= (pPlacement->placementFlags >> 4) & (ShapePlacementFlag::kWorldMatrixMode >> 4);
    const bool listeners = pM->HasListeners();

    const u32 count = X.count;
    X.liveEndNext = 0;
    X.liveCount = 0;
    X.bounds.SetUndef();
    u32 noneEv = 1, noneSet = 1;
    if (count == 0) {
        X.liveEnd = 0;
        std::memset(X.sphere, 0, sizeof X.sphere);
    } else {
        u32 lastLiveIndex = 0;
        u32 ev = 0, set = 0;
        for (u32 k = 0; k < count; ++k) {
            ModelInstance& I = *X.ppInstances[k];
            u32 iflags = I.flags;
            if (!(iflags & ModelInstanceFlag::kHasRecords)) continue;
            if ((iflags & ModelInstanceFlag::kEvent) != 0 && listeners) {
                r.pInstance = &I;
                model.Invoke(r);
                iflags = I.flags;
                ++ev;
            }
            const u32 rebuild = (iflags & ModelInstanceFlag::kWorldPending) ? 1u : (mode & 1u);
            if (rebuild) {
                SetModelWorldMatrixFull(model.pSphere[3], I, model.pSphere, model.pInstanceSet->rows, mode >> 3);
            } else if (iflags & ModelInstanceFlag::kMembersStored) {
                AdvanceInstanceCopy(I, table);
            }
            const f32* pC = I.pWorldSphere;
            const f32 cx = pC[0], cy = pC[1], cz = pC[2], cr = pC[3];
            X.bounds.Extend({cx - cr, cy - cr, cz - cr});
            X.bounds.Extend({cx + cr, cy + cr, cz + cr});
            set += rebuild;
            lastLiveIndex = k + 1u;
            X.liveEndNext = static_cast<u16>(lastLiveIndex);
            X.liveCount = static_cast<u16>(X.liveCount + 1u);
        }
        X.liveEnd = static_cast<u16>(lastLiveIndex);
        noneEv = ev == 0 ? 1u : 0u;
        noneSet = set == 0 ? 1u : 0u;
        if (X.bounds.IsUndef()) {
            std::memset(X.sphere, 0, sizeof X.sphere);
        } else {
            const nn::util::Float3 center = X.bounds.GetCenter();
            const nn::util::Float3 size = X.bounds.GetSize();
            X.sphere[0] = center.x, X.sphere[1] = center.y, X.sphere[2] = center.z;
            X.sphere[3] = nn::util::math::sqrt(size.x * size.x + size.y * size.y + size.z * size.z) * 0.5f;
        }
    }
    const u32 b = X.flags;
    const u32 kept = b & static_cast<u8>(~(ModelInstanceSetFlag::RebuildAll | ModelInstanceSetFlag::Changed));
    const u32 pending = noneEv & ((b & ModelInstanceSetFlag::Pending) ? 1u : 0u);
    X.flags = static_cast<u8>((pending & noneSet) ? (kept | ModelInstanceSetFlag::Done) : kept);
    model.state = static_cast<u16>(model.state & ~ShapeModelState::kAnimStepped);
}

// ---- Region E2 helpers ------------------------------------------------------

void ShapeItemSphere(const ShapeListItem& si, f32 sph[4]) {
    sph[0] = sph[1] = sph[2] = sph[3] = 0.0f;
    const ModelUnit& m2 = *si.pModel;
    if (!m2.HasInlineSphere()) {
        std::memcpy(sph, m2.pSphere, 16);
        return;
    }
    si.GetSphere(sph);
}

u32 ShapeCascadeBits(const ShapeListItem& si, const SunShadowModule& shadows, u32 view, u32 castMask, u32 arena) {
    const s32 n = si.GetPartCount(0);
    if (n >= 2 && shadows.GetShadow(view).boundingCalcType != ShadowBoundingCalcType::PlanesOnly) {
        f32 box[6] = {FLT_MAX, FLT_MAX, FLT_MAX, -FLT_MAX, -FLT_MAX, -FLT_MAX};
        u32 bits = 0;
        for (s32 p = 0; p != n; ++p) {
            si.GetPartBox(0, p, box);
            const ShadowBox shape = {{box[0], box[1], box[2]}, {box[3], box[4], box[5]}};
            bits |= shadows.TestCascadeBox(1.0f, view, shape, arena, castMask) & 0xffu;
        }
        return bits;
    }
    f32 sph[4];
    ShapeItemSphere(si, sph);
    const sead::Sphere3f shape = {{sph[0], sph[1], sph[2]}, sph[3]};
    return shadows.TestCascadeSphere(1.0f, view, shape, arena, castMask) & 0xdfu;
}

u16 ShapeRecordState(const ShapeListItem& si, u32 nib6) {
    const u32 b10 = si.pModel->pMaterialSet->pMaterials[si.materialIndex].stateClass & 0xfu;
    return static_cast<u16>(b10 | (((static_cast<u32>(si.flags) >> 2) & 1u) << 4) | nib6);
}

void QueuePush(ShapeListQueue& q, ShapeListRecord* pRec) {
    const u16 i = q.count;
    q.count = static_cast<u16>(i + 1u);
    q.ppRecords[i] = pRec;
}

// ---- Region G helpers -------------------------------------------------------

u64 BlocksMarkOtherCopies(u64 d, s32 member, u32 cur) {
    const u64 b0 = 1ull << member;
    const u64 b1 = 1ull << (member + 18);
    const u64 b2 = 1ull << (member + 36);
    if (cur == 1) return (d & ~b1) | b0 | b2;
    if (cur == 0) return (d & ~b0) | b1 | b2;
    d |= b0 | b1;
    if (cur == 2) return d & ~b2;
    return d | b2;
}

nn::gfx::Buffer* BlocksSlotAt(const nn::g3d::ShapeObj& item, u32 copy, u32 k) {
    return item.GetShapeBlockSlot(static_cast<s32>(item.IsPerView() ? copy + k * item.GetViewStride() : copy));
}

void BlocksPlacementWrite(const ModelUnit& m, const nn::g3d::ShapeObj& item, ShapeCopyRecord& rec, s32 member,
                          const void* pWords, u32 nWords) {
    const u32 cur = m.ring & nn::g3d::RingState::CopyMask;
    const u64 off = static_cast<u64>(ReadShapeMembers().offset[member]);
    for (u32 k = 0; k < item.GetCopyCount(); ++k) {
        nn::gfx::Buffer* pSlot = BlocksSlotAt(item, cur, k);
        u8* pBlk = pSlot ? static_cast<u8*>(pSlot->Map()) : nullptr;
        if (pBlk != nullptr) std::memcpy(pBlk + off, pWords, 4u * nWords);
    }
    rec.dirty = BlocksMarkOtherCopies(rec.dirty, member, cur);
}

}  // namespace

void UpdateModelUnits(ModelUnit& m) {
    const u32 ring = m.ring;
    if (m.placementFlags & BlocksPlacement::kAny) {
        const s32 n = m.GetShapeCount();
        for (u32 s = 0; n >= 1 && s < static_cast<u32>(n); ++s) {
            const nn::g3d::ShapeObj& item = m.pShapeEntries[s];
            ShapeCopyRecord& rec = m.pShapeRecords[s];
            if ((m.placementFlags >> BlocksPlacement::kOffsetBit) & 1u) {
                BlocksPlacementWrite(m, item, rec, nn::g3d::ShapeMemberTable::Member_Offset, m.offset, 3);
            }
            if ((m.placementFlags >> BlocksPlacement::kTranslationBit) & 1u) {
                BlocksPlacementWrite(m, item, rec, nn::g3d::ShapeMemberTable::Member_Translation, m.translation, 3);
            }
            if ((m.placementFlags >> BlocksPlacement::kLodMaskBit) & 1u) {
                const u32 w = m.lodMask;
                BlocksPlacementWrite(m, item, rec, 8, &w, 1);
            }
        }
        m.placementFlags &= BlocksPlacement::kClear;
        const u32 h = m.ring;
        const u32 written = ~(0xffffffffu << ((h >> nn::g3d::RingState::CountShift) & 3u));
        m.ring = static_cast<u16>((h & 0xffffff8fu) | (written << nn::g3d::RingState::WrittenShift));
    }
    const nn::g3d::ModelObj& model = m.GetModelObj();
    model.GetSkeleton()->CalculateMtxBlock(static_cast<s32>(ring & nn::g3d::RingState::CopyMask));
    model.CalculateShape(ring & nn::g3d::RingState::CopyMask);
}

namespace {

void BlocksMemberCopy(u8* pDst, const u8* pSrc, s32 b, const nn::g3d::ShapeMemberTable& tab) {
    const s64 o = static_cast<s64>(static_cast<s32>(tab.offset[b]));
    if (b == nn::g3d::ShapeMemberTable::Member_World) std::memmove(pDst + o, pSrc + o, 0x30);
    else std::memcpy(pDst + o, pSrc + o, nn::g3d::ShapeMemberTable::SingleMemberBytes[b]);
}

void BlocksShapeRefresh(const nn::g3d::ShapeObj& item, ShapeCopyRecord& rec, u32 h) {
    const u32 cur = h & nn::g3d::RingState::CopyMask;
    const u32 count = (h >> nn::g3d::RingState::CountShift) & 3u;
    const u32 sh = (cur << 1) | ((h & 3u) << 4);
    const u64 curStale = Lsl64(nn::g3d::ShapeMemberTable::CopyMemberBits, sh);
    u64 d = rec.dirty;
    if (!(curStale & d) || count < 2) return;
    const nn::g3d::ShapeMemberTable tab = ReadShapeMembers();
    for (u32 i = 1;;) {
        const u32 other = (i > cur ? count : 0u) + (cur - i);
        const u32 osh = (other + (other << 3)) << 1;
        const u32 todo = static_cast<u32>(Lsr64(d, sh)) & ~static_cast<u32>(Lsr64(d, osh));
        if (todo & nn::g3d::ShapeMemberTable::CopyMemberBits) {
            u64 cb[nn::g3d::ShapeMemberTable::MemberBitsPerCopy];
            u64 ob[nn::g3d::ShapeMemberTable::MemberBitsPerCopy];
            for (s32 b = 0; b < nn::g3d::ShapeMemberTable::MemberBitsPerCopy; ++b) {
                cb[b] = Lsl64(1ull << b, sh);
                ob[b] = Lsl64(1ull << b, osh);
            }
            const u32 n = item.GetCopyCount();
            if (n != 0) {
                s32 left = static_cast<s32>(n) - 1;
                for (u32 k = 0;; ++k) {
                    nn::gfx::Buffer* pSrcSlot = BlocksSlotAt(item, other, k);
                    nn::gfx::Buffer* pDstSlot = BlocksSlotAt(item, cur, k);
                    const u8* pSrc = pSrcSlot ? static_cast<const u8*>(pSrcSlot->Map()) : nullptr;
                    u8* pDst = pDstSlot ? static_cast<u8*>(pDstSlot->Map()) : nullptr;
                    d = rec.dirty;
                    for (s32 b = 0; b < nn::g3d::ShapeMemberTable::SingleMemberBits; ++b) {
                        if ((d & ob[b]) || !(d & cb[b])) continue;
                        BlocksMemberCopy(pDst, pSrc, b, tab);
                        d = rec.dirty;
                        if (left == 0) rec.dirty = d = d & ~cb[b];
                    }
                    const bool skip10 = !(d & cb[10]) || (d & ob[10]);
                    for (s32 b = nn::g3d::ShapeMemberTable::SingleMemberBits;
                         b < nn::g3d::ShapeMemberTable::MemberBitsPerCopy; ++b) {
                        const bool copy = (b == nn::g3d::ShapeMemberTable::SingleMemberBits)
                                              ? !skip10
                                              : ((d & cb[b]) && !(d & ob[b]));
                        if (!copy) continue;
                        const s64 o = static_cast<s64>(static_cast<s32>(
                            tab.offset[nn::g3d::ShapeMemberTable::Member_Rows] +
                            nn::g3d::ShapeMemberTable::RowStride *
                                static_cast<u32>(b - nn::g3d::ShapeMemberTable::SingleMemberBits)));
                        u64 q[2];
                        std::memcpy(q, pSrc + o, 16);
                        std::memcpy(pDst + o, q, 16);
                        d = rec.dirty;
                        if (left == 0) rec.dirty = d = d & ~cb[b];
                    }
                    --left;
                    if (left == -1) break;
                }
                d = rec.dirty;
            }
            if (!(d & curStale)) return;
        }
        ++i;
        if (i == count) return;
    }
}

}  // namespace

// ---- Public functions -------------------------------------------------------

void MergeShapeSphere(ShapeSphere& out, const ShapeSphere& a, const ShapeSphere& b) {
    f32 d[4], q[4];
    for (s32 i = 0; i < 4; ++i) d[i] = b.center[i] - a.center[i];
    for (s32 i = 0; i < 4; ++i) q[i] = d[i] * d[i];
    const f32 dd = (q[2] + q[0]) + (q[3] + q[1]);
    const f32 ar = a.radius, br = b.radius;
    f32 e = br - ar;
    e = e * e;
    if (e < kMinSphereGap) e = kMinSphereGap;
    if (dd < e) {
        CopySphere(out, ar > br ? a : b);
        return;
    }
    f32 s0 = 1.0f / nn::util::math::sqrt(dd);
    const f32 ar2 = a.radius;
    f32 s2 = ar2 + b.radius;
    s0 = dd * s0;
    s2 = (s0 + s2) * 0.5f;
    const f32 s1 = s2 - ar2;
    s0 = s1 / s0;
    f32 ac[4];
    std::memcpy(ac, a.center, sizeof ac);
    out.radius = s2;
    for (s32 i = 0; i < 4; ++i) out.center[i] = ac[i] + d[i] * s0;
}

void UpdateShapeWorldSphere(const nn::g3d::ShapeObj& entry, const nn::g3d::SkeletonObj& skeleton) {
    ShapeSphere* pOut = entry.GetWorldSphere();
    if (!pOut) return;
    const nn::g3d::ResShape* pRes = entry.GetResource();
    const f32* pMats = &skeleton.GetWorldMatrix(0).c[0].x;
    const f32* pSph = &pRes->pSphereArray[0].x;
    if (pRes->vertexSkinCount == 0) {
        const f32* pM = pMats + 16u * static_cast<u32>(pRes->boneIndex);
        f32 c[4];
        CenterThrough(pM, pSph, c);
        std::memcpy(pOut->center, c, sizeof c);
        pOut->radius = pSph[3] * MaxColumnLength(pM);
        return;
    }
    const u16* pIdx = pRes->pSkinBoneIndexArray;
    {
        const f32* pM = pMats + 16u * static_cast<u32>(pIdx[0]);
        f32 c[4];
        CenterThrough(pM, pSph, c);
        std::memcpy(pOut->center, c, sizeof c);
        pOut->radius = pSph[3] * MaxColumnLength(pM);
    }
    const u32 count = pRes->skinBoneIndexCount;
    if (count < 2) return;
    for (u32 k = 1; k < count; ++k) {
        const f32* pS = pSph + 4u * k;
        const f32* pM = pMats + 16u * static_cast<u32>(pIdx[k]);
        ShapeSphere tmp{};
        CenterThrough(pM, pS, tmp.center);
        tmp.radius = pS[3] * MaxColumnLength(pM);
        MergeShapeSphere(*pOut, *pOut, tmp);
    }
}

namespace {

/// The view loop's table entry: the cull flags that select its parts
u32 CalcModelViewsIndex(u32 flags, bool hasInstanceSet, u32 modelCullBits, const ModelView& firstView) {
    const bool viewTests = (flags & ShapeCullFlag::kViewTests) != 0;
    const bool cascades = viewTests && ((modelCullBits >> ModelViewCullBit::kCascadesBit) & 1u) &&
                          ((firstView.flags >> ModelViewFlag::kCascadeIndexBit) & 1u);
    u32 index = 0;
    if (viewTests && (flags & ShapeCullFlag::kSkipCascadeCalls) && !hasInstanceSet) index |= 0x20u;
    if (viewTests) index |= 0x10u;
    if (cascades) index |= 0x08u;
    if (flags & ShapeCullFlag::kNearFlag) index |= 0x04u;
    if ((flags >> ShapeCullFlag::kQueryAllocBit) & 1u) index |= 0x02u;
    if ((flags >> ShapeCullFlag::kQueryRotateBit) & 1u) index |= 0x01u;
    return index;
}

}  // namespace

u32 PrepareCpuShapes(ModelUnit& model, u32 flags, const ModelView* pViews, u32 viewCount, const RenderPipeline& pipeline,
                     const nn::g3d::ShapeMemberTable& table, ShapePrepareFrame& fr) {
    model.flags16 = model.flags16 & ~ModelUnitFlag16::Visible;
    if (model.state & ShapeModelState::kEvent) ReportModelEvent(model, fr);

    PassMaterialSet& set = *model.pMaterialSet;
    set.queuesUsed = 0;
    if (set.flags & MaterialSetRebuildFlag) {
        BuildShapePassBits(&set, &model);
        set.flags = static_cast<u8>(set.flags & ~MaterialSetRebuildFlag);
        set.RebuildViewCaches();
    }

    const u32 viewMask = model.viewMask & pipeline.viewMask;
    const u32 F = flags & model.cullFlags;
    fr.viewMask = viewMask;
    fr.flags = F;
    if ((F >> ShapeCullFlag::kCycleStepBit) & 1u) {
        const u32 h = model.ring;
        const u32 phase = nn::g3d::RingNext(h);
        model.ring = static_cast<u16>((h & (0xffffu & ~ShapeModelCycle::kPhaseMask)) | phase);
    }

    model.StepAnim(pipeline, F, viewMask, pViews, viewCount);

    if (model.NeedsShapeSpheres()) model.UpdateShapeSpheres();
    if (ModelInstanceSet* pX = model.pInstanceSet) {
        UpdateInstanceSet(model, *pX, table, fr);
    }

    if (model.pQueryBlock != nullptr) model.pQueryBlock->nearViews = 0;
    fr.viewTests = F & ShapeCullFlag::kViewTests;
    return CalcModelViewsIndex(F, model.pInstanceSet != nullptr, model.pMaterialSet->cullBits, *pViews);
}

u32 ComputeModelViewsIndex(u32 F, const ModelUnit& model, const ModelView* pViews) {
    return CalcModelViewsIndex(F, model.pInstanceSet != nullptr, model.pMaterialSet->cullBits, *pViews);
}

u32 CullCpuShapesCubeFaces(ModelUnit& model, const RenderPipeline& pipeline, u32 viewTests) {
    if (!((model.pMaterialSet->summary >> ModelCullFlag::kCubeFacesBit) & 1u)) return 0;
    if (pipeline.pProbes == nullptr || pipeline.pProbeOptions->envCubeMap != 1) return 0;
    // (the cube manager's faces from its +0xf18, as the cull reads them)
    ModelCubeFaceSet& set = *reinterpret_cast<ModelCubeFaceSet*>(&pipeline.pProbes->cameraCount);
    return model.CullCubeFaces(set, viewTests != 0);
}

// ---- Region E2: the shape items' defaults -----------------------------------

s32 CalcShapeItemPartCount(const ShapeListItem& item, s32 lod) {
    if (item.pShape->pFile->meshCount == 0) return 1;
    return item.pModel->pShapeEntries[item.entryIndex].GetResource()->pMeshArray[lod].submeshCount;
}

void GetShapeItemEntrySphere(const ShapeListItem& item, f32 sph[4]) {
    const ShapeSphere& sphere = *item.pModel->pShapeEntries[item.entryIndex].GetWorldSphere();
    sph[0] = sphere.center[0];
    sph[1] = sphere.center[1];
    sph[2] = sphere.center[2];
    sph[3] = sphere.radius;
}

u32 TestShapeItemLod(const ShapeListItem& item, ShapeViewLocals& loc) {
    u32 visible = 0;
    u32 geometryUsed = 0;
    bool decided = false;
    if (item.pSubmeshRuns != nullptr) {
        ItemSubmeshRuns& L = item.pSubmeshRuns[static_cast<s32>(loc.view)];
        L.lod = ItemSubmeshRuns::kCulledLod;
        if (!((L.flags >> ItemSubmeshRuns::kBuildBit) & 1u)) {
            geometryUsed = 0;
            visible = 1;
            decided = true;
        }
    }
    if (!decided) {
        if (loc.lod >= static_cast<s32>((item.flags >> 4) & 0xfu)) {
            geometryUsed = 0;
            visible = 0;
        } else {
            f32 sph[4];
            ShapeItemSphere(item, sph);
            const ViewCamera& C = *loc.pCam;
            const f32 x = sph[0], y = sph[1], z = sph[2], r = sph[3];
            const f32 zv = C.view.m[2][0] * x + C.view.m[2][1] * y + C.view.m[2][2] * z +
                           C.view.m[2][3];
            const f32 nzv = -zv;
            const f32 nearD = C.nearZ;
            if (nearD - r > nzv) {
                *loc.pLodDistanceOut = (nearD - (zv + r)) * C.invDepthRange;
                geometryUsed = 0;
                visible = 0;
            } else {
                const f32 vx = C.view.m[0][0] * x + C.view.m[0][1] * y + C.view.m[0][2] * z +
                               C.view.m[0][3];
                const f32 vy = C.view.m[1][0] * x + C.view.m[1][1] * y + C.view.m[1][2] * z +
                               C.view.m[1][3];
                bool inside = true;
                for (s32 i = 0; i < 4; ++i) {
                    const f32 d = C.sidePlanes[i].x * vx + C.sidePlanes[i].y * vy +
                                  C.sidePlanes[i].z * zv - C.sidePlanes[i].w;
                    if (!(d < r)) inside = false;
                }
                *loc.pLodDistanceOut = (nearD - (zv + r)) * C.invDepthRange;
                if (!inside) {
                    geometryUsed = 0;
                    visible = 0;
                } else {
                    const nn::g3d::ShapeObj& entry = item.pModel->pShapeEntries[item.entryIndex];
                    const s32 n = item.GetPartCount(loc.lod);
                    if (n < 2) {
                        geometryUsed = 1;
                        visible = 1;
                    } else {
                        geometryUsed = 1;
                        if ((~item.drawFlags & ShapeItemFlag::kSubmeshRuns) != 0 ||
                            item.pSubmeshRuns == nullptr) {
                            visible = 1;
                        } else {
                            ItemSubmeshRuns& L = item.pSubmeshRuns[static_cast<s32>(loc.view)];
                            const bool any =
                                BuildSubmeshRuns(L.pRuns, entry, loc.lod, item.drawFlags,
                                                 loc.pOccluder, *loc.pCullVolume);
                            L.lod = static_cast<u8>(loc.lod);
                            geometryUsed = any ? 1u : 0u;
                            visible = any ? 1u : 0u;
                        }
                    }
                }
            }
        }
    }
    if (item.drawFlags & ShapeItemFlag::kSlotAlloc) {
        loc.pGeometryCulling->AllocPart(*item.pOcclusionQuery, loc.view, loc.lod, geometryUsed != 0);
    }
    return visible;
}

u32 GetShapeItemSlotPassWord(const ShapeListItem& item, s32 k) {
    return item.pShape->slots[k].passWord;
}

// ---- ShapeItemOfGame: the shape items' own ----------------------------------

s32 ShapeItemOfGame::GetPartCountOwn(s32 lod) const {
    return CalcShapeItemPartCount(static_cast<const ShapeListItem&>(*this), lod);
}
void ShapeItemOfGame::GetSphereOwn(f32 sph[4]) const {
    GetShapeItemEntrySphere(static_cast<const ShapeListItem&>(*this), sph);
}
bool ShapeItemOfGame::TestLodOwn(ShapeViewLocals& locals) const {
    return TestShapeItemLod(static_cast<const ShapeListItem&>(*this), locals) != 0;
}
u32 ShapeItemOfGame::GetPassWordOwn(s32 k) const {
    return GetShapeItemSlotPassWord(static_cast<const ShapeListItem&>(*this), k);
}

void CullCpuShapesShapeLists(ModelUnit& model, const ModelViewRecord* pVrs, const RenderPipeline& pipeline, u32 arena) {
    for (const ModelViewRecord* pVr = pVrs; pVr->pView != nullptr; ++pVr) {
        ModelView& V = *pVr->pView;
        PassMaterialSet& D = *model.pMaterialSet;
        ShapeViewCache& R = D.pViewCaches[V.viewIndex];
        const u64 key = (static_cast<u64>(nn::util::ToUnderlying(pVr->cameraBits)) << 32) | pVr->mask;
        const bool rebuild = (R.flags & ShapeViewCacheFlag::kRebuild) || (pVr->flags & ShapeViewRecordByte::kRebuild) ||
                             key != R.key || pVr->GetWord18() != R.word;
        if (rebuild) {
            for (auto& q : R.queues) q.count = 0;
            const u32 view = V.viewIndex;
            const u32 cam = D.cameraIndex;
            f32 lodDistance = 0.0f;
            ShapeViewLocals loc{};
            loc.view = view;
            loc.camera = cam;
            loc.lod = pVr->lod;
            loc.pCam = V.ppCameras[cam];
            loc.pOccluder = V.pOccluder;
            loc.pCullVolume = V.ppCullVolumes[cam];
            loc.pGeometryCulling = pipeline.pGeometryCulling;
            loc.pLodDistanceOut = &lodDistance;
            const u32 u57 = pVr->mask, u55 = nn::util::ToUnderlying(pVr->cameraBits);
            const u8 b10 = pVr->flags, b11 = pVr->biasedLod;
            const s32 lod = loc.lod;
            const u32 camBit = (1u << (cam & 31)) & u57;
            const u32 S = ((b10 & ShapeViewRecordByte::kShadowLow) ? (0x20u | ((u57 >> 5) & 0xfu)) : 0u) |
                          ((u57 >> 5) & 0x10u);
            const u64 key63 = static_cast<u64>(b10 & ShapeViewRecordByte::kSortHigh) << 62;
            const u32 nibLod = (static_cast<u32>(lod) & 0xfu) << 6;
            const u32 nibB11 = (static_cast<u32>(b11) & 0xfu) << 6;
            ShapeListRecord* pRecs = R.pRecords;
            s32 cnt = 0;
            const u32 count = model.shapeIndexCount;
            for (u32 k = 0; k < count;) {
                ShapeListItem& si = *model.GetShapeItem(model.pShapeIndices[k]);
                ++k;
                // (the next item asked for ahead, its result unused: with the class's own getter only a prefetch)
                if (k < count && !model.HasOwnShapeItemGetter()) model.GetShapeItem(model.pShapeIndices[k]);
                const u32 mat = si.materialIndex;
                if (!(V.layerMask & D.pMaterials[mat].viewMask)) continue;
                const MaterialViewEntry& e = D.pViews[static_cast<u32>(D.viewCount * mat + view)];
                const u32 e4 = e.drawFlags;
                const u32 u50 = (e4 & ShapeVariantFlag::kOpaque) == 0 ? 1u : 0u;
                const u32 i46 = si.GetPassWord((e4 & ShapeVariantFlag::kPassWord3) ? 3 : 0);
                const u32 b9 = si.keyLow;
                const u64 h22 = si.keyHigh;
                lodDistance = pVr->fade;
                const u32 u146src = e.passBits;
                u32 w21 = e.castBits & S;
                if ((b10 & ShapeViewRecordByte::kCascades) && (w21 & 0x20u)) {
                    const u32 T = (S & 0xfu) & e.castBits;
                    w21 &= 0x30u;
                    w21 |= ShapeCascadeBits(si, pipeline.shadowModule, view, T, arena);
                }
                if (w21 != 0) {
                    const u32 i58 = si.GetPassWord(8);
                    ShapeListRecord& rec = pRecs[cnt++];
                    rec.pItem = &si;
                    rec.mask = w21;
                    rec.subIndex = 0;
                    rec.sortKey = static_cast<u64>(static_cast<u32>(si.keyLow | (i58 << 8))) << 12;
                    rec.state = static_cast<u16>(((static_cast<u32>(si.flags) << 2) & 0x10u) | nibB11 |
                                                 (si.pModel->pMaterialSet->pMaterials[mat].stateClass & 0xfu));
                    QueuePush(R.queues[ShapeQueue::kShadow], &rec);
                    D.queuesUsed |= 0x10u;
                }
                if ((e4 & ShapeVariantFlag::kLodTests) == 0) continue;

                u32 b48 = 0;
                if (!(b10 & ShapeViewRecordByte::kLodTest)) {
                    b48 = 1;
                } else {
                    b48 = si.TestLod(loc);
                }

                const u32 u146 = u146src & u55;
                const bool drawn = (u57 & 8u) || ((camBit != 0) && (b48 & 1u)) || (u146 & 0x40000000u);
                if (drawn && (e4 & ShapeVariantFlag::kFirstRecord)) {
                    ShapeListRecord& rec = pRecs[cnt];
                    rec.pItem = &si;
                    rec.mask = u146;
                    rec.subIndex = 0;
                    rec.sortKey = (h22 << 48) | (static_cast<u64>(static_cast<u32>(b9 | (i46 << 8))) << 12) | key63;
                    const MaterialSetEntry& dm = D.pMaterials[mat];
                    u32 f = ShapeRecordState(si, nibLod);
                    if (dm.state & ShapeListMaterialFlag::kState20) f |= ShapeRecordFlag::kMaterial20;
                    if ((e4 & ShapeVariantFlag::kOpaque) && (dm.state & ShapeListMaterialFlag::kState25)) {
                        f |= ShapeRecordFlag::kMaterial25;
                    }
                    rec.state = static_cast<u16>(f);
                    const u32 second =
                        ((e4 >> ShapeVariantFlag::kOpaqueBit) & 1u) & ((b10 >> ShapeViewRecordByte::kSecondRecordBit) & 1u);
                    QueuePush(R.queues[u50], &rec);
                    D.queuesUsed |= 1u << u50;
                    if (second == 0) {
                        cnt += 1;
                    } else {
                        const u32 i2 = si.GetPassWord(2);
                        ShapeListRecord& r2 = pRecs[static_cast<s64>(cnt) + 1];
                        r2.pItem = &si;
                        r2.mask = u146;
                        r2.subIndex = 0;
                        r2.sortKey = (h22 << 48) | (static_cast<u64>(static_cast<u32>(si.keyLow | (i2 << 8))) << 12) | key63;
                        u32 f2 = ShapeRecordState(si, nibLod);
                        const u32 w = D.pMaterials[mat].state;
                        if (w & ShapeListMaterialFlag::kState20) f2 |= ShapeRecordFlag::kMaterial20;
                        if (w & ShapeListMaterialFlag::kState25) f2 |= ShapeRecordFlag::kMaterial25;
                        r2.state = static_cast<u16>(f2);
                        cnt += 2;
                        QueuePush(R.queues[ShapeQueue::kZPrePassAlt], &r2);
                    }
                } else if (!drawn) {
                    continue;
                }

                if (((e4 & ShapeVariantFlag::kThirdRecord) | (b10 & ShapeViewRecordByte::kThirdAlways)) == 0) continue;
                const u32 w9 = (u146 & 0x30u) ? ((e4 >> ShapeVariantFlag::kOpaqueBit) & 1u) : 1u;
                u32 m = 0;
                if (!(D.pMaterials[mat].state & ShapeListMaterialFlag::kThirdMask22)) {
                    m = u146 & 0xfff87fffu;
                    if (w9 == 0) m |= 0x20000u;
                    const u32 w8 = (m & 0x81u) ? ((e4 >> ShapeVariantFlag::kOpaqueBit) & 1u) : 1u;
                    if (w8 == 0) m |= 0x40000u;
                    m |= 0x80000000u;
                } else {
                    m = (w9 ? 0x8000u : 0x18000u) | (u146 & 0x7ff87fffu);
                }
                const u32 i9 = si.GetPassWord(9);
                ShapeListRecord& r3 = pRecs[cnt++];
                r3.pItem = &si;
                r3.mask = m;
                r3.subIndex = 0;
                r3.sortKey = (h22 << 48) | (static_cast<u64>(static_cast<u32>(si.keyLow | (i9 << 8))) << 12);
                r3.state = ShapeRecordState(si, nibLod);
                QueuePush(R.queues[(e4 & ShapeVariantFlag::kOpaque) ? ShapeQueue::kReflectionOpaque
                                                                    : ShapeQueue::kReflectionXlu],
                          &r3);
                D.queuesUsed |= 4u << u50;
            }
            R.key = key;
            R.word = pVr->GetWord18();
            R.flags &= 0xfeu;
        }
        for (s32 q = 0; q < ShapeQueue::kCount; ++q) {
            const u16 n = R.queues[q].count;
            if (n == 0) continue;
            RenderQueue& L = V.queues[q];
            // (other workers append to the view's queues at once)
            const s32 old = nn::os::AtomicRef<s32>(L.recordCount).fetch_add(n, nn::os::MemoryOrder_Relaxed);
            std::memcpy(L.ppRecords + old, R.queues[q].ppRecords, static_cast<usize>(n) * sizeof(ShapeListRecord*));
        }
    }

    if (model.pQueryBlock != nullptr && model.pQueryBlock->nearViews != 0) {
        QueryBlockPushList& P = *static_cast<QueryBlockPushList*>(pipeline.pOcclusionQuery);
        auto push = [&](const void* pObj) {
            const s32 i = nn::os::AtomicRef<s32>(P.count).fetch_add(1, nn::os::MemoryOrder_Relaxed);
            if (i < P.capacity) P.ppEntries[i] = pObj;
        };
        if (model.pInstanceSet == nullptr) {
            push(model.pQueryBlock);
        } else {
            const ModelInstanceSet& set = *model.pInstanceSet;
            for (u32 i = 0; i < set.liveEnd; ++i) {
                const ModelInstance& I = *set.ppInstances[i];
                if ((I.flags & ModelInstanceFlag::kEntryFrom90) && I.pConditionalBlock != nullptr &&
                    I.pConditionalBlock->nearViews != 0) {
                    push(I.pConditionalBlock);
                }
            }
        }
    }
}

void CullCpuShapesBlocks(ModelUnit& m, const RenderPipeline& pipeline, const ModelView* pViews, s32 count, ModelEvent& rec) {
    m.frame = pipeline.frame;
    if ((m.state >> BlocksState::kPreUpdateBit) & 1u) {
        m.PreUpdate(pipeline);
        m.state &= static_cast<u16>(~(1u << BlocksState::kPreUpdateBit));
    }
    // (the class's own update inline: the billboard rows' scratch is the event's record)
    if (m.HasOwnBlocksUpdate()) UpdateModelBlocks(m, pViews, count, rec);
    else m.UpdateBlocks(pipeline, pViews, count);
    if ((m.state >> BlocksState::kEventBit) & 1u) {
        if (m.HasListeners()) {
            rec.kind = ModelEventKind::Blocks;
            rec.pModel = &m;
            rec.pInstance = nullptr;
            rec.unk18 = 0;
            rec.viewIndex = -1;
            rec.pCamera = nullptr;
            rec.pSphere = rec.pBoxMin = rec.pBoxMax = nullptr;
            m.Invoke(rec);
        }
    }
    m.state &= BlocksState::kEndClear;
}

void UpdateModelBlocks(ModelUnit& m, const ModelView* pViews, s32 count,
                       ModelEvent& rec) {
    const u32 cur = m.ring & nn::g3d::RingState::CopyMask;
    if (m.pInstanceSet == nullptr) {
        if (m.billboard == ModelUnit::Billboard_Model && count >= 1) {
            for (s32 i = 0; i < count; ++i) {
                const ModelView& v = pViews[i];
                if (!((m.viewResult >> (v.viewIndex & 31)) & 1u)) continue;
                const f32(*r)[4] = v.ppCameras[m.pMaterialSet->cameraIndex]->view.m;
                nn::util::MatrixColumnMajor4x3f camera;
                for (s32 c = 0; c < 4; ++c) camera.c[c] = {r[0][c], r[1][c], r[2][c], 0.0f};
                std::memcpy(&rec.unk04, &camera.c[0].y, 4);
                std::memcpy(&rec.unk24, &camera.c[2].y, 4);
                m.GetModelObj().CalculateView(v.viewIndex, camera, cur);
            }
        }
        u32 lod = 0;
        for (s32 i = 0; i < count; ++i) {
            const u32 idx = pViews[i].viewIndex;
            lod |= static_cast<u32>(m.pLodBlocks[idx].record.lod) << ((idx << 2) & 31);
        }
        const u32 s = (agl::s_pFrameCounter->frame & 1u) << 4;
        const u32 mask = 0xffffu << s;
        lod <<= s;
        if ((mask & m.lodMask) != lod) {
            m.lodMask = (m.lodMask & ~mask) | (lod & mask);
            m.placementFlags |= static_cast<u16>(1u << BlocksPlacement::kLodMaskBit);
        }
        m.UpdateUnits();
    }
    u32 h = m.ring;
    if ((h >> (4u | (h & 3u))) & 1u) {
        m.ring = static_cast<u16>(h & ~(0x10u << cur));
        const s32 n = m.GetShapeCount();
        for (u32 s = 0; n >= 1 && s < static_cast<u32>(n); ++s) {
            ShapeListItem* pShape = m.ppShapes[s];
            ShapeCopyRecord& srec = m.pShapeRecords[s];
            u32 pending = srec.copyMask;
            const u32 bit = 1u << cur;
            if (pShape != nullptr && (pending & bit)) {
                reinterpret_cast<SetupShapeItem*>(pShape)->RecordBindingCaches(static_cast<s32>(cur));
                pending = srec.copyMask & (bit ^ 0xffu);
                srec.copyMask = static_cast<u8>(pending);
            }
            h = m.ring;
            m.ring = static_cast<u16>(((pending & 7u) << 4) | h);
            BlocksShapeRefresh(m.pShapeEntries[s], srec, h);
        }
    }
    h = m.ring;
    if ((h >> ((h & 3u) + 7u)) & 1u) {
        m.ring = static_cast<u16>(h & ~(0x80u << cur));
        const s32 n = m.GetMaterialCount();
        for (u32 i = 0; n >= 1 && i < static_cast<u32>(n); ++i) {
            m.GetModelObj().GetMaterial(static_cast<s32>(i))->CalculateMaterial(static_cast<s32>(cur));
        }
    }
}

namespace {
constexpr s32 MaxCullViews = 32;
}

void CullModel(ModelUnit& model, u32 flags, ModelView* pViews, u32 viewCount, const RenderPipeline& pipeline, u32 arena) {
    ShapePrepareFrame frame;
    const nn::g3d::ShapeMemberTable members = ReadShapeMembers();
    const u32 entry = PrepareCpuShapes(model, flags, pViews, viewCount, pipeline, members, frame);

    ModelViewRecord records[MaxCullViews + 1];
    const s32 count = static_cast<s32>(viewCount);
    model.viewResult = CallModelViews(entry, model, pViews, count, records, pipeline, frame.viewMask, frame.flags,
                                      static_cast<s32>(arena));

    u32 taken = CullCpuShapesCubeFaces(model, pipeline, frame.viewTests);
    if (model.pMaterialSet->passFlagsAny != 0 && model.pManager != nullptr) {
        taken |= model.pManager->SubmitShadowLists(model);
    }
    if (model.viewResult != 0) CullCpuShapesShapeLists(model, records, pipeline, arena);

    if (model.viewResult != 0 || (taken & 1u) != 0) {
        CullCpuShapesBlocks(model, pipeline, pViews, count, frame.event);
    } else {
        model.state &= BlocksState::kEndClear;
    }
}

nn::g3d::ShapeMemberTable ReadShapeMembers() {
    const agl::UniformBlockMember* pMembers = GetSceneViewLayout().shapeBlock.GetLayout()->pMembers;
    nn::g3d::ShapeMemberTable table;
    for (s32 k = 0; k < nn::g3d::ShapeMemberTable::MemberCount; ++k) table.offset[k] = pMembers[k].offset;
    return table;
}

// ---- ModelUnit: the cull's functions of the class's own ---------------------

const ModelUnit* ModelUnit::CastOwn(const void* pType) const {
    if (pType == engine::MakeTypeObject(engine::pModelUnitType, engine::pModelUnitTypeVtable)) return this;
    return pType == engine::MakeTypeObject(engine::pModelUnitBaseType, engine::pModelUnitBaseTypeVtable) ? this : nullptr;
}

const ModelUnit* ModelUnit::AsPlacementModel() const {
    return Cast(engine::MakeTypeObject(engine::pModelUnitType, engine::pModelUnitTypeVtable));
}

ModelUnit* CastModelUnit(ModelUnit* pUnit) { return pUnit != nullptr ? const_cast<ModelUnit*>(pUnit->AsPlacementModel()) : nullptr; }

u32 ModelUnit::CullCubeFacesOwn(ModelCubeFaceSet& set, bool viewTests) { return CullModelCubeFaces(*this, set, viewTests); }

void ModelUnit::StepAnimOwn(const RenderPipeline& pipeline, u32, u32, const ModelView*, u32) {
    StepModelAnim(*this, pipeline.clockStep);
}

void ModelUnit::UpdateShapeSpheresOwn() { UpdateModelShapeSpheres(*this); }

bool ModelUnit::NeedsShapeSpheres() const {
    return ((state >> ShapeModelState::kSpheresDirtyBit) & 1u) && HasInlineSphere();
}

void ModelUnit::UpdateUnitsOwn() { UpdateModelUnits(*this); }

}  // namespace gsys
