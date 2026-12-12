#include "agl/agl_DrawHolder.h"
#include "agl/agl_LayerList.h"
#include "gsys/gsys_ModelUnit.h"

// The shape lists recorded ahead: what a shape's draw calls instead of recording it again
namespace gsys {

void ShapeResource::BuildVertexLists() {
    if (vertexListSize == 0) return;
    u64 cursor = vertexListMemory.offset;
    for (s32 slot = 0; slot < ShapeProgramSlots; ++slot) {
        const ShapeProgramSlot& programSlot = slots[slot];
        if (programSlot.vertexListOwner != slot || programSlot.pProgram == nullptr) continue;
        agl::lyr::LayerList* pList = programSlot.pVertexList;
        if (pList == nullptr) continue;

        agl::DrawHolder holder;
        const u64 start = (cursor + 3u) & ~u64{3};
        holder.SetList(pList);
        pList->commandOffset = start;
        // (the memory left from the cursor, not from the aligned start)
        pList->commandSize = vertexListMemory.pPool != nullptr
                                 ? vertexListSize + (static_cast<u32>(vertexListMemory.offset) - static_cast<u32>(cursor))
                                 : 0u;
        pList->commandUsed = 0;
        pList->unk10 = vertexListMemory.poolSerial;
        pList->pCommandPool = vertexListMemory.pPool;
        pList->unk20 = reinterpret_cast<u64>(vertexListMemory.pBlock);
        if (pList->BeginImmediate(nullptr)) {
            RecordVertexList(holder, slot);
            pList->EndRecordedCommands();
        }
        cursor = start + pList->commandUsed;
    }
}

}  // namespace gsys
