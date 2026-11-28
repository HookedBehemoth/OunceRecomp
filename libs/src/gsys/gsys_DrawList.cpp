#include "gsys/gsys_DrawList.h"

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
    s32 half = static_cast<s32>(static_cast<u32>(submeshCount) + 1u);
    half = static_cast<s32>(static_cast<u32>(half) + (static_cast<u32>(half) >> 31)) >> 1;
    return (lodCount > 1 ? submeshCount : half) + 1;
}

s32 CalcSubmeshRangeIndexCount(const LodMesh& mesh, s32 first, s32 count, u32* pOutFirstOffset) {
    const MeshSubmesh* pTable = mesh.pSubmeshes;
    const u32 offset = pTable[static_cast<s64>(first)].indexOffset;
    const MeshSubmesh& last = pTable[static_cast<s64>(static_cast<s32>(first + count)) - 1];
    const s64 span = static_cast<s64>(static_cast<u64>(last.indexOffset) - static_cast<u64>(offset)) >>
                     (static_cast<u32>(mesh.indexFormat) & 63u);
    *pOutFirstOffset = offset;
    return static_cast<s32>(static_cast<u32>(last.indexCount) + static_cast<u32>(span));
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

}  // namespace gsys
