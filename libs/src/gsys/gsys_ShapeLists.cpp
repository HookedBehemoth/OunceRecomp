#include "agl/agl_DrawHolder.h"
#include "agl/agl_LayerList.h"
#include "gsys/gsys_ModelUnit.h"
#include "gsys/gsys_RenderJob.h"
#include "nn/os/os_Mutex.h"
#include "nn/util/util_MinMax.h"

// The shape lists recorded ahead: what a shape's draw calls instead of recording it again
namespace gsys {

namespace {

constexpr u64 kMaxListSize = 0x2000000;   // (agl::lyr::ListMemory::MaxCommandSize)

u64 AlignList(u64 cursor) { return (cursor + 3u) & ~u64{3}; }

}  // namespace

void ShapeResource::BuildVertexLists() {
    if (vertexListSize == 0) return;
    u64 cursor = vertexListMemory.offset;
    for (s32 slot = 0; slot < ShapeProgramSlots; ++slot) {
        const ShapeProgramSlot& programSlot = slots[slot];
        if (programSlot.vertexListOwner != slot || programSlot.pProgram == nullptr) continue;
        agl::lyr::LayerList* pList = programSlot.pVertexList;
        if (pList == nullptr) continue;

        agl::DrawHolder holder;
        const u64 start = AlignList(cursor);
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

u64 ShapeResource::BuildDrawLists(const agl::GPUMemAddress& memory, u64 size) {
    u64 cursor = memory.offset;
    if ((listFlags & ListFlag_NoLodLists) == 0) {
        for (u32 lod = 0; lod < lodLimit; ++lod) {
            agl::DrawHolder holder;
            ShapeLodCommands* pList = &pLodDrawLists[lod];
            holder.SetList(pList);
            const u64 start = AlignList(cursor);
            pList->commandOffset = start;
            u64 left = size - start + memory.offset;
            if (left >= kMaxListSize) left = kMaxListSize;
            pList->commandSize = memory.pPool != nullptr ? static_cast<u32>(left) : 0u;
            pList->commandUsed = 0;
            pList->unk10 = memory.poolSerial;
            pList->pCommandPool = memory.pPool;
            pList->unk20 = reinterpret_cast<u64>(memory.pBlock);
            if (pList->BeginImmediate(nullptr)) {
                DrawShapeLod(*this, holder, static_cast<s32>(lod), 1);
                pList->EndRecordedCommands();
            }
            cursor = start + pList->commandUsed;
        }
    }
    if (vertexListSize != 0) {
        vertexListMemory.offset = cursor;
        vertexListMemory.poolSerial = memory.poolSerial;
        vertexListMemory.pPool = memory.pPool;
        vertexListMemory.pBlock = memory.pBlock;
        BuildVertexLists();
        cursor += vertexListSize;
    }
    return cursor - memory.offset;
}

u64 ShapeResource::CalcDrawListSize() const {
    if ((listFlags & ListFlag_NoLodLists) != 0) return 0;
    u64 total = 0;
    for (u32 lod = 0; lod < lodLimit; ++lod) {
        agl::DrawHolder holder;
        agl::lyr::OwnControlList list;
        // (the render manager's immediate memory, under its lock: what the draw records there is only measured)
        agl::RenderManager& rm = agl::GetRenderManager();
        nn::os::LockMutex(&rm.immediateMutex);
        holder.SetList(&list);
        const agl::lyr::LayerList& immediate = rm.GetImmediateList();
        const agl::GPUMemAddress memory(immediate.commandOffset, immediate.unk10,
                                        static_cast<agl::detail::MemoryPool*>(immediate.pCommandPool),
                                        reinterpret_cast<const agl::GPUMemBlockBase*>(immediate.unk20));
        if (list.BeginInMemory(memory, immediate.commandSize, true)) {
            DrawShapeLod(*this, holder, static_cast<s32>(lod), 1);
            list.EndRecordedCommands();
        }
        // (the immediate list's own use, not the measured list's)
        rm.maxImmediateCommandUsed = nn::util::Max<u64>(rm.maxImmediateCommandUsed, rm.immediateCommandUsed);
        nn::os::UnlockMutex(&rm.immediateMutex);
        total += (static_cast<u64>(list.commandUsed) + 3u) & 0x1fffffffcull;
    }
    return total + ((vertexListSize + 3u) & ~3u);
}

}  // namespace gsys
