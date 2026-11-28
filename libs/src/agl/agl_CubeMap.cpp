#include "agl/agl_CubeMap.h"

#include "nn/util/util_MathTypes.h"
#include "nn/util/util_Matrix.h"
#include "nn/util/util_Memory.h"

namespace agl::env {

namespace {

f32 FloatFromBits(u32 bits) {
    f32 v = 0.0f;
    nn::util::CopyMemory(&v, &bits, sizeof(v));
    return v;
}

bool GreaterThanZero(f32 v) {
    return v > 0.0f;
}

bool IsLinkable(const CubeUnit& unit) {
    if ((unit.unk188 | unit.unk180) == 0) return false;
    if ((unit.unk198 | unit.unk190) != 0) return false;
    return true;
}

void InitProjection(CubeProjection& p, const CubeFrameConstants& k, u8 depthSwap, f32 nearZ, f32 farZ) {
    nn::util::FillMemory(p.matrix, 0, 0x80);
    p.matrixDirty = 1;
    p.deviceDirty = 1;
    p.depthMode = 2;
    p.depthSwap = depthSwap;
    p.rotation = static_cast<s32>(k.rotation);
    p.deviceZScale = k.zScale;
    p.deviceZOffset = k.zOffset;
    p.params[0] = nearZ;
    p.params[1] = farZ;
    p.params[2] = FloatFromBits(0x3fc90fdbu);
    p.params[3] = FloatFromBits(0x3f3504f3u);
    p.params[4] = FloatFromBits(0x3f3504f3u);
    p.params[5] = FloatFromBits(0x3f800000u);
    p.params[6] = FloatFromBits(0x3f800000u);
    p.params[7] = 0.0f;
    p.params[8] = 0.0f;
}

void InitFrustum(CubeFrustum& f, const CubeFrameConstants& k) {
    for (s32 i = 0; i < 4; ++i) {
        nn::util::CopyMemory(f.sidePlanes[i], k.planeInit, 12);
        f.sidePlanes[i][3] = 0.0f;
    }
    nn::util::FillMemory(f.nearCorners, 0, sizeof(f.nearCorners));
    nn::util::FillMemory(f.farCorners, 0, sizeof(f.farCorners));
    nn::util::CopyMemory(f.view, k.identity34, 0x30);
    nn::util::CopyMemory(f.inverseView, k.identity34, 0x30);
    nn::util::CopyMemory(f.view44, k.identity44, 0x40);
    nn::util::CopyMemory(f.projection, k.identity44, 0x40);
    nn::util::CopyMemory(f.inverseProjection, k.identity44, 0x40);
    f.offset[0] = 0.0f;
    f.offset[1] = 0.0f;
    f.nearZ = FloatFromBits(0x3f800000u);
    f.farZ = FloatFromBits(0x447a0000u);
    f.fovy = FloatFromBits(0x3f490fdbu);
    f.aspect = FloatFromBits(0x3fe38e39u);
    f.unk1d8 = FloatFromBits(0x3f800000u);
    f.tanHalfFovy = FloatFromBits(0x3f800000u);
    f.invTanHalfFovy = FloatFromBits(0x3f800000u);
    f.invDepthRange = FloatFromBits(0x3a833405u);
    for (s32 i = 0; i < 6; ++i) {
        nn::util::CopyMemory(f.worldPlanes[i], k.planeInit, 12);
        f.worldPlanes[i][3] = 0.0f;
    }
    for (s32 i = 0; i < 3; ++i) {
        f.aabbMin[i] = FloatFromBits(0x7f7fffffu);
        f.aabbMax[i] = FloatFromBits(0xff7fffffu);
    }
    f.unk268 = static_cast<u16>((k.depthMode & 0xffu) << 8);
}

void WriteFaceRecord(CubeFaceRecord& record, const CubeEntry& entry, const f32 rect[4], const CubeFrameConstants& k) {
    nn::util::CopyMemory(record.rect, rect, 16);
    nn::util::CopyMemory(record.rectCopy, record.rect, 16);
    record.rotation = k.rotation;
    record.unkA4 = 0;
    record.unkA8 = FloatFromBits(0x3f800000u);
    const CubeTarget* pTarget = entry.pTarget->pTarget;
    for (s32 i = 0; i < 8; ++i) {
        record.surfaceBytes[i] = pTarget->pSurfaces[i] ? pTarget->pSurfaces[i]->unkC0 : 0;
    }
    record.unkB8 = 0x5c;
}

}  // namespace

void CubeUnitPool::Lock() {
    while (__atomic_exchange_n(&mutex[0], static_cast<u8>(1), __ATOMIC_ACQUIRE) != 0) {}
}

void CubeUnitPool::Unlock() {
    __atomic_store_n(&mutex[0], static_cast<u8>(0), __ATOMIC_RELEASE);
}

bool CubeUnitPool::LinkRequest(CubeUnit& unit) {
    if (!IsLinkable(unit) || unit.entry != 0) return false;
    Lock();
    bool linked = false;
    if (IsLinkable(unit) && unit.entry == 0) {
        auto* pNode = reinterpret_cast<CubeListNode*>(reinterpret_cast<u8*>(&unit) +
                                                      static_cast<s64>(requestNodeOffset));
        CubeListNode* const pLast = requests.pPrev;
        requests.pPrev = pNode;
        pNode->pPrev = pLast;
        pNode->pNext = &requests;
        if (pLast) pLast->pNext = pNode;
        requestCount += 1;
        linked = true;
    }
    Unlock();
    return linked;
}

void CubeUnitPool::RequestUnit(CubeEntry& entry, s32 face, u32 index) {
    Lock();
    CubeListNode* pNode = nullptr;
    if (requestCount >= 1) {
        pNode = requests.pNext;
        CubeListNode* const pPrev = pNode->pPrev;
        CubeListNode* const pNext = pNode->pNext;
        if (pPrev) pPrev->pNext = pNext;
        if (pNext) pNext->pPrev = pNode->pPrev;
        pNode->pPrev = nullptr;
        pNode->pNext = nullptr;
        requestCount -= 1;
    }

    CubeUnit* pUnit = nullptr;
    if (pNode) {
        pUnit = reinterpret_cast<CubeUnit*>(reinterpret_cast<u8*>(pNode) - static_cast<s64>(requestNodeOffset));
    }

    if (pUnit) {
        const u32 c8 = pUnit->unk29c8;
        const u32 c0 = pUnit->unk29c0;
        bool same = false;
        if (c8 == 0) {
            pUnit->unk29c8 = c0;
            same = true;
        } else {
            same = (c0 == c8);
        }
        if (same && (pUnit->flags & CubeUnitFlag::kPoolEye) != 0) {
            nn::util::CopyMemory(pUnit->eye, defaultEye, sizeof(pUnit->eye));
        }
        pUnit->unk29d0 = unk444;
        pUnit->unk29d4 = unk448;
        pUnit->unk29d8 = unk44c;

        u8* const pT1 = pTargets + static_cast<s64>(static_cast<s32>(index)) * 0x420;
        u8* const pT2 = pTargets2 + static_cast<s64>(static_cast<s32>(index)) * 0x420;
        u8* const pSel1 = index < targetCount ? pT1 : nullptr;
        u8* const pSel2 = index < target2Count ? pT2 : nullptr;
        if (face == -1) face = entry.face;

        entry.pTarget = reinterpret_cast<const CubeTargetRef*>(pSel1);
        entry.pTarget2 = pSel2;
        entry.pPool = this;
        entry.pUnit = pUnit;
        entry.face = face;
        entry.unk190 = -1;
        entry.unk1a0 = 0;
        entry.shPending = 0;
        entry.unk168 = unk440;

        u16 mips = 0;
        nn::util::CopyMemory(&mips, pUnit->pTexture + 0x40, sizeof(mips));
        entry.unk130 = 0;
        const u32 mc = mips > 1 ? static_cast<u32>(mips) : 1u;
        entry.mipCount[0] = static_cast<f32>(mc);
        entry.mipCount[1] = static_cast<f32>(mc);
        pUnit->entry = reinterpret_cast<u64>(&entry);

        CubeUnit* const pUnit2 = entry.pUnit;
        if (pUnit2->unk29c0 == pUnit2->unk29c8) {
            nn::util::CopyMemory(entry.eye, pUnit->eye, sizeof(entry.eye));
            entry.nearZ = pUnit->nearZ;
            entry.farZ = pUnit->farZ;
            pUnit2->flags &= ~CubeUnitFlag::kEnabled;
        }
    }
    Unlock();
}

bool CubeProbeCopy::UpdateUnitPosition() {
    const u32 oFlags = flags;
    if ((oFlags & CubeCopyFlag::kEnabled) == 0) return false;
    CubeUnitPool* const pPool = pOwner;
    const u32 count = pPool->unitCount;
    if (count < 2) return false;

    const u32 b = sourceIndex;
    CubeListNode* pNode = &pPool->units;
    if (b < (count >> 1)) {
        for (u32 i = b + 1; i != 0; --i) pNode = pNode->pNext;
    } else {
        const s32 back = static_cast<s32>(count + ~b);
        const u32 steps = (~(b - count) & ~static_cast<u32>(back >> 31)) + 1;
        for (u32 i = steps; i != 0; --i) pNode = pNode->pPrev;
    }

    auto* const pUnit =
        reinterpret_cast<CubeUnit*>(reinterpret_cast<u8*>(pNode) - static_cast<s64>(pPool->unitNodeOffset));
    const u32 uFlags = pUnit->flags;
    if ((uFlags & CubeUnitFlag::kEnabled) == 0) return false;
    if ((pUnit->unk198 | pUnit->unk190) != 0) return false;

    const s32 nextDelay = static_cast<s32>(delay) - 1;
    if (nextDelay >= 0) {
        delay = static_cast<s8>(nextDelay);
        return false;
    }
    if ((oFlags & CubeCopyFlag::kDisabled) != 0) return false;

    nn::util::CopyMemory(pUnit->eye, position, 8);
    nn::util::CopyMemory(&pUnit->eye[2], &position[2], 4);
    pUnit->flags = uFlags & ~CubeUnitFlag::kUnk1;
    pPool->LinkRequest(*pUnit);

    const f32 w = weight + (-1.0f);
    const f32 floorVal = weightFloor;
    sourceIndex = static_cast<u8>(sourceIndex ^ 1u);
    weight = w > floorVal ? w : floorVal;
    return true;
}

void CubeEntry::UpdateSh() {
    shPending = 0;
}

u32 CubeViewBlock::GetAlignment() const {
    return 0x100u;
}

void CubeViewArray::WriteSceneView() {}

void CubeViewArray::WriteSystemTextureTable(u32 a1) {}

void CubeViewArray::SetViewCamera(u32 index, const f32 view[3][4], CubeProjection& proj, const f32 frustumCamera[3][4],
                                  const u64* pUnk470Source) {}

void CubeViewArray::WriteViewPool(u32 index, CubeView* pView, const void* pMatrix, const CubeFrustum& frustum, u32 a5,
                                  u32 a6) {}

const void* CubeProjection::GetMatrix() {
    matrixDirty = 0;
    return matrix;
}

void CubeFrustum::SetProjection(CubeProjection& proj) {
    nearZ = proj.params[0];
    farZ = proj.params[1];
    fovy = proj.params[2];
    aspect = proj.params[6];
    invDepthRange = (farZ > nearZ) ? (1.0f / (farZ - nearZ)) : 0.0f;
    nn::util::CopyMemory(projection, proj.GetMatrix(), sizeof(projection));
}

void CubeFrustum::UpdateWorld() {}

void CubeFaceCamera::SetView(const f32 m[3][4]) {
    nn::util::CopyMemory(source, m, sizeof(source));
    nn::util::CopyMemory(view, m, sizeof(view));
}

void CubeManager::SetGpuRecord(u32 index, const CubeFrustum& frustum) {}

void CubeManager::SetupFrame(const CubeFrameConstants& k) {
    keyJob.unk2c = 0;
    keyJob.unk40 = 0;
    keyJob.unk10 = 0xffffffffu;
    keyJob.unk18 = 0;
    keyJob2.unk2c = 0;
    keyJob2.unk10 = 0xffffffffu;
    keyJob2.unk18 = 0;
    keyJob2.unk40 = 0;
    flags = static_cast<u16>(flags & ~CubeManagerFlag::kActive);

    const s64 count = entryCount;
    if (count == 0) {
        faceCount = 0;
    } else {
        CubeEntry* pEntry = pEntries;
        u64 left = static_cast<u64>(count) * 0x1c0u;
        u32 given = 0;
        u32 index = 0;
        do {
            bool have = pEntry->pUnit != nullptr;
            s32 begin = 0;
            if (have) {
                begin = pEntry->faceBegin;
            } else if (pool.requestCount != 0) {
                pool.RequestUnit(*pEntry, -1, index);
                const u64 ef8 = unkEf8;
                pEntry->unk198 = 0;
                pEntry->faceBegin = 0;
                pEntry->faceEnd = 0;
                pEntry->unk1b0 = ef8;
                begin = 0;
                have = pEntry->pUnit != nullptr;
            }
            if (have) {
                const s32 room = static_cast<s32>(views.viewCount - given);
                const s32 per = facesPerFrame;
                const s32 take = per < room ? per : room;
                const s32 end = take + begin;
                const s32 end7 = end < 7 ? end : 7;
                const s32 end6 = end < 6 ? end : 6;
                pEntry->faceEnd = static_cast<s8>(end7);
                given += (end7 == begin) ? 0u : static_cast<u32>(end6 - begin);
                flags = static_cast<u16>(flags | CubeManagerFlag::kActive);
            }
            if (pEntry->shPending >= 1) pEntry->UpdateSh();
            ++index;
            ++pEntry;
            left -= 0x1c0u;
        } while (left != 0);
        faceCount = static_cast<s8>(given);

        if ((given & 0xffu) != 0) {
            views.WriteSceneView();
            if ((views.flags & 2u) == 0) {
                for (s32 s = 0; s < 44; ++s) {
                    if (const u64 src = systemTextureSources[s]) {
                        views.systemTextures[s] = src;
                        views.slots[s].flags = static_cast<u8>(views.slots[s].flags & 0xfeu);
                    }
                }
            }
            views.WriteSystemTextureTable(0);

            const s64 n = entryCount;
            if (n != 0) {
                CubeEntry* const pEntryBegin = pEntries;
                CubeEntry* const pLast =
                    reinterpret_cast<CubeEntry*>(reinterpret_cast<u8*>(pEntryBegin) + n * 0x1c0);
                u32 c = 0;
                CubeFaceCamera cam{};
                CubeProjection p1{};
                CubeProjection p2{};
                CubeFrustum f{};
                for (CubeEntry* pE = pEntryBegin;;) {
                    CubeUnit* const pU = pE->pUnit;
                    if (pU) {
                        const u8 swap = static_cast<u8>((pool.mode >> CubeMode::kDepthSwapBit) & 1u);
                        const f32 n2 = GreaterThanZero(cullNear) ? cullNear : pU->nearZ;
                        const f32 f2 = GreaterThanZero(cullFar) ? cullFar : pU->farZ;
                        InitProjection(p2, k, swap, n2, f2);
                        InitProjection(p1, k, swap, pU->nearZ, pU->farZ);
                        InitFrustum(f, k);
                        const f32 ex = pU->eye[0];
                        const f32 ey = pU->eye[1];
                        const f32 ez = pU->eye[2];
                        f.SetProjection(p1);

                        const s32 endRaw = pE->faceEnd;
                        const s32 begin = pE->faceBegin;
                        const s32 end = endRaw < 6 ? endRaw : 6;
                        if (begin < end) {
                            u32 c2 = c << 1;
                            for (s32 face = begin;;) {
                                const f32* pTable = k.pFaceTable[face];
                                nn::util::MatrixRowMajor4x3f viewMtx{};
                                for (s32 i = 0; i < 3; ++i) {
                                    f32 w = ey * pTable[3 * i + 1];
                                    w = pTable[3 * i] * ex + w;
                                    w = -w - pTable[3 * i + 2] * ez;
                                    viewMtx.m[i][0] = pTable[3 * i];
                                    viewMtx.m[i][1] = pTable[3 * i + 1];
                                    viewMtx.m[i][2] = pTable[3 * i + 2];
                                    viewMtx.m[i][3] = w;
                                }
                                cam.SetView(viewMtx.m);
                                nn::util::CopyMemory(f.view, viewMtx.m, 0x30);

                                nn::util::MatrixRowMajor4x3f invMtx{};
                                if (nn::util::MatrixInverse(&invMtx, viewMtx)) {
                                    nn::util::CopyMemory(f.inverseView, invMtx.m, 0x30);
                                }
                                for (s32 j = 0; j < 4; ++j) {
                                    for (s32 i = 0; i < 3; ++i) f.view44[j][i] = cam.view[i][j];
                                    f.view44[j][3] = j == 3 ? FloatFromBits(0x3f800000u) : 0.0f;
                                }
                                f.UpdateWorld();

                                const CubeTarget* pTg = pE->pTarget->pTarget;
                                f32 rect[4] = {pTg->rect[0], pTg->rect[1], pTg->rect[2], pTg->rect[3]};
                                if ((pool.mode & CubeMode::kDoubleSize) != 0) {
                                    rect[2] = rect[2] + rect[2];
                                    rect[3] = rect[3] + rect[3];
                                }
                                const u32 gi = c < gpuRecordCount ? c : 0u;
                                SetGpuRecord(gi, f);
                                views.SetViewCamera(c, cam.view, p2, cam.view, k.pUnk470Source);

                                CubeView* pV = views.pViews + (c < views.viewCount ? c : 0u);
                                const u64 cpu = pV->block.currentCpu;
                                (void)pV->block.GetAlignment();
                                const f32 w = rect[2] - rect[0];
                                const f32 iw = 1.0f / w;
                                const f32 h = rect[3] - rect[1];
                                const f32 ih = 1.0f / h;
                                const f32 iwOut = GreaterThanZero(w) ? iw : 0.0f;
                                const f32 ihOut = GreaterThanZero(h) ? ih : 0.0f;
                                auto* pM2 = reinterpret_cast<f32*>(cpu + (*pV->block.ppLayout)[2].offset);
                                pM2[0] = w;
                                pM2[1] = h;
                                pM2[4] = w;
                                pM2[5] = h;
                                pM2[2] = iwOut;
                                pM2[3] = ihOut;
                                pM2[6] = iwOut;
                                pM2[7] = ihOut;

                                CubeView* pV2 = reinterpret_cast<CubeView*>(
                                    reinterpret_cast<u8*>(views.pViews) +
                                    static_cast<s64>(static_cast<s32>(c)) * 0x480);
                                const void* pMat = p1.GetMatrix();
                                views.WriteViewPool(c, pV2, pMat, f, 1, 0);

                                const s64 r = static_cast<s32>(c2);
                                WriteFaceRecord(pRecords[c2 < recordCount ? r : 0], *pE, rect, k);
                                WriteFaceRecord(pRecords[recordCount <= (c2 | 1u) ? 0 : r + 1], *pE, rect, k);

                                ++c;
                                c2 += 2;
                                ++face;
                                if (face == end) break;
                            }
                        }
                    }
                    ++pE;
                    if (pE == pLast) break;
                }
            }
        }
    }

    unk018 = 0;
    const s32 cams = faceCount;
    cameraCount = cams;
    u8* const pBase = reinterpret_cast<u8*>(this);
    if (cams >= 1) {
        u64 fr = reinterpret_cast<u64>(views.pViews) + 0x60;
        for (s32 i = 0; i < cams; ++i, fr += 0x480) {
            nn::util::CopyMemory(pBase + 0xf20 + 8 * i, &fr, 8);
        }
    }
    cameraLod = lod;
    unk1120 = reinterpret_cast<u64>(pBase + 0x18);
    unk1130 = reinterpret_cast<u64>(pBase + 0x48);
    unk1138 = reinterpret_cast<u64>(pBase + 0x148);
    unk1128 = reinterpret_cast<u64>(pBase + 0x30);
}

bool CubeMap::LinkRequest(CubeUnitPool& owner, CubeUnit& unit) {
    return owner.LinkRequest(unit);
}

bool CubeMap::UpdateUnitPosition(CubeProbeCopy& probeCopy) {
    return probeCopy.UpdateUnitPosition();
}

void CubeMap::RequestUnit(CubeUnitPool& pool, CubeEntry& entry, s32 face, u32 index) {
    pool.RequestUnit(entry, face, index);
}

void CubeMap::SetupFrame(CubeManager& manager, const CubeFrameConstants& constants) {
    manager.SetupFrame(constants);
}

}  // namespace agl::env
