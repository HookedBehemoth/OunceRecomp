#include "gsys/gsys_DrawList.h"
#include "nn/util/util_Math.h"

namespace gsys {

s32 IntersectSubmeshRunLists(SubmeshRun* pOut, const SubmeshRun* pA, const SubmeshRun* pB) {
    const u32 aFirst = pA->first;
    const u32 bFirst = pB->first;
    const SubmeshRun* pLead = aFirst > bFirst ? pB : pA;
    s32 n = 0;
    if (pLead->count == 0) {
        pOut->first = 0;
        pOut->count = 0;
        pOut->lod = 0;
        return n;
    }
    const SubmeshRun* pOther = aFirst > bFirst ? pA : pB;
    for (;;) {
        if (pOther->count == 0) break;
        const u32 leadEnd = static_cast<u32>(pLead->first) + pLead->count;
        const u32 otherFirst = pOther->first;
        if (leadEnd <= otherFirst) {
            ++pLead;
            const SubmeshRun* pAdvanced = pLead;
            if (pLead->first > otherFirst) {
                pLead = pOther;
                pOther = pAdvanced;
            }
        } else if (leadEnd < otherFirst + pOther->count) {
            pOut->first = static_cast<u16>(otherFirst);
            ++n;
            pOut->count = static_cast<u16>(leadEnd - pOther->first);
            pOut->lod = pLead->lod > pOther->lod ? pLead->lod : pOther->lod;
            ++pOut;
            const SubmeshRun* pNext = pLead + 1;
            pLead = pOther;
            pOther = pNext;
        } else {
            ++n;
            pOut->first = pOther->first;
            pOut->count = pOther->count;
            pOut->lod = pLead->lod > pOther->lod ? pLead->lod : pOther->lod;
            ++pOther;
            ++pOut;
        }
        if (pLead->count == 0) break;
    }
    pOut->first = 0;
    pOut->count = 0;
    pOut->lod = 0;
    return n;
}

s32 GetRunListIntersectBound(s32 lodCount, s32 submeshCount) {
    // With one LOD the runs alternate with gaps: at most half the submeshes, rounded up.
    const s32 maxRuns = lodCount > 1 ? submeshCount : (submeshCount + 1) / 2;
    return maxRuns + 1;
}

s32 CalcSubmeshRangeIndexCount(const LodMesh& mesh, s32 first, s32 count, u32* pOutFirstOffset) {
    const MeshSubmesh& firstSubmesh = mesh.pSubmeshes[first];
    const MeshSubmesh& lastSubmesh = mesh.pSubmeshes[first + count - 1];
    *pOutFirstOffset = firstSubmesh.indexOffset;
    // The indices from the first submesh's start to the last one's (byte offsets over the index size), then the last
    // one's own.
    const s64 byteSpan = static_cast<s64>(lastSubmesh.indexOffset) - static_cast<s64>(firstSubmesh.indexOffset);
    const s32 indicesBefore = static_cast<s32>(byteSpan >> static_cast<s32>(mesh.indexFormat));
    return lastSubmesh.indexCount + indicesBefore;
}

void DrawMeshSubmeshRange(const LodMesh& mesh,
                          nn::gfx::CommandBuffer* pCmd,
                          s32 first,
                          s32 count,
                          s32 instanceCount,
                          s32 baseInstance,
                          nn::gfx::GpuAddress indexBufferAddress) {
    u32 offset = 0;
    const s32 indexCount = CalcSubmeshRangeIndexCount(mesh, first, count, &offset);
    indexBufferAddress.Offset(static_cast<isize>(offset));
    if (pCmd) {
        pCmd->DrawIndexed(mesh.primitive, mesh.indexFormat, indexBufferAddress, indexCount, instanceCount,
                          static_cast<s32>(mesh.baseVertex), baseInstance);
    }
}

s32 DrawMeshSubmeshRangeTris(const LodMesh& mesh,
                             nn::gfx::CommandBuffer* pCmd,
                             s32 first,
                             s32 count,
                             s32 instanceCount,
                             s32 baseInstance,
                             nn::gfx::GpuAddress indexBufferAddress) {
    u32 offset = 0;
    const s32 indexCount = CalcSubmeshRangeIndexCount(mesh, first, count, &offset);
    indexBufferAddress.Offset(static_cast<isize>(offset));
    if (pCmd) {
        pCmd->DrawIndexed(mesh.primitive, mesh.indexFormat, indexBufferAddress, indexCount, instanceCount,
                          static_cast<s32>(mesh.baseVertex), baseInstance);
    }
    return TrianglesFromIndices(indexCount);
}

void BuildShapeMaterialSlotTable(const ShapeMaterialSlot slots[ShapeSlotCount], u8 outTable[ShapeSlotCount]) {
    u32 next = 0;
    for (s32 u = 0; u < ShapeSlotCount; ++u) {
        if (slots[u].program == 0) continue;
        const u32 owner = slots[u].ownerSlot;
        if (static_cast<u32>(u) == owner) {
            outTable[u] = static_cast<u8>(next++);
        } else {
            outTable[u] = outTable[owner];
        }
    }
}

void UpdateSubmeshWorldBoxes(sead::CullBox* pWorldBoxes,
                             const nn::g3d::ResShape& resource,
                             const f32* pMatrices,
                             s32 lod) {
    if (!pWorldBoxes || resource.vertexSkinCount != 0) return;

    const LodMesh* pLods = resource.pMeshArray;
    u32 off = 0;
    if (lod >= 1) {
        for (s32 j = 0; j < lod; ++j) {
            off += pLods[j].submeshCount;
        }
    }

    const u32 n = pLods[static_cast<s64>(lod)].submeshCount;
    if (n == 0) return;

    const f32* m = pMatrices + 16 * static_cast<u32>(resource.boneIndex);
    sead::CullBox* pOut = pWorldBoxes + off;
    const ShapeLocalBox* pSrc = resource.pSubMeshBounds + static_cast<s64>(static_cast<s32>(off + static_cast<u32>(lod)));

    for (u32 j = 0; j < n; ++j) {
        const ShapeLocalBox& b = pSrc[j];
        f32 c[4] = {};
        f32 e[4] = {};
        // The box's center through the matrix (columns m[0..3], m[4..7], m[8..11], translation m[12..15]; the first
        // three fused as the game's fmul / fmla); its extent as the absolute matrix times the half extent (not fused).
        for (s32 i = 0; i < 4; ++i) {
            const f32 t = nn::util::math::fma(m[4 + i], b.center.y, m[i] * b.center.x);
            c[i] = nn::util::math::fma(m[8 + i], b.center.z, t) + m[12 + i];
            e[i] = nn::util::math::fabs(m[i]) * b.halfExtent.x + nn::util::math::fabs(m[4 + i]) * b.halfExtent.y +
                   nn::util::math::fabs(m[8 + i]) * b.halfExtent.z;
        }
        pOut[j].min = {c[0] - e[0], c[1] - e[1], c[2] - e[2], c[3] - e[3]};
        pOut[j].max = {c[0] + e[0], c[1] + e[1], c[2] + e[2], c[3] + e[3]};
    }
}

bool NextVisibleSubmeshRun(const nn::g3d::ShapeObj& entry,
                           SubmeshCursor& cursor,
                           const sead::CameraVolume& volume,
                           s32 lod) {
    if (!entry.GetResource() || lod < 0 || lod >= static_cast<s32>(entry.GetResource()->meshCount)) return false;

    const LodMesh* pMeshes = entry.GetResource()->pMeshArray;
    u32 base = 0;
    for (s32 l = 0; l < lod; ++l) {
        base += pMeshes[l].submeshCount;
    }

    const sead::CullBox* pBoxes = entry.GetWorldBoxes() + base;
    const s32 n = pMeshes[lod].submeshCount;
    s32 first = cursor.next;
    cursor.start = first;

    if (first >= n) {
        const s32 next = static_cast<s32>(static_cast<u32>(first) + 1u);
        cursor.next = next;
        cursor.count = static_cast<s32>(static_cast<u32>(next) - static_cast<u32>(first));
        return false;
    }

    s32 i = first;
    for (;;) {
        if (volume.TestAabb(pBoxes[i])) break;
        ++i;
        cursor.start = i;
        if (i == n) {
            const s32 next = n + 1;
            cursor.next = next;
            cursor.count = next - n;
            return false;
        }
    }

    first = i;
    s32 next = i + 1;
    cursor.next = next;
    while (next < n) {
        if (!volume.TestAabb(pBoxes[next])) break;
        ++next;
        cursor.next = next;
    }
    cursor.count = next - first;
    return true;
}

bool BuildSubmeshRuns(SubmeshRun* pOutRuns,
                      const nn::g3d::ShapeObj& entry,
                      s32 lod,
                      u32 drawFlags,
                      const GridOccluder* pOccluder,
                      const sead::CameraVolume& volume) {
    if (!pOutRuns || !entry.GetResource()) return false;

    const LodMesh* pMeshes = entry.GetResource()->pMeshArray;
    const LodMesh& mesh = pMeshes[lod];
    SubmeshRun* pOut = pOutRuns;

    if ((drawFlags & SubmeshPathFlag::kOccluder) != 0u && pOccluder != nullptr) {
        const sead::CullBox* pBoxes = entry.GetWorldBoxes();
        if (lod >= 1) {
            for (s32 l = 0; l < lod; ++l) {
                pBoxes += pMeshes[l].submeshCount;
            }
        }
        const s32 n = mesh.submeshCount;
        if (n != 0) {
            s32 i = 0;
            do {
                s32 e = i;
                const MeshSubmesh* pTable = mesh.pSubmeshes;
                bool start = volume.TestAabb(pBoxes[i]);
                if (start && !(pTable[i].indexCount < 0)) {
                    start = !IsOccluderBoxOccluded(*pOccluder, pBoxes[i]);
                }
                if (start) {
                    s32 j = i + 1;
                    if (j >= n) {
                        e = j;
                    } else {
                        for (;;) {
                            if (!volume.TestAabb(pBoxes[j])) break;
                            if (!(pTable[j].indexCount < 0) && IsOccluderBoxOccluded(*pOccluder, pBoxes[j])) break;
                            ++j;
                            if (j == n) break;
                        }
                        e = j;
                    }
                    pOut->first = static_cast<u16>(i);
                    pOut->count = static_cast<u16>(e - i);
                    pOut->lod = static_cast<u16>(lod);
                    ++pOut;
                }
                i = e + 1;
            } while (i < n);
        }
        pOut->first = 0;
        pOut->count = 0;
        pOut->lod = 0;
    } else {
        SubmeshCursor cursor{};
        while (NextVisibleSubmeshRun(entry, cursor, volume, lod)) {
            pOut->first = static_cast<u16>(cursor.start);
            pOut->count = static_cast<u16>(cursor.count);
            pOut->lod = static_cast<u16>(lod);
            ++pOut;
        }
        pOut->first = 0;
        pOut->count = 0;
        pOut->lod = 0;
    }

    return pOutRuns[0].count != 0;
}

s32 DrawVisibleSubmeshRuns(nn::gfx::CommandBuffer* pCmd,
                           const sead::CameraVolume& volume,
                           const nn::g3d::ShapeObj& entry,
                           u32 lod,
                           nn::gfx::GpuAddress indexBufferAddress) {
    const LodMesh& mesh = entry.GetResource()->pMeshArray[lod];
    SubmeshCursor cursor{};
    s32 triangles = 0;
    while (NextVisibleSubmeshRun(entry, cursor, volume, static_cast<s32>(lod))) {
        triangles += DrawMeshSubmeshRangeTris(mesh, pCmd, cursor.start, cursor.count, 1, 1, indexBufferAddress);
    }
    return triangles;
}

s32 DrawUnoccludedSubmeshRuns(nn::gfx::CommandBuffer* pCmd,
                              const sead::CameraVolume& volume,
                              const GridOccluder& occluder,
                              s32 indexThreshold,
                              const nn::g3d::ShapeObj& entry,
                              u32 lod,
                              nn::gfx::GpuAddress indexBufferAddress) {
    const LodMesh* pMeshes = entry.GetResource()->pMeshArray;
    const LodMesh& mesh = pMeshes[lod];
    const sead::CullBox* pBoxes = entry.GetWorldBoxes();
    for (u32 l = 0; l < lod; ++l) {
        pBoxes += pMeshes[l].submeshCount;
    }
    const s32 n = mesh.submeshCount;
    if (n == 0) return 0;

    s32 triangles = 0;
    s32 i = 0;
    do {
        s32 e = i + 1;
        bool draw = false;
        if (volume.TestAabb(pBoxes[i])) {
            if (mesh.pSubmeshes[i].indexCount < indexThreshold) {
                draw = true;
            } else {
                draw = !IsOccluderBoxOccluded(occluder, pBoxes[i]);
            }
        }
        if (draw) {
            while (e < n) {
                if (!volume.TestAabb(pBoxes[e])) break;
                if (!(indexThreshold > mesh.pSubmeshes[e].indexCount)) {
                    if (IsOccluderBoxOccluded(occluder, pBoxes[e])) break;
                }
                ++e;
            }
            triangles += DrawMeshSubmeshRangeTris(mesh, pCmd, i, e - i, 1, 1, indexBufferAddress);
            ++e;
        }
        i = e;
    } while (i < n);
    return triangles;
}

}  // namespace gsys
