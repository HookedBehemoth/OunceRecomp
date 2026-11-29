#include "gsys/gsys_ShapeCull.h"

#include <cmath>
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

inline f32 Max2PropagateNaN(f32 a, f32 b) {
    if (std::isnan(a)) return a;
    if (std::isnan(b)) return b;
    return a > b ? a : b;
}

inline f32 Max4PropagateNaN(const f32 v[4]) {
    return Max2PropagateNaN(Max2PropagateNaN(v[0], v[1]), Max2PropagateNaN(v[2], v[3]));
}

inline u64 Lsl64(u64 v, u32 s) { return v << (s & 63u); }
inline u64 Lsr64(u64 v, u32 s) { return v >> (s & 63u); }
inline u32 UremSafe(u32 a, u32 b) { return a - (b ? a / b : 0u) * b; }

inline void CopySphere(ShapeSphere& dst, const ShapeSphere& src) { std::memcpy(&dst, &src, sizeof dst); }

void CenterThrough(const f32* pM, const f32* pSph, f32 out[4]) {
    for (s32 i = 0; i < 4; ++i) {
        f32 v = pM[i] * pSph[0];
        v = std::fma(pM[4 + i], pSph[1], v);
        v = std::fma(pM[8 + i], pSph[2], v);
        out[i] = v + pM[12 + i];
    }
}

f32 MaxColumnLength(const f32* pM) {
    f32 best = 0.0f;
    for (s32 c = 0; c < 3; ++c) {
        const f32* pCol = pM + 4 * c;
        const f32 q = std::fma(pCol[2], pCol[2], std::fma(pCol[1], pCol[1], pCol[0] * pCol[0]));
        if (q > best) best = q;
    }
    return std::sqrt(best);
}

// ---- Region A helpers -------------------------------------------------------

void ReportModelEvent(ShapePrepareModel& model, ShapePrepareFrame& fr) {
    const u32 has = model.EventSinkHasListeners(model.pEventSink->hasListeners);
    if (!(has & 1u)) return;
    ShapeEventRecord& r = fr.event;
    r.kind = ShapeEventKind::kModel;
    r.pModel = &model;
    r.pInstance = nullptr;
    r.unk18 = 0;
    r.unk28 = r.unk30 = r.unk38 = r.unk40 = 0;
    r.unk20 = -1;
    model.EventSinkInvoke(model.pEventSink->invoke, &r);
}

void AnimListStep(ShapePrepareModel& model, AnimController& a, AnimItem* const* ppList, u32 n, f32 step) {
    for (u32 i = 0; i < n; ++i) {
        AnimItem* pT = ppList[i];
        if (&model == a.pOwner) {
            pT->pParam->step = step;
            AnimParam* pP = pT->pParam;
            const f32 s0 = pP->value + pP->step;
            pP->value = pT->EvalParam(pP->function, s0, pP->unk04, pP->unk08, pP->functionArg);
            pT->StepOwner(pT->pVtable->ownerStep);
        }
        pT->Apply(pT->pVtable->apply, &model);
    }
}

void AnimStepDefault(ShapePrepareModel& model, ShapeCullContext& ctx) {
    AnimController* pA = model.pAnim;
    if (!pA) return;
    if (!((pA->flags >> AnimFlag::kEnabledBit) & 1u)) return;
    const f32 step = ctx.timeStep * pA->rate;
    if (!((pA->flags >> AnimFlag::kSkipList0Bit) & 1u) && pA->list0Count >= 1) {
        AnimListStep(model, *pA, pA->ppList0, static_cast<u32>(pA->list0Count), step);
        model.state = static_cast<u16>(model.state | ShapeModelState::kAnimStepped);
    }
    if (pA->list1Count >= 1 && !((pA->flags >> AnimFlag::kSkipList1Bit) & 1u)) {
        AnimListStep(model, *pA, pA->ppList1, static_cast<u32>(pA->list1Count), step);
        const u32 h = model.cycle;
        const u32 kept = h & ~ShapeModelCycle::kStepBits;
        const u32 n = (h >> ShapeModelCycle::kLengthShift) & ShapeModelCycle::kLengthMask;
        const u32 low = ~(0xffffffffu << n);
        model.cycle = static_cast<u16>(kept | (low << ShapeModelCycle::kStepBitsShift));
    }
    if (pA->list2Count >= 1 && !((pA->flags >> AnimFlag::kSkipList2Bit) & 1u)) {
        AnimListStep(model, *pA, pA->ppList2, static_cast<u32>(pA->list2Count), step);
    }
}

void AddModelOffset(const ShapePrepareModel& model, f32 v[4]) {
    const f32 o[4] = {model.offset[0], model.offset[1], model.offset[2], 0.0f};
    for (s32 i = 0; i < 4; ++i) v[i] += o[i];
}

void OffsetLodBoxes(const ShapePrepareModel& model, const ShapeWorldEntry& e, u32 k, sead::CullBox*& pBox) {
    const u32 n = e.pResource->pLods[k].boxCount;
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
    } while (j < e.pResource->pLods[k].boxCount);
}

void UpdateShapeWorld(ShapePrepareModel& model, u32 idx, const ShapeDef* pDef, bool first) {
    ShapeWorldEntry& e = model.pShapeEntries[idx];
    const MatrixBuffer& mb = *model.pMatrices;
    UpdateShapeWorldSphere(e, mb);
    ShapeSphere* pRec = e.pWorldSphere;
    if ((model.placementFlags >> ShapePlacementFlag::kAddOffsetBit) & 1u) AddModelOffset(model, pRec->center);
    ShapeSphere& acc = *model.pSphereAccumulator;
    if (first) {
        ShapeSphere t;
        std::memcpy(&t, pRec, sizeof t);
        std::memcpy(&acc, &t, sizeof t);
    } else {
        MergeShapeSphere(acc, acc, *pRec);
    }
    sead::CullBox* pBoxes = e.pWorldBoxes;
    if (pBoxes != nullptr && (pDef->flags & ShapeItemFlag::kWorldBoxes) != 0) {
        const u32 n = e.pResource->lodCount;
        if (n != 0) {
            ShapeWorldBoxesDesc desc{};
            desc.pLods = e.pResource->pLods;
            desc.pLocalBoxes = e.pResource->pLocalBoxes;
            desc.rigidMatrix = e.pResource->rigidMatrix;
            desc.skinned = e.pResource->skinned;
            desc.lodCount = e.pResource->lodCount;
            sead::CullBox* pBox = pBoxes;
            u32 k = 0;
            do {
                UpdateSubmeshWorldBoxes(pBoxes, desc, mb.pMatrices, static_cast<s32>(k));
                if ((model.placementFlags >> ShapePlacementFlag::kAddOffsetBit) & 1u) OffsetLodBoxes(model, e, k, pBox);
                ++k;
            } while (k != n);
        }
    }
}

void UpdateShapeSpheres(ShapePrepareModel& model, u32 state, const ShapePrepareGlobals& g) {
    if (model.pVtable->shapeSpheresUpdate != g.defaultShapeSpheresUpdate) {
        model.UpdateShapeSpheres(model.pVtable->shapeSpheresUpdate);
        return;
    }
    model.state = static_cast<u16>(state & ~ShapeModelState::kSpheresDirty);
    if (model.shapeCount == 0) return;
    bool first = true;
    u64 i = 0;
    do {
        const u32 entry = model.pShapeList[i];
        const ShapeDef* pD0 = nullptr;
        if (model.pVtable->shapeDefGet == g.defaultShapeDefGet) {
            pD0 = model.ppShapeDefs[entry];
        } else {
            pD0 = model.GetShapeDef(model.pVtable->shapeDefGet, entry);
        }
        const u32 idx = pD0->entryIndex;
        const ShapeDef* pDef = model.ppShapeDefs[idx];
        UpdateShapeWorld(model, idx, pDef, first);
        for (const ShapeLink* pL = model.pShapeEntries[idx].pResource->pLinks->pFirst; pL; pL = pL->pNext) {
            const u32 li = pL->pTarget->shapeIndex;
            UpdateShapeWorld(model, li, model.ppShapeDefs[li], false);
        }
        ++i;
        first = false;
    } while (i < model.shapeCount);
    const ShapeSphere& acc = *model.pSphereAccumulator;
    f32* pS = model.pSphere;
    pS[0] = acc.center[0];
    pS[1] = acc.center[1];
    pS[2] = acc.center[2];
    model.pSphere[3] = acc.radius;
}

void InstanceSlotCopy(SetInstance& I, u32 flags, const ShapePrepareGlobals& g) {
    InstanceBufferView v{};
    const u32 state = I.slotState;
    v.pSlotState = &I.slotState;
    v.pBuffer = I.pBuffer;
    const u32 N = (state >> InstanceSlot::kCountShift) & InstanceSlot::kCountMask;
    v.firstElement = static_cast<u64>(N) * static_cast<u64>(I.bufferIndex);
    v.pDirtyMask = &I.dirtyMask;
    u32 w10 = (state & (0xffffu & ~InstanceSlot::kCurrentMask)) | UremSafe((state & InstanceSlot::kCurrentMask) + 1u, N);
    I.slotState = static_cast<u16>(w10);
    if ((flags >> SetInstanceFlag::kMemberWritesBit) & 1u) {
        I.WriteMember0(v, 0, g.member0WriterArg);
        I.WriteMember(v, 5, g.memberWriterArg, *v.pSlotState & InstanceSlot::kCurrentMask);
        I.WriteMember(v, 7, g.memberWriterArg, *v.pSlotState & InstanceSlot::kCurrentMask);
        w10 = *v.pSlotState;
    }
    const u32 cur = w10 & InstanceSlot::kCurrentMask;
    u64 mask = *v.pDirtyMask;
    const u32 n = (w10 >> InstanceSlot::kCountShift) & InstanceSlot::kCountMask;
    const u32 s = (cur * 2u) | ((w10 & InstanceSlot::kCurrentMask) << 4);
    const u64 x20 = Lsl64(kInstanceSlotDirtyMask, s);
    if ((x20 & mask) == 0 || n < 2) return;
    u32 k = 1;
    u32 j = cur - 1u;
    const InstanceMemberLayout& L = *g.pMemberLayout;
    for (;;) {
        const u32 wrap = k > cur ? n : 0u;
        const u32 prev = wrap + j;
        const u32 s2 = prev * kInstanceMemberCount;
        const u32 fresh = static_cast<u32>(Lsr64(mask, s)) & ~static_cast<u32>(Lsr64(mask, s2));
        if (fresh & kInstanceSlotDirtyMask) {
            InstanceBuffer* pB = v.pBuffer;
            const u32 isrc = j + wrap + static_cast<u32>(v.firstElement);
            u8* pBase = pB->pCpuMap;
            u32 a = pB->elementSize;
            const u32 align1 = pB->GetAlignment(pB->pVtable->alignment);
            const u32 align2 = pB->GetAlignment(pB->pVtable->alignment);
            a = (a + align1 - 1u) & (0u - align2);
            u8* pSrc = reinterpret_cast<u8*>(reinterpret_cast<std::uintptr_t>(pBase) +
                                             static_cast<u64>(a) * static_cast<u64>(static_cast<s64>(static_cast<s32>(isrc))));
            pB = v.pBuffer;
            const u32 idst = static_cast<u32>(v.firstElement) + cur;
            pBase = pB->pCpuMap;
            a = pB->elementSize;
            const u32 align3 = pB->GetAlignment(pB->pVtable->alignment);
            const u32 align4 = pB->GetAlignment(pB->pVtable->alignment);
            a = (a + align3 - 1u) & (0u - align4);
            u8* pDst = reinterpret_cast<u8*>(reinterpret_cast<std::uintptr_t>(pBase) +
                                             static_cast<u64>(a) * static_cast<u64>(static_cast<s64>(static_cast<s32>(idst))));
            u64* pMp = v.pDirtyMask;
            mask = *pMp;
            struct Member {
                s32 offset;
                u32 size;
            };
            const Member mem[kInstanceScalarMembers] = {
                {L.memberOffset[0], 0x30}, {L.memberOffset[1], 4},  {L.memberOffset[2], 4}, {L.memberOffset[3], 4},
                {L.memberOffset[4], 4},    {L.memberOffset[5], 12}, {L.memberOffset[6], 4}, {L.memberOffset[7], 12},
                {L.memberOffset[8], 4},    {L.memberOffset[9], 4},
            };
            for (u32 b = 0; b < kInstanceScalarMembers; ++b) {
                if ((Lsr64(mask, s2) >> b) & 1u) continue;
                const u64 bit = Lsl64(1ull << b, s);
                if (!(mask & bit)) continue;
                const s64 o = mem[b].offset;
                if (b == 0) {
                    std::memmove(pDst + o, pSrc + o, 0x30);
                } else if (mem[b].size == 12) {
                    u64 lo = 0;
                    u32 hi = 0;
                    std::memcpy(&lo, pSrc + o, 8);
                    std::memcpy(&hi, pSrc + o + 8, 4);
                    std::memcpy(pDst + o + 8, &hi, 4);
                    std::memcpy(pDst + o, &lo, 8);
                } else {
                    u32 w = 0;
                    std::memcpy(&w, pSrc + o, 4);
                    std::memcpy(pDst + o, &w, 4);
                }
                *pMp &= ~bit;
                mask = *pMp;
            }
            for (u32 b = kInstanceScalarMembers; b < kInstanceMemberCount; ++b) {
                const u64 bit = Lsl64(1ull << b, s);
                if (!(mask & bit)) continue;
                if (mask & Lsl64(1ull << b, s2)) continue;
                const s64 o =
                    static_cast<s64>(static_cast<s32>(L.vecMemberOffset + static_cast<s32>(0x10u * (b - kInstanceScalarMembers))));
                u64 q[2];
                std::memcpy(q, pSrc + o, 16);
                std::memcpy(pDst + o, q, 16);
                *pMp &= ~bit;
                if (b != kInstanceMemberCount - 1u) mask = *pMp;
            }
            pB = v.pBuffer;
            const u32 h48 = pB->unk48;
            const u32 b4a = pB->unk4a;
            const u32 size = pB->elementSize;
            const u32 a1 = pB->GetAlignment(pB->pVtable->alignment);
            const u32 a2 = pB->GetAlignment(pB->pVtable->alignment);
            const u64 pool = pB->pool;
            if (pool != 0) {
                const u64 sz = pB->elementSize;
                const u64 poolBase = pB->poolOffset;
                const u32 poolFlags = pB->GetPoolFlags(g.nvnPoolGetFlags, pool);
                if ((poolFlags >> kMemoryPoolCpuCachedBit) & 1u) {
                    const u32 idx = (b4a >> 4) * h48 + idst;
                    const u32 stride = (size + a1 - 1u) & (0u - a2);
                    const u64 addr =
                        static_cast<u64>(stride) * static_cast<u64>(static_cast<s64>(static_cast<s32>(idx))) + poolBase;
                    const u64 x1 = addr & ~0x3full;
                    const u64 x8 = (sz + addr + 0x3fu) & ~0x3full;
                    pB->FlushPool(g.nvnPoolFlush, pool, x1, x8 - x1);
                }
            }
            mask = *v.pDirtyMask;
            if ((mask & x20) == 0) return;
        }
        ++k;
        --j;
        if (n == k) return;
    }
}

void UpdateInstanceSet(ShapePrepareModel& model, ShapePrepareInstanceSet& X, ShapePrepareGlobals& g,
                       ShapePrepareFrame& fr) {
    const ShapePrepareGlobals& gc = g;
    u32 setFlags = X.flags;
    if ((setFlags >> ShapeInstanceSetFlag::kDoneBit) & 1u) {
        X.liveEnd = X.liveEndNext;
        model.state = static_cast<u16>(model.state & ~ShapeModelState::kAnimStepped);
        return;
    }
    ShapePrepareModel* pM = X.pModel;
    ShapeEventRecord& r = fr.event;
    r.unk18 = 0;
    r.unk28 = r.unk30 = r.unk38 = r.unk40 = 0;
    r.kind = ShapeEventKind::kInstance;
    r.unk20 = -1;
    r.pModel = pM;
    r.pInstance = nullptr;
    if (pM->state & ShapeModelState::kScaleRows) {
        f32 sc[3] = {};
        pM->GetInstanceSetScale(pM->pVtable->instanceSetScale, &X.rows[0], sc, 0);
        const f32 s0 = sc[0], s1 = sc[1], s2 = sc[2];
        setFlags = X.flags | ShapeInstanceSetFlag::kRebuildAll;
        pM = X.pModel;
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
    if (!(g.castTypeGuard & 1u)) {
        if (pM->AcquireGuard(&g.castTypeGuard)) {
            g.castType = g.castTypeBase + 0x10;
            pM->ReleaseGuard(&g.castTypeGuard);
        }
    }
    u32 mode = setFlags & ShapeInstanceSetFlag::kRebuildAll;
    const ShapePrepareModel* pCast = nullptr;
    if (pM->pVtable->cast == gc.defaultCast) {
        if (!(g.castTypeGuard & 1u)) {
            if (pM->AcquireGuard(&g.castTypeGuard)) {
                g.castType = g.castTypeBase + 0x10;
                pM->ReleaseGuard(&g.castTypeGuard);
            }
        }
        pCast = pM;
    } else {
        pCast = pM->CastModel(pM->pVtable->cast, gc.castTypeAddress);
    }
    if (pCast != nullptr) mode |= (pCast->placementFlags >> 4) & (ShapePlacementFlag::kWorldMatrixMode >> 4);
    pM = X.pModel;
    u32 listeners = 0;
    if (pM->pEventSink->hasListeners == gc.defaultHasListeners) {
        listeners = 1;
    } else {
        listeners = pM->EventSinkHasListeners(pM->pEventSink->hasListeners);
    }

    const u32 count = X.instanceCount;
    X.liveEndNext = 0;
    X.liveCount = 0;
    X.boxMin[0] = X.boxMin[1] = X.boxMin[2] = F32FromBits(0x7f7fffffu);
    X.boxMax[0] = X.boxMax[1] = X.boxMax[2] = F32FromBits(0xff7fffffu);
    u32 noneEv = 1, noneSet = 1;
    if (count == 0) {
        X.liveEnd = 0;
        X.sphere[0] = X.sphere[1] = X.sphere[2] = X.sphere[3] = 0.0f;
    } else {
        f32 s1 = F32FromBits(0x7f7fffffu), s5 = F32FromBits(0xff7fffffu);
        f32 s2 = s1, s0 = s1, s4 = s5, s3 = s5;
        u32 w8 = 0;
        u64 k = 0;
        u32 ev = 0, set = 0;
        do {
            SetInstance& I = *X.ppInstances[k];
            ++k;
            u32 iflags = I.flags;
            if (!((iflags >> SetInstanceFlag::kLiveBit) & 1u)) continue;
            if ((iflags & SetInstanceFlag::kEvent) != 0 && (listeners & 1u)) {
                r.pInstance = &I;
                ShapePrepareModel* pMod = X.pModel;
                const u64 fn = pMod->pEventSink->invoke;
                if (fn != gc.defaultEventInvoke) {
                    pMod->EventSinkInvoke(fn, &r);
                } else if (pMod->listenerObject != 0) {
                    u64 f = pMod->listenerFunction;
                    const u64 adj = pMod->listenerAdjust;
                    const u64 virt = adj & 1u;
                    if ((virt | f) != 0) {
                        const u64 obj = pMod->listenerObject + static_cast<u64>(static_cast<s64>(adj) >> 1);
                        if (virt) f = pMod->ResolveMemberTarget(obj, f);
                        if (f == gc.defaultListenerFunction) {
                            pMod->InvokeDefaultListener(obj, &r);
                        } else {
                            pMod->InvokeMember(f, obj, &r);
                        }
                    }
                }
                iflags = I.flags;
                ++ev;
            }
            const u32 rebuild = ((iflags >> SetInstanceFlag::kWorldDirtyBit) & 1u) ? 1u : (mode & 1u);
            if (rebuild) {
                ShapePrepareModel* pMod = X.pModel;
                f32* pSp = pMod->pSphere;
                I.SetWorldMatrixFull(pSp, &pMod->pInstanceSet->rows[0], mode >> 3, pSp[3]);
            } else if ((iflags >> SetInstanceFlag::kSlotCopyBit) & 1u) {
                InstanceSlotCopy(I, iflags, gc);
                I.flags = static_cast<u16>(I.flags & ~SetInstanceFlag::kSlotCopy);
            }
            const f32* pC = I.pWorldSphere;
            const f32 cx = pC[0], cy = pC[1], cz = pC[2], cr = pC[3];
            s0 = X.boxMin[0];
            s1 = cx - cr;
            if (s0 > s1) s0 = s1, X.boxMin[0] = s1;
            s2 = X.boxMin[1];
            s1 = cy - cr;
            if (s2 > s1) s2 = s1, X.boxMin[1] = s1;
            s1 = X.boxMin[2];
            f32 s7 = cz - cr;
            if (s1 > s7) s1 = s7, X.boxMin[2] = s7;
            s7 = cr + cx;
            s3 = X.boxMax[0];
            if (s3 < s7) s3 = s7, X.boxMax[0] = s7;
            s7 = cr + cy;
            s4 = X.boxMax[1];
            if (s4 < s7) s4 = s7, X.boxMax[1] = s7;
            const f32 s6 = cr + cz;
            s5 = X.boxMax[2];
            if (s5 < s6) s5 = s6, X.boxMax[2] = s6;
            set += rebuild;
            X.liveEndNext = static_cast<u16>(k);
            X.liveCount = static_cast<u16>(X.liveCount + 1u);
            w8 = static_cast<u32>(k);
        } while (k != count);
        X.liveEnd = static_cast<u16>(w8);
        noneEv = ev == 0 ? 1u : 0u;
        noneSet = set == 0 ? 1u : 0u;
        if (s0 > s3 || s2 > s4 || s1 > s5) {
            X.sphere[0] = X.sphere[1] = X.sphere[2] = X.sphere[3] = 0.0f;
        } else {
            const f32 s16 = s4 + s2, dy = s4 - s2;
            const f32 s6 = s3 + s0, dx = s3 - s0;
            const f32 s17 = s5 + s1, dz = s5 - s1;
            const f32 dy2 = dy * dy;
            X.sphere[0] = s6 * 0.5f;
            X.sphere[1] = s16 * 0.5f;
            f32 q = std::fma(dx, dx, dy2);
            q = std::fma(dz, dz, q);
            X.sphere[2] = s17 * 0.5f;
            X.sphere[3] = std::sqrt(q) * 0.5f;
        }
    }
    const u32 b = X.flags;
    const u32 kept = b & static_cast<u8>(~(ShapeInstanceSetFlag::kRebuildAll | ShapeInstanceSetFlag::kUnk3));
    const u32 pending = noneEv & ((b >> ShapeInstanceSetFlag::kPendingBit) & 1u);
    X.flags = static_cast<u8>((pending & noneSet) ? (kept | ShapeInstanceSetFlag::kDone) : kept);
    model.state = static_cast<u16>(model.state & ~ShapeModelState::kAnimStepped);
}

// ---- Region E2 helpers ------------------------------------------------------

ShapeListItem* FetchShapeItem(const ShapeListModel& model, u32 k, const ShapeListGlobals& g) {
    const u16 idx = model.pShapeIndices[k];
    if (model.shapeAt == g.defaultShapeAt) return model.ppShapes[idx];
    return model.GetShapeItem(model.shapeAt, idx);
}

void ShapeItemSphere(const ShapeListItem& si, const ShapeListGlobals& g, f32 sph[4]) {
    sph[0] = sph[1] = sph[2] = sph[3] = 0.0f;
    const ShapeListItemModel& m2 = *si.pModel;
    if (!m2.sphereInline) {
        std::memcpy(sph, m2.pSphere, 16);
        return;
    }
    if (si.pVtable->sphere != g.defaultSphere) {
        si.GetSphere(sph);
        return;
    }
    const f32* pRec = m2.pShapeEntries[si.entryIndex].pWorldSphere;
    sph[0] = pRec[0];
    sph[1] = pRec[1];
    sph[2] = pRec[2];
    sph[3] = pRec[4];
}

u32 ShapeCascadeBits(const ShapeListItem& si, const ShapeListContext& ctx, const ShapeListGlobals& g, u32 view, u32 T,
                     u32 a5) {
    s32 n = 0;
    bool multi = false;
    if (si.pVtable->partCount != g.defaultPartCount) {
        n = si.GetPartCount(0);
        multi = true;
    } else if (si.pSlots->pFshp->lodCount != 0) {
        n = si.pModel->pShapeEntries[si.entryIndex].pFshp->pLodMeshes[0].submeshCount;
        multi = true;
    }
    const u32 shadowIdx = view < ctx.shadows.setCount ? view : 0u;
    const u8 unk2b0 = ctx.pShadowUnk2b0 ? ctx.pShadowUnk2b0[shadowIdx] : 0u;
    if (multi && n >= 2 && unk2b0 != 2) {
        const f32 fmax = F32FromBits(0x7f7fffffu), fmin = F32FromBits(0xff7fffffu);
        f32 box[6] = {fmax, fmax, fmax, fmin, fmin, fmin};
        u32 bits = 0;
        s32 p = 0;
        do {
            si.GetPartBox(0, p, box);
            const u32 activeMask = (T & 0xfu) << ModelViewMask::kCascade0Bit;
            const u32 res = TestModelCascadeBox(ctx.shadows, 1.0f, view, box, activeMask, a5);
            bits |= (res >> ModelViewMask::kCascade0Bit) & 0xffu;
            ++p;
        } while (n != p);
        return bits;
    }
    f32 sph[4];
    ShapeItemSphere(si, g, sph);
    const u32 activeMask = (T & 0xfu) << ModelViewMask::kCascade0Bit;
    const u32 res = TestModelCascadeSphere(ctx.shadows, view, activeMask, sph, a5);
    return (res >> ModelViewMask::kCascade0Bit) & 0xffu;
}

u16 ShapeRecordState(const ShapeListItem& si, u32 nib6) {
    const u32 b10 = si.pModel->pParams->pMaterials[si.materialIndex].stateClass & 0xfu;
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

BlocksShapeSlot* BlocksSlotAt(const BlocksShapeItem& item, u32 copy, u32 k) {
    const u32 i = item.perView ? copy + k * item.viewStride : copy;
    return item.pSlots ? &item.pSlots[static_cast<s64>(static_cast<s32>(i))] : nullptr;
}

void BlocksPlacementWrite(BlocksModel& m, BlocksShapeItem& item, BlocksShapeRecord& rec, s32 member,
                          const u32* pWords, u32 nWords, const BlocksGlobals& g) {
    const u32 cur = m.ring & nn::g3d::RingState::CopyMask;
    const u64 off = static_cast<u64>(g.members.offset[member]);
    for (u32 k = 0; k < item.copyCount; ++k) {
        BlocksShapeSlot* pSlot = BlocksSlotAt(item, cur, k);
        u8* pBlk = pSlot ? pSlot->Map() : nullptr;
        if (pBlk != nullptr) std::memcpy(pBlk + off, pWords, 4u * nWords);
        if (pSlot) {
            pSlot->Flush(0, 0x100);
            pSlot->Release();
        }
    }
    rec.dirty = BlocksMarkOtherCopies(rec.dirty, member, cur);
}

void BlocksUnitUpdate(BlocksModel& m, const BlocksGlobals& g) {
    const u32 ring = m.ring;
    if (m.placementFlags & BlocksPlacement::kAny) {
        const s32 n = m.pVtable->shapeCount == g.defaultShapeCount ? static_cast<s32>(m.shapeCount)
                                                                   : m.CountCall(m.pVtable->shapeCount);
        for (u32 s = 0; n >= 1 && s < static_cast<u32>(n); ++s) {
            BlocksShapeItem& item = m.pItems[s];
            BlocksShapeRecord& rec = m.pRecords[s];
            if ((m.placementFlags >> BlocksPlacement::kOffsetBit) & 1u) {
                BlocksPlacementWrite(m, item, rec, nn::g3d::ShapeMemberTable::Member_Offset, m.offset, 3, g);
            }
            if ((m.placementFlags >> BlocksPlacement::kTranslationBit) & 1u) {
                BlocksPlacementWrite(m, item, rec, nn::g3d::ShapeMemberTable::Member_Translation, m.translation, 3, g);
            }
            if ((m.placementFlags >> BlocksPlacement::kLodMaskBit) & 1u) {
                const u32 w = m.lodMask;
                BlocksPlacementWrite(m, item, rec, 8, &w, 1, g);
            }
        }
        m.placementFlags &= BlocksPlacement::kClear;
        const u32 h = m.ring;
        const u32 written = ~(0xffffffffu << ((h >> nn::g3d::RingState::CountShift) & 3u));
        m.ring = static_cast<u16>((h & 0xffffff8fu) | (written << nn::g3d::RingState::WrittenShift));
    }
    m.WriteSkeletonPalette(m.pShapeModel, ring & nn::g3d::RingState::CopyMask);
    m.WriteWorldUnits(m.pShapeModel, ring & nn::g3d::RingState::CopyMask);
}

void BlocksMemberCopy(u8* pDst, const u8* pSrc, s32 b, const nn::g3d::ShapeMemberTable& tab) {
    const s64 o = static_cast<s64>(static_cast<s32>(tab.offset[b]));
    if (b == nn::g3d::ShapeMemberTable::Member_World) std::memmove(pDst + o, pSrc + o, 0x30);
    else std::memcpy(pDst + o, pSrc + o, nn::g3d::ShapeMemberTable::SingleMemberBytes[b]);
}

void BlocksShapeRefresh(BlocksShapeItem& item, BlocksShapeRecord& rec, u32 h, const BlocksGlobals& g) {
    const u32 cur = h & nn::g3d::RingState::CopyMask;
    const u32 count = (h >> nn::g3d::RingState::CountShift) & 3u;
    const u32 sh = (cur << 1) | ((h & 3u) << 4);
    const u64 curStale = Lsl64(nn::g3d::ShapeMemberTable::CopyMemberBits, sh);
    u64 d = rec.dirty;
    if (!(curStale & d) || count < 2) return;
    const nn::g3d::ShapeMemberTable& tab = g.members;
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
            const u32 n = item.copyCount;
            if (n != 0) {
                s32 left = static_cast<s32>(n) - 1;
                for (u32 k = 0;; ++k) {
                    BlocksShapeSlot* pSrcSlot = BlocksSlotAt(item, other, k);
                    BlocksShapeSlot* pDstSlot = BlocksSlotAt(item, cur, k);
                    const u8* pSrc = pSrcSlot ? pSrcSlot->Map() : nullptr;
                    u8* pDst = pDstSlot ? pDstSlot->Map() : nullptr;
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
                    if (pDstSlot) {
                        pDstSlot->Flush(0, 0x100);
                        pDstSlot->Release();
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
    f32 s0 = 1.0f / std::sqrt(dd);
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

void UpdateShapeWorldSphere(const ShapeWorldEntry& entry, const MatrixBuffer& mb) {
    ShapeSphere* pOut = entry.pWorldSphere;
    if (!pOut) return;
    const ShapeWorldResource* pRes = entry.pResource;
    const f32* pMats = mb.pMatrices;
    const f32* pSph = pRes->pLocalSpheres;
    if (pRes->skinned == 0) {
        const f32* pM = pMats + 16u * static_cast<u32>(pRes->rigidMatrix);
        f32 c[4];
        CenterThrough(pM, pSph, c);
        std::memcpy(pOut->center, c, sizeof c);
        pOut->radius = pSph[3] * MaxColumnLength(pM);
        return;
    }
    const u16* pIdx = pRes->pSphereMatrices;
    {
        const f32* pM = pMats + 16u * static_cast<u32>(pIdx[0]);
        f32 c[4];
        CenterThrough(pM, pSph, c);
        std::memcpy(pOut->center, c, sizeof c);
        pOut->radius = pSph[3] * MaxColumnLength(pM);
    }
    const u32 count = pRes->sphereCount;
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

void InitShapeViewRecords(u8 (&rec)[11][0xa8]) {
    const u32 one = 0x3f800000u;
    for (s32 i = 0; i < 11; ++i) {
        for (s32 k = 0; k < 3; ++k) {
            u8* p = rec[i] + 0x38 * k;
            std::memset(p + 0x00, 0, 0x18);
            p[0x1b] = 4;
            p[0x2c] = 0;
            std::memset(p + 0x30, 0, 4);
            std::memset(p + 0x17, 0, 4);
            std::memset(p + 0x1c, 0, 8);
            std::memset(p + 0x24, 0, 4);
            std::memcpy(p + 0x28, &one, 4);
        }
    }
}

u32 PrepareCpuShapes(ShapePrepareModel& model, u32 flags, const FirstView* pViews, u32 viewCount,
                     ShapeCullContext& ctx, u32 arenaSlot, ShapePrepareGlobals& g, ShapePrepareFrame& fr) {
    model.frameFlags = static_cast<u8>(model.frameFlags & ~ShapeModelFrameFlag::kUnk0);
    fr.arenaSlot = arenaSlot;
    fr.pContext = &ctx;
    fr.viewCount = viewCount;
    if (model.state & ShapeModelState::kEvent) ReportModelEvent(model, fr);

    ShapePassBits* pR = model.pPassBits;
    pR->queuesUsed = 0;
    if (pR->flags & ShapePassFlag::kRebuild) {
        model.BuildPassBits(pR);
        pR->flags = static_cast<u8>(pR->flags & ~ShapePassFlag::kRebuild);
        if (pR->viewCacheCount != 0) {
            u64 off = kShapeViewCacheFlagsOffset, i = 0;
            do {
                ++i;
                pR->pViewCaches[off] = static_cast<u8>(pR->pViewCaches[off] | ShapeViewCacheFlag::kRebuild);
                off += kShapeViewCacheSize;
            } while (i < pR->viewCacheCount);
        }
    }

    const u32 viewMask = model.viewMask & ctx.viewMask;
    const u32 F = flags & model.cullFlags;
    fr.viewMask = viewMask;
    fr.flags = F;
    if ((F >> ShapeCullFlag::kCycleStepBit) & 1u) {
        const u32 h = model.cycle;
        const u32 phase = UremSafe((h & ShapeModelCycle::kPhaseMask) + 1u,
                                   (h >> ShapeModelCycle::kLengthShift) & ShapeModelCycle::kLengthMask);
        model.cycle = static_cast<u16>((h & (0xffffu & ~ShapeModelCycle::kPhaseMask)) | phase);
    }

    fr.pViews = pViews;
    u32 state = 0;
    if (model.pVtable->animStep == g.defaultAnimStep) {
        AnimStepDefault(model, ctx);
        state = model.state;
    } else {
        model.StepAnim(model.pVtable->animStep, &ctx, F, viewMask, pViews, viewCount);
        state = model.state;
    }

    if (((state >> ShapeModelState::kSpheresDirtyBit) & 1u) && model.pSphere == model.sphereStorage) {
        UpdateShapeSpheres(model, state, g);
    }
    if (ShapePrepareInstanceSet* pX = model.pInstanceSet) {
        UpdateInstanceSet(model, *pX, g, fr);
    }

    ModelViewFlags* pY = model.pViewFlags;
    fr.pViewFlags = pY;
    if (pY != nullptr) pY->views = 0;
    InitShapeViewRecords(fr.viewRecords);

    const u32 w6 = F;
    fr.dispatchFlags[1] = static_cast<u8>((w6 >> ShapeCullFlag::kViewTestsBit) & 1u);
    const bool noCascade = (ShapeCullFlag::kViewTestsNoCascade & ~w6) == 0 && model.pInstanceSet == nullptr;
    fr.dispatchFlags[0] = noCascade ? 1u : 0u;
    u32 w8 = 0;
    if (((w6 >> ShapeCullFlag::kViewTestsBit) & 1u) &&
        ((model.pPassBits->viewFlags >> ShapePassViewFlag::kFirstViewSelectBit) & 1u)) {
        w8 = pViews->flags & (1u << ModelViewFlag::kCascadeIndexBit);
    }
    fr.dispatchFlags[2] = static_cast<u8>(w8);
    fr.viewTests = w6 & ShapeCullFlag::kViewTests;
    fr.dispatchFlags[3] = static_cast<u8>(w6 & ShapeCullFlag::kNearFlag);
    fr.dispatchFlags[4] = static_cast<u8>((w6 >> ShapeCullFlag::kQueryAllocBit) & 1u);
    fr.dispatchFlags[5] = static_cast<u8>((w6 >> ShapeCullFlag::kQueryRotateBit) & 1u);

    u32 idx = noCascade ? 0x20u : 0u;
    idx = (idx & ~0x10u) | (((w6 & ShapeCullFlag::kViewTests) >> 3) << 4);
    u32 w = (w8 != 0 ? 8u : 0u) | idx;
    w = (w & ~4u) | ((w6 & 1u) << 2);
    w = (w & ~2u) | (((w6 >> 1) & 1u) << 1);
    w = (w & ~1u) | ((w6 >> 2) & 1u);
    return w;
}

u32 ComputeModelViewsIndex(u32 F, const ViewsModel& model, const ModelView* pViews) {
    u32 i = ((F & ShapeCullFlag::kViewTestsNoCascade) == ShapeCullFlag::kViewTestsNoCascade &&
             model.pInstanceSet == nullptr)
                ? 0x20u
                : 0u;
    i |= ((F >> ShapeCullFlag::kViewTestsBit) & 1u) << 4;
    if (((F >> ShapeCullFlag::kViewTestsBit) & 1u) &&
        ((model.pParams->cullBits >> ModelViewCullBit::kCascadesBit) & 1u) &&
        ((pViews->flags >> ModelViewFlag::kCascadeIndexBit) & 1u)) {
        i |= 8u;
    }
    i |= (F & ShapeCullFlag::kNearFlag) << 2;
    i |= ((F >> ShapeCullFlag::kQueryAllocBit) & 1u) << 1;
    i |= (F >> ShapeCullFlag::kQueryRotateBit) & 1u;
    return i;
}

CubeFacesResult CullCpuShapesCubeFaces(ModelCubeModel& model, u32 viewsResult, const CubeCaptureContext& ctx,
                                       u32 viewTests, const ModelCubeGlobals& g) {
    CubeFacesResult res{};
    model.viewResult = viewsResult;
    if (!((model.paramFlags >> ModelCullFlag::kCubeFacesBit) & 1u)) return res;
    if (ctx.pFaceSet == nullptr) return res;
    if (ctx.pState == nullptr || ctx.pState->capturing != 1) return res;
    ModelCubeFaceSet& set = *ctx.pFaceSet;
    if (model.pVtable && model.pVtable->cubeCull != g.defaultCubeCull) {
        res.result = model.CullCubeFaces(set, viewTests != 0);
        return res;
    }
    res.result = RunModelCubeCull(model, set, viewTests != 0, g);
    return res;
}

u32 GetShapeItemPassWord(const ShapeListItem& si, s32 k, const ShapeListGlobals& g) {
    if (si.pVtable->passWord != g.defaultPassWord) {
        return si.GetPassWord(k);
    }
    return si.pSlots->passWords[k];
}

void CullCpuShapesShapeLists(ShapeListModel& model, const ShapeViewRecord* pVrs, const ShapeListContext& ctx,
                             const ShapeListGlobals& g, u32 a5) {
    for (const ShapeViewRecord* pVr = pVrs; pVr->pView != nullptr; ++pVr) {
        ShapeListView& V = *pVr->pView;
        ShapeListParams& D = *model.pParams;
        ShapeViewCache& R = D.pViewCaches[V.viewIndex];
        const u64 key = (static_cast<u64>(pVr->recordMask) << 32) | pVr->cameraMask;
        const bool rebuild = (R.flags & ShapeViewCacheFlag::kRebuild) || (pVr->Flags() & ShapeViewRecordByte::kRebuild) ||
                             key != R.key || pVr->bytes != R.word;
        if (rebuild) {
            for (auto& q : R.queues) q.count = 0;
            const u32 view = V.viewIndex;
            const u32 cam = D.camera;
            ShapeViewLocals loc{};
            loc.view = view;
            loc.camera = cam;
            loc.lod = pVr->Lod();
            loc.pCam = V.ppCameras[cam];
            loc.pOccluder = V.pOccluder;
            loc.pCullVolume = loc.pCam ? &loc.pCam->cullVolume : nullptr;
            loc.pSlot = ctx.pSlotContext;
            loc.pLodDistanceOut = &loc.lodDistance;
            const u32 u57 = pVr->cameraMask, u55 = pVr->recordMask;
            const u8 b10 = pVr->Flags(), b11 = pVr->ShadowLod();
            const s32 lod = loc.lod;
            const u32 camBit = (1u << (cam & 31)) & u57;
            const u32 S = ((b10 & ShapeViewRecordByte::kShadowLow) ? (0x20u | ((u57 >> 5) & 0xfu)) : 0u) |
                          ((u57 >> 5) & 0x10u);
            const u64 key63 = static_cast<u64>(b10 & ShapeViewRecordByte::kSortHigh) << 62;
            const u32 nibLod = (static_cast<u32>(lod) & 0xfu) << 6;
            const u32 nibB11 = (static_cast<u32>(b11) & 0xfu) << 6;
            ShapeListRecord* pRecs = R.pRecords;
            s32 cnt = 0;
            const u32 count = model.shapeCount;
            for (u32 k = 0; k < count;) {
                ShapeListItem& si = *FetchShapeItem(model, k, g);
                ++k;
                if (k < count && model.shapeAt != g.defaultShapeAt) (void)FetchShapeItem(model, k, g);
                const u32 mat = si.materialIndex;
                if (!(V.viewBits & D.pMaterials[mat].viewMask)) continue;
                const MaterialViewVariant& e = D.pVariants[static_cast<u32>(D.variantCount * mat + view)];
                const u32 e4 = e.flags;
                const u32 u50 = (e4 & ShapeVariantFlag::kOpaque) == 0 ? 1u : 0u;
                const u32 i46 = GetShapeItemPassWord(si, (e4 & ShapeVariantFlag::kPassWord3) ? 3 : 0, g);
                const u32 b9 = si.keyLow;
                const u64 h22 = si.keyHigh;
                loc.lodDistance = pVr->lodDistance;
                const u32 u146src = e.cameraMask;
                u32 w21 = e.shadowMask & S;
                if ((b10 & ShapeViewRecordByte::kCascades) && (w21 & 0x20u)) {
                    const u32 T = (S & 0xfu) & e.shadowMask;
                    w21 &= 0x30u;
                    w21 |= ShapeCascadeBits(si, ctx, g, view, T, a5);
                }
                if (w21 != 0) {
                    const u32 i58 = GetShapeItemPassWord(si, 8, g);
                    ShapeListRecord& rec = pRecs[cnt++];
                    rec.pItem = &si;
                    rec.mask = w21;
                    rec.subIndex = 0;
                    rec.sortKey = static_cast<u64>(static_cast<u32>(si.keyLow | (i58 << 8))) << 12;
                    rec.state = static_cast<u16>(((static_cast<u32>(si.flags) << 2) & 0x10u) | nibB11 |
                                                 (si.pModel->pParams->pMaterials[mat].stateClass & 0xfu));
                    QueuePush(R.queues[ShapeQueue::kShadow], &rec);
                    D.queuesUsed |= 0x10u;
                }
                if ((e4 & ShapeVariantFlag::kLodTests) == 0) continue;

                u32 b48 = 0;
                if (!(b10 & ShapeViewRecordByte::kLodTest)) {
                    b48 = 1;
                } else if (si.pVtable->lodTest != g.defaultLodTest) {
                    b48 = si.TestLod(loc);
                } else {
                    u32 b44 = 0;
                    bool decided = false;
                    if (si.pSubmeshRuns != nullptr) {
                        ItemSubmeshRuns& L = si.pSubmeshRuns[static_cast<s32>(loc.view)];
                        L.lod = ItemSubmeshRuns::kCulledLod;
                        if (!((L.flags >> ItemSubmeshRuns::kBuildBit) & 1u)) {
                            b44 = 0;
                            b48 = 1;
                            decided = true;
                        }
                    }
                    if (!decided) {
                        if (loc.lod >= static_cast<s32>((si.flags >> 4) & 0xfu)) {
                            b44 = 0;
                            b48 = 0;
                        } else {
                            f32 sph[4];
                            ShapeItemSphere(si, g, sph);
                            const ShapeListCamera& C = *loc.pCam;
                            const f32 x = sph[0], y = sph[1], z = sph[2], r = sph[3];
                            const f32 zv =
                                std::fma(C.viewRows[2][2], z, std::fma(C.viewRows[2][0], x, C.viewRows[2][1] * y)) +
                                C.viewRows[2][3];
                            const f32 nzv = -zv;
                            const f32 nearD = C.nearDistance;
                            if (nearD - r > nzv) {
                                *loc.pLodDistanceOut = (nearD - (zv + r)) * C.fadeScale;
                                b44 = 0;
                                b48 = 0;
                            } else {
                                const f32 vx =
                                    C.viewRows[0][3] +
                                    std::fma(C.viewRows[0][2], z, std::fma(C.viewRows[0][1], y, C.viewRows[0][0] * x));
                                const f32 vy =
                                    C.viewRows[1][3] +
                                    std::fma(C.viewRows[1][2], z, std::fma(C.viewRows[1][1], y, C.viewRows[1][0] * x));
                                f32 d[4];
                                for (s32 i = 0; i < 4; ++i) {
                                    d[i] = std::fma(C.sidePlanes[i][2], zv,
                                                    std::fma(C.sidePlanes[i][1], vy, C.sidePlanes[i][0] * vx)) -
                                           C.sidePlanes[i][3];
                                }
                                *loc.pLodDistanceOut = (nearD - (zv + r)) * C.fadeScale;
                                if (!(Max4PropagateNaN(d) < r)) {
                                    b44 = 0;
                                    b48 = 0;
                                } else {
                                    s32 n = 0;
                                    bool have = true;
                                    const ShapeCullEntry& entry = si.pModel->pShapeEntries[si.entryIndex];
                                    if (si.pVtable->partCount != g.defaultPartCount) {
                                        n = si.GetPartCount(loc.lod);
                                    } else if (si.pSlots->pFshp->lodCount != 0) {
                                        n = entry.pFshp->pLodMeshes[loc.lod].submeshCount;
                                    } else {
                                        have = false;
                                    }
                                    if (!have || n < 2) {
                                        b44 = 1;
                                        b48 = 1;
                                    } else {
                                        b44 = 1;
                                        if ((~si.drawFlags & ShapeItemFlag::kSubmeshRuns) != 0 ||
                                            si.pSubmeshRuns == nullptr) {
                                            b48 = 1;
                                        } else {
                                            ItemSubmeshRuns& L = si.pSubmeshRuns[static_cast<s32>(loc.view)];
                                            const bool any =
                                                BuildSubmeshRuns(L.pRuns, entry, loc.lod, si.drawFlags,
                                                                 loc.pOccluder, *loc.pCullVolume);
                                            if (any) L.lod = static_cast<u8>(loc.lod);
                                            b44 = any ? 1u : 0u;
                                            b48 = any ? 1u : 0u;
                                        }
                                    }
                                }
                            }
                        }
                    }
                    if (si.drawFlags & ShapeItemFlag::kSlotAlloc) {
                        ctx.AllocGeometrySlot(si.pSlotObject, loc.view, loc.lod, 1, b44);
                    }
                }

                const u32 u146 = u146src & u55;
                const bool drawn = (u57 & 8u) || ((camBit != 0) && (b48 & 1u)) || (u146 & 0x40000000u);
                if (drawn && (e4 & ShapeVariantFlag::kFirstRecord)) {
                    ShapeListRecord& rec = pRecs[cnt];
                    rec.pItem = &si;
                    rec.mask = u146;
                    rec.subIndex = 0;
                    rec.sortKey = (h22 << 48) | (static_cast<u64>(static_cast<u32>(b9 | (i46 << 8))) << 12) | key63;
                    const ShapeListMaterial& dm = D.pMaterials[mat];
                    u32 f = ShapeRecordState(si, nibLod);
                    if (dm.flags & ShapeListMaterialFlag::kState20) f |= ShapeRecordFlag::kMaterial20;
                    if ((e4 & ShapeVariantFlag::kOpaque) && (dm.flags & ShapeListMaterialFlag::kState25)) {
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
                        const u32 i2 = GetShapeItemPassWord(si, 2, g);
                        ShapeListRecord& r2 = pRecs[static_cast<s64>(cnt) + 1];
                        r2.pItem = &si;
                        r2.mask = u146;
                        r2.subIndex = 0;
                        r2.sortKey = (h22 << 48) | (static_cast<u64>(static_cast<u32>(si.keyLow | (i2 << 8))) << 12) | key63;
                        u32 f2 = ShapeRecordState(si, nibLod);
                        const u32 w = D.pMaterials[mat].flags;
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
                if (!(D.pMaterials[mat].flags & ShapeListMaterialFlag::kThirdMask22)) {
                    m = u146 & 0xfff87fffu;
                    if (w9 == 0) m |= 0x20000u;
                    const u32 w8 = (m & 0x81u) ? ((e4 >> ShapeVariantFlag::kOpaqueBit) & 1u) : 1u;
                    if (w8 == 0) m |= 0x40000u;
                    m |= 0x80000000u;
                } else {
                    m = (w9 ? 0x8000u : 0x18000u) | (u146 & 0x7ff87fffu);
                }
                const u32 i9 = (si.pVtable->passWord == g.shapeItemPassWordAddr || si.pVtable->passWord == g.defaultPassWord)
                                   ? si.pSlots->passWords[9]
                                   : si.GetPassWord(9);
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
            R.word = pVr->bytes;
            R.flags &= 0xfeu;
        }
        for (s32 q = 0; q < ShapeQueue::kCount; ++q) {
            const u16 n = R.queues[q].count;
            if (n == 0) continue;
            ViewShapeList& L = V.lists[q];
            const s32 old = L.count;
            L.count = static_cast<s32>(static_cast<u32>(old) + n);
            std::memcpy(L.ppEntries + old, R.queues[q].ppRecords, static_cast<usize>(n) * sizeof(ShapeListRecord*));
        }
    }

    if (model.pPushObject != nullptr && model.pushCount != 0 && ctx.pPushList != nullptr) {
        PushList& P = *ctx.pPushList;
        auto push = [&](const void* pObj) {
            const s32 i = P.count;
            P.count = i + 1;
            if (i < P.capacity) P.ppEntries[i] = pObj;
        };
        if (model.pInstanceSet == nullptr) {
            push(model.pPushObject);
        } else {
            const ShapeListInstanceSet& set = *model.pInstanceSet;
            for (u32 i = 0; i < set.count; ++i) {
                const ShapeListInstance& I = *set.ppInstances[i];
                if ((I.flags & ShapeListInstance::kPush) && I.pPushObject != nullptr && I.pushCount != 0) {
                    push(I.pPushObject);
                }
            }
        }
    }
}

void CullCpuShapesBlocks(BlocksModel& m, void* pCtx, u32 frameWord, const ModelView* pViews, s32 count,
                         const BlocksGlobals& g, ShapeEventRecord& rec) {
    m.frame = frameWord;
    if ((m.state >> BlocksState::kPreUpdateBit) & 1u) {
        m.PreUpdate(m.pVtable->preUpdate, pCtx);
        m.state &= static_cast<u16>(~(1u << BlocksState::kPreUpdateBit));
    }
    if (m.pVtable->blocksUpdate != g.defaultBlocksUpdate) {
        m.BlocksUpdate(m.pVtable->blocksUpdate, pCtx, pViews, count);
    } else {
        const u32 cur = m.ring & nn::g3d::RingState::CopyMask;
        if (m.pInstanceSet == nullptr) {
            if (m.billboard == BlocksModel::kBillboardModel && count >= 1) {
                for (s32 i = 0; i < count; ++i) {
                    const ModelView& v = pViews[i];
                    if (!((m.viewResult >> (v.viewIndex & 31)) & 1u)) continue;
                    const f32(*r)[4] = v.ppCameras[m.cameraIndex]->viewRows;
                    f32 t[16];
                    for (s32 c = 0; c < 4; ++c) {
                        t[c * 4 + 0] = r[0][c];
                        t[c * 4 + 1] = r[1][c];
                        t[c * 4 + 2] = r[2][c];
                        t[c * 4 + 3] = 0.0f;
                    }
                    std::memcpy(&rec.unk04, &t[1], 4);
                    std::memcpy(&rec.unk24, &t[9], 4);
                    m.WriteWorldBillboard(m.pShapeModel, v.viewIndex, t, cur);
                }
            }
            u32 lod = 0;
            for (s32 i = 0; i < count; ++i) {
                const u32 idx = pViews[i].viewIndex;
                lod |= static_cast<u32>(m.pLodBlocks[(static_cast<u64>(idx) << 8) + 0x64]) << ((idx << 2) & 31);
            }
            const u32 s = (g.frameHalf & 1u) << 4;
            const u32 mask = 0xffffu << s;
            lod <<= s;
            if ((mask & m.lodMask) != lod) {
                m.lodMask = (m.lodMask & ~mask) | (lod & mask);
                m.placementFlags |= static_cast<u16>(1u << BlocksPlacement::kLodMaskBit);
            }
            if (m.pVtable->unitUpdate == g.defaultUnitUpdate) {
                BlocksUnitUpdate(m, g);
            } else {
                m.UnitUpdate(m.pVtable->unitUpdate);
            }
        }
        u32 h = m.ring;
        if ((h >> (4u | (h & 3u))) & 1u) {
            m.ring = static_cast<u16>(h & ~(0x10u << cur));
            const s32 n = m.pVtable->shapeCount == g.defaultShapeCount ? static_cast<s32>(m.shapeCount)
                                                                       : m.CountCall(m.pVtable->shapeCount);
            for (u32 s = 0; n >= 1 && s < static_cast<u32>(n); ++s) {
                void* pShape = m.ppShapes[s];
                BlocksShapeRecord& srec = m.pRecords[s];
                u32 pending = srec.pending;
                const u32 bit = 1u << cur;
                if (pShape != nullptr && (pending & bit)) {
                    m.BuildShapeList(pShape, cur);
                    pending = srec.pending & (bit ^ 0xffu);
                    srec.pending = static_cast<u8>(pending);
                }
                h = m.ring;
                m.ring = static_cast<u16>(((pending & 7u) << 4) | h);
                BlocksShapeRefresh(m.pItems[s], srec, h, g);
            }
        }
        h = m.ring;
        if ((h >> ((h & 3u) + 7u)) & 1u) {
            m.ring = static_cast<u16>(h & ~(0x80u << cur));
            const s32 n = m.pVtable->materialCount == g.defaultMaterialCount ? static_cast<s32>(m.materialCount)
                                                                             : m.CountCall(m.pVtable->materialCount);
            for (u32 i = 0; n >= 1 && i < static_cast<u32>(n); ++i) {
                void* pMat = m.ppMaterials ? m.ppMaterials[i] : (m.pMaterials + 0x80ull * i);
                m.WriteMaterialCopy(pMat, cur);
            }
        }
    }
    if ((m.state >> BlocksState::kEventBit) & 1u) {
        if (m.EventHasListeners(m.eventHasListeners) & 1u) {
            rec.kind = ShapeEventKind::kBlocks;
            rec.pModel = &m;
            rec.pInstance = nullptr;
            rec.unk18 = 0;
            rec.unk20 = -1;
            rec.unk28 = rec.unk30 = rec.unk38 = rec.unk40 = 0;
            m.EventInvoke(m.eventInvoke, &rec);
        }
    }
    m.state &= BlocksState::kEndClear;
}

}  // namespace gsys
