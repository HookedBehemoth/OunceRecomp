#include "agl/agl_BlockBind.h"
#include "agl/agl_DrawHolder.h"
#include "agl/agl_DrawRecord.h"
#include "agl/agl_LayerList.h"
#include "engine/engine_Calls.h"
#include "engine/engine_System.h"
#include "gsys/gsys_MaterialBind.h"
#include "gsys/gsys_ModelUnit.h"
#include "gsys/gsys_RenderJob.h"
#include "sead/sead_Heap.h"
#include "vk/vk_Program.h"

#include <new>
#include <utility>

// The shape lists recorded ahead: what a shape's draw calls instead of recording it again
namespace gsys {

namespace {

constexpr u64 kProgramTexturesSize = 0x310;   // (a slot's textures, as the game deletes them)

/// The program's object block and mesh indices are bound at the same locations as the other's
bool BindsLike(const DrawProgram& program, const DrawProgram& other) {
    return program.pUniforms->object == other.pUniforms->object &&
           program.pStorages->meshIndices == other.pStorages->meshIndices;
}

bool IsVertexListOwned(const ShapeResource& shape, const agl::lyr::OwnControlList* pList) {
    for (s32 slot = 0; slot < ShapeProgramSlots; ++slot) {
        if (shape.slots[slot].vertexListOwner == slot && shape.slots[slot].pVertexList == pList) return true;
    }
    return false;
}

}  // namespace

void ShapeResource::Destruct() {
    if (pLodDrawLists != nullptr) {
        for (u32 lod = 0; lod < lodLimit; ++lod) {
            ShapeLodCommands& list = pLodDrawLists[lod];
            list.recorded.Reset();
            list.flags = list.flags & ~(agl::lyr::CommandListFlag::HasCommands | agl::lyr::CommandListFlag::Ended);
        }
    }
    for (s32 i = 0; i < vertexInputCount; ++i) {
        ShapeVertexInput& input = *ppVertexInputs[i];
        input.programAttributeCount = 0;
        input.attributeCount = 0;
        input.state.isMade = 0;
    }
    vertexInputCount = 0;
    if (pVertexInputMemory != nullptr) engine::heap_delete(pVertexInputMemory, 1);   // (the size that the game gives: a byte array's)
    pVertexInputMemory = nullptr;
    // (a slot that lost its list's ownership to an earlier slot keeps the list: SetupVertexLists; the game leaves its memory)
    for (s32 slot = 0; slot < ShapeProgramSlots; ++slot) {
        if (slots[slot].pVertexList != nullptr && slots[slot].vertexListOwner != slot && !IsVertexListOwned(*this, slots[slot].pVertexList)) {
            slots[slot].pVertexList->recorded.Reset();
        }
    }
    for (s32 slot = 0; slot < ShapeProgramSlots; ++slot) {
        const ShapeProgramSlot& programSlot = slots[slot];
        if (NN_UTIL_HAS_ANY(programSlot.flags, ShapeSlotFlag::OwnsTextures) && programSlot.pTextures != nullptr) {
            engine::heap_delete(const_cast<void*>(programSlot.pTextures), kProgramTexturesSize);
        }
        if (programSlot.vertexListOwner == slot && programSlot.pVertexList != nullptr) {
            programSlot.pVertexList->recorded.Reset();
            engine::heap_delete(programSlot.pVertexList, sizeof(agl::lyr::OwnControlList));
        }
    }
    const_cast<nn::g3d::ResShape*>(pFile)->pUserPtr = nullptr;
}

void ShapeResource::BuildVertexLists() {
    if (recordedVertexLists == 0) return;
    for (s32 slot = 0; slot < ShapeProgramSlots; ++slot) {
        const ShapeProgramSlot& programSlot = slots[slot];
        if (programSlot.vertexListOwner != slot || programSlot.pProgram == nullptr) continue;
        agl::lyr::OwnControlList* pList = programSlot.pVertexList;
        if (pList == nullptr) continue;

        agl::DrawHolder holder;
        holder.SetList(pList);
        pList->BeginImmediate({.loadKind = nn::gfx::LoadListKind::VertexList});
        RecordVertexList(holder, slot);
        pList->EndRecordedCommands();
    }
}

u64 ShapeResource::BuildDrawLists(const agl::GPUMemAddress&, u64) {
    if (!NN_UTIL_HAS_ANY(listFlags, ShapeListFlag::NoLodLists)) {
        for (u32 lod = 0; lod < lodLimit; ++lod) {
            agl::DrawHolder holder;
            ShapeLodCommands& list = pLodDrawLists[lod];
            holder.SetList(&list);
            list.BeginImmediate({.loadKind = nn::gfx::LoadListKind::DrawList});
            DrawShapeLod(*this, holder, static_cast<s32>(lod), 1);
            list.EndRecordedCommands();
        }
    }
    BuildVertexLists();
    return 0;
}

u64 ShapeResource::CalcDrawListSize() const {
    if (NN_UTIL_HAS_ANY(listFlags, ShapeListFlag::NoLodLists)) return 0;
    return static_cast<u64>(lodLimit) + recordedVertexLists;
}

void ShapeResource::PreparePrograms() const {
    for (s32 slot = 0; slot < ShapeProgramSlots; ++slot) {
        const ShapeProgramSlot& programSlot = slots[slot];
        if (programSlot.pProgramObject == nullptr || programSlot.owner != slot) continue;
        const auto& program = *static_cast<const DrawProgram*>(programSlot.pProgramObject);
        if (program.pProgram == nullptr) continue;
        const ShapeVertexInput& input = *ppVertexInputs[programSlot.vertexInput];
        vk::PrepareProgram(program.pProgram->Get(), input.state.attributeCount, input.state.pAttributes);
    }
}

void ShapeResource::SetupVertexLists(const ShapeSetupArg& arg) {
    PreparePrograms();   // (wherever the game chooses a shape's programs it calls this next)
    u32 recordedCount = 0;
    u32 ownerCount = 0;
    for (s32 slot = 0; slot < ShapeProgramSlots; ++slot) {
        ShapeProgramSlot& programSlot = slots[slot];
        const bool records = !NN_UTIL_HAS_ANY(listFlags, ShapeListFlag::NoLodLists) && slot != NoVertexListSlot;
        u8 owner = programSlot.vertexListOwner;
        if (owner == 0xff) {
            owner = static_cast<u8>(slot);
            programSlot.vertexListOwner = owner;
        }
        if (records && slot != 0 && programSlot.pProgramObject != nullptr) {
            const auto& program = *static_cast<const DrawProgram*>(programSlot.pProgramObject);
            for (s32 other = 0; other < slot; ++other) {
                const ShapeProgramSlot& otherSlot = slots[other];
                if (otherSlot.pProgramObject == nullptr) continue;
                if (!BindsLike(program, *static_cast<const DrawProgram*>(otherSlot.pProgramObject))) continue;
                owner = otherSlot.vertexListOwner;
                programSlot.vertexListOwner = owner;
                if (programSlot.pVertexList == nullptr) programSlot.pVertexList = otherSlot.pVertexList;
                break;
            }
        }
        if (slot != owner) continue;

        if (slot != NoVertexListSlot) {
            ++ownerCount;
            if (programSlot.pVertexList == nullptr) {
                constexpr usize kSize = sizeof(agl::lyr::OwnControlList);
                constexpr s32 kAlignment = 8;
                // (the heap manager's heap unchecked: the game calls its tryAlloc and uses what it gives)
                void* pMemory = sead::s_pHeapMgr == nullptr
                                    ? sead::AlignedAlloc(kAlignment, kSize)
                                    : (arg.pHeap != nullptr ? arg.pHeap : sead::GetCurrentHeap())->TryAlloc(kSize, kAlignment);
                auto* pList = new (pMemory) agl::lyr::OwnControlList;
                programSlot.pVertexList = pList;
                // (the shape's name: past the length of the file's string)
                pList->pName = static_cast<const char*>(pFile->pName) + 2;
            }
        }
        if (records && programSlot.pProgram != nullptr) ++recordedCount;
    }

    if (recordedVertexLists == 0) {
        recordedVertexLists = recordedCount;
    } else if (recordedCount != 0) {
        BuildVertexLists();
    } else {
        // (no slot records one now: none is called)
        constexpr agl::lyr::CommandListFlag kRecorded = agl::lyr::CommandListFlag::HasCommands | agl::lyr::CommandListFlag::Ended;
        for (s32 slot = 0; slot < ShapeProgramSlots; ++slot) {
            agl::lyr::OwnControlList* pList = slots[slot].pVertexList;
            if (slots[slot].vertexListOwner == slot && pList != nullptr) pList->flags = pList->flags & ~kRecorded;
        }
    }
    vertexListCount = static_cast<u8>(ownerCount);
}

ShapeResource::BindingCacheSize ShapeResource::CalcBindingCacheSize(s32 slot) const {
    const bool records = slots[slot].pProgramObject != nullptr && slot != NoVertexListSlot && !NN_UTIL_HAS_ANY(listFlags, ShapeListFlag::NoLodLists);
    return {records ? 1u : 0u, 0};
}

void SetupShapeItem::RecordBindingCaches(s32 copy) {
    if (NN_UTIL_HAS_ANY(bindingFlags, ItemBindingFlag::FixedEntries) || pEntries == nullptr) return;
    const ShapeResource& shape = *pShape;
    agl::lyr::OwnControlList list;
    list.pName = *reinterpret_cast<const ShapeItemOfGame*>(this)->GetName();
    for (s32 slot = 0; slot < ShapeProgramSlots; ++slot) {
        const s8 entryIndex = slotEntries[slot];
        if (entryIndex == NoEntry || pShape->slots[slot].owner != slot) continue;
        ShapeBindingEntry& entry = GetEntry(entryIndex);
        if (entry.pProgram == nullptr) continue;
        const ShapeProgramSlot& programSlot = shape.slots[slot];
        if (programSlot.cacheListSize == 0) continue;

        agl::DrawHolder holder;
        holder.SetList(&list);
        list.BeginImmediate({.loadKind = nn::gfx::LoadListKind::BindingCache});
        const agl::lyr::OwnControlList* pVertexList = pShape->slots[slot].pVertexList;
        if (pVertexList != nullptr && NN_UTIL_HAS_ANY(pVertexList->flags, agl::lyr::CommandListFlag::HasCommands)) {
            nn::gfx::CommandBuffer(holder.pCommands).CallCommands(pVertexList->recorded);
        }
        BindItemResources(*this, holder, static_cast<const DrawProgram*>(programSlot.pProgramObject),
                          static_cast<const ProgramTextures*>(programSlot.pTextures), 0, static_cast<u32>(copy), false);
        list.EndRecordedCommands();

        entry.GetCaches()[copy].recorded = std::move(list.recorded);
    }
}

}  // namespace gsys
