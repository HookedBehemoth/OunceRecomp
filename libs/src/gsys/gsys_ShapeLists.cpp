#include "agl/agl_BlockBind.h"
#include "agl/agl_DrawHolder.h"
#include "agl/agl_DrawRecord.h"
#include "agl/agl_LayerList.h"
#include "agl/agl_TextureData.h"
#include "agl/agl_TextureSampling.h"
#include "engine/engine_System.h"
#include "gsys/gsys_MaterialBind.h"
#include "gsys/gsys_ModelUnit.h"
#include "gsys/gsys_RenderJob.h"
#include "gsys/gsys_ViewCreate.h"
#include "nn/os/os_Mutex.h"
#include "nn/util/util_MinMax.h"
#include "sead/sead_Heap.h"
#include "nn/util/util_BitUtil.h"

#include <cstdint>
#include <new>
#include <utility>

// The shape lists recorded ahead: what a shape's draw calls instead of recording it again
namespace gsys {

namespace {

constexpr u64 kProgramTexturesSize = 0x310;   // (a slot's textures, as the game deletes them)
constexpr u64 kMaxListSize = 0x2000000;   // (agl::lyr::ListMemory::MaxCommandSize)

/// Where the render manager's immediate list records
agl::GPUMemAddress GetImmediateMemory(const agl::lyr::LayerList& immediate) {
    return agl::GPUMemAddress(immediate.commandOffset, immediate.poolSerial,
                              static_cast<agl::detail::MemoryPool*>(immediate.pCommandPool),
                              reinterpret_cast<const agl::GPUMemBlockBase*>(immediate.memoryBlock));
}

/// After a list measured in the render manager's immediate memory: its high mark takes the immediate list's own use
/// (not the measured list's), and the lock is let go
void EndMeasure(agl::RenderManager& rm) {
    rm.maxImmediateCommandUsed = nn::util::Max<u64>(rm.maxImmediateCommandUsed, rm.immediateCommandUsed);
    nn::os::UnlockMutex(&rm.immediateMutex);
}

/// The 4-aligned size of a measured list
u64 MeasuredSize(const agl::lyr::CommandList& list) { return (static_cast<u64>(list.commandUsed) + 3u) & 0x1fffffffcull; }

/// The command buffer marked as one that calls lists (its +0x10), as the game marks it before it calls one
void MarkCallsLists(NvnCommandBufferObject* pCmd) { pCmd->reserved[0x10] = 1; }

/// The program's object block and mesh indices are bound at the same locations as the other's
bool BindsLike(const DrawProgram& program, const DrawProgram& other) {
    return program.pUniforms->object == other.pUniforms->object &&
           program.pStorages->meshIndices == other.pStorages->meshIndices;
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
        input.reserved224 = 0;
        input.isSet = 0;
        input.state.isMade = 0;
    }
    vertexInputCount = 0;
    if (pOwnedByte != nullptr) agl::DeleteObject(pOwnedByte, 1);
    pOwnedByte = nullptr;
    for (s32 slot = 0; slot < ShapeProgramSlots; ++slot) {
        const ShapeProgramSlot& programSlot = slots[slot];
        if (NN_UTIL_HAS_ANY(programSlot.flags, ShapeSlotFlag::OwnsTextures) && programSlot.pTextures != nullptr) {
            agl::DeleteObject(const_cast<void*>(programSlot.pTextures), kProgramTexturesSize);
        }
        if (programSlot.vertexListOwner == slot && programSlot.pVertexList != nullptr) {
            programSlot.pVertexList->recorded.Reset();
            agl::DeleteObject(programSlot.pVertexList, sizeof(agl::lyr::OwnControlList));
        }
    }
    const_cast<nn::g3d::ResShape*>(pFile)->pUserPtr = nullptr;
}

void ShapeResource::BuildVertexLists() {
    if (vertexListSize == 0) return;
    u64 cursor = vertexListMemory.offset;
    for (s32 slot = 0; slot < ShapeProgramSlots; ++slot) {
        const ShapeProgramSlot& programSlot = slots[slot];
        if (programSlot.vertexListOwner != slot || programSlot.pProgram == nullptr) continue;
        agl::lyr::OwnControlList* pList = programSlot.pVertexList;
        if (pList == nullptr) continue;

        agl::DrawHolder holder;
        const u64 start = nn::util::AlignUp<u64>(cursor, 4);
        holder.SetList(pList);
        pList->commandOffset = start;
        // (the memory left from the cursor, not from the aligned start)
        pList->commandSize = vertexListMemory.pPool != nullptr
                                 ? vertexListSize + (static_cast<u32>(vertexListMemory.offset) - static_cast<u32>(cursor))
                                 : 0u;
        pList->commandUsed = 0;
        pList->poolSerial = vertexListMemory.poolSerial;
        pList->pCommandPool = vertexListMemory.pPool;
        pList->memoryBlock = reinterpret_cast<u64>(vertexListMemory.pBlock);
        if (pList->BeginImmediate({.loadKind = nn::gfx::LoadListKind::VertexList})) {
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
            const u64 start = nn::util::AlignUp<u64>(cursor, 4);
            pList->commandOffset = start;
            u64 left = size - start + memory.offset;
            if (left >= kMaxListSize) left = kMaxListSize;
            pList->commandSize = memory.pPool != nullptr ? static_cast<u32>(left) : 0u;
            pList->commandUsed = 0;
            pList->poolSerial = memory.poolSerial;
            pList->pCommandPool = memory.pPool;
            pList->memoryBlock = reinterpret_cast<u64>(memory.pBlock);
            if (pList->BeginImmediate({.loadKind = nn::gfx::LoadListKind::DrawList})) {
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
        // (shape_list_build_vertex_scratch inlined, named as a draw's measure)
        list.SetMemory(GetImmediateMemory(immediate), immediate.commandSize, true);
        if (list.BeginImmediate({.loadKind = nn::gfx::LoadListKind::DrawListMeasure})) {
            DrawShapeLod(*this, holder, static_cast<s32>(lod), 1);
            list.EndRecordedCommands();
        }
        EndMeasure(rm);
        total += MeasuredSize(list);
    }
    return total + nn::util::AlignUp(vertexListSize, 4);
}

void ShapeResource::SetupVertexLists(const ShapeSetupArg& arg) {
    u64 measured = 0;
    u32 ownerCount = 0;
    for (s32 slot = 0; slot < ShapeProgramSlots; ++slot) {
        ShapeProgramSlot& programSlot = slots[slot];
        const bool records = (listFlags & ListFlag_NoLodLists) == 0 && slot != NoVertexListSlot;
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
        if (!records || programSlot.pProgram == nullptr) continue;

        agl::DrawHolder holder;
        agl::lyr::OwnControlList list;
        agl::RenderManager& rm = agl::GetRenderManager();
        nn::os::LockMutex(&rm.immediateMutex);
        holder.SetList(&list);
        const agl::lyr::LayerList& immediate = rm.GetImmediateList();
        list.BeginInMemory(GetImmediateMemory(immediate), immediate.commandSize, true);
        RecordVertexList(holder, slot);
        list.EndRecordedCommands();
        EndMeasure(rm);
        measured += MeasuredSize(list);
    }

    if (vertexListSize == 0) {
        vertexListSize = static_cast<u32>(measured);
    } else if (measured - 1u < vertexListSize) {
        BuildVertexLists();
    } else {
        // (they do not fit the memory they were measured for the first time: none is called)
        constexpr agl::lyr::CommandListFlag kRecorded = agl::lyr::CommandListFlag::HasCommands | agl::lyr::CommandListFlag::Ended;
        for (s32 slot = 0; slot < ShapeProgramSlots; ++slot) {
            agl::lyr::OwnControlList* pList = slots[slot].pVertexList;
            if (slots[slot].vertexListOwner == slot && pList != nullptr) pList->flags = pList->flags & ~kRecorded;
        }
    }
    vertexListCount = static_cast<u8>(ownerCount);
}

ShapeResource::BindingCacheSize ShapeResource::CalcBindingCacheSize(s32 slot) const {
    const ShapeProgramSlot& programSlot = slots[slot];
    const auto* pProgram = static_cast<const DrawProgram*>(programSlot.pProgramObject);
    if (pProgram == nullptr || slot == NoVertexListSlot || (listFlags & ListFlag_NoLodLists) != 0) return {0, 0};
    // (the stand-ins: the render manager's blocks and the primitive White2D)
    const SceneViewLayout& layout = GetSceneViewLayout();
    agl::RenderManager& rm = agl::GetRenderManager();
    const agl::UniformBlock& uniformBlock = *rm.pSlotBlock;
    const agl::UniformBlock& storageBlock = *rm.pDefaultBlock;
    auto& white = *agl::GetPrimitiveTexture(agl::PrimitiveTexture::White2D);

    agl::DrawHolder holder;
    agl::lyr::OwnControlList list;
    // (the render manager's immediate memory, under its lock: what the binds record there is only measured)
    nn::os::LockMutex(&rm.immediateMutex);
    holder.SetList(&list);
    const agl::lyr::LayerList& immediate = rm.GetImmediateList();
    list.SetMemory(GetImmediateMemory(immediate), immediate.commandSize, true);
    list.BeginImmediate({.loadKind = nn::gfx::LoadListKind::BindingCacheMeasure});
    MarkCallsLists(holder.pCommands);
    nn::gfx::CommandBuffer(holder.pCommands).CallCommands(layout.standInList);

    const auto bindWhite = [&](u32 location) {
        if (location == agl::LocationWord::kNone) return;
        white.Refresh();
        agl::BindTextureIds(holder, location, white.textureId, white.samplerId);
    };
    bindWhite(pProgram->pTextures->materialA);
    bindWhite(pProgram->pTextures->materialB);
    const auto& programTextures = *static_cast<const ProgramTextures*>(programSlot.pTextures);
    for (s32 i = 0; i < programTextures.count; ++i) bindWhite(programTextures.entries[i].location);

    // (the material's block, the model's set of blocks, then the shape's and the skeleton's of the copy and the copy
    // before, in the game's order)
    const UniformLocations& uniforms = *pProgram->pUniforms;
    agl::record::BindBlock(uniformBlock, holder, uniforms.material, 0);
    for (const u32 location : uniforms.set) agl::record::BindBlock(uniformBlock, holder, location, 0);
    for (const u32 location : pProgram->pStorages->set) agl::record::BindBlock(storageBlock, holder, location, 0);
    agl::record::BindBlock(uniformBlock, holder, uniforms.shape, 0);
    agl::record::BindBlock(uniformBlock, holder, uniforms.skeleton, 0);
    agl::record::BindBlock(uniformBlock, holder, uniforms.shapeBefore, 0);
    agl::record::BindBlock(uniformBlock, holder, uniforms.skeletonBefore, 0);
    for (const ShapeLink* pLink = pLinks; pLink != nullptr; pLink = pLink->pNext) {
        DrawShapeLod(*this, holder, 0, 1);
        agl::record::BindBlock(uniformBlock, holder, uniforms.shape, 0);
        agl::record::BindBlock(uniformBlock, holder, uniforms.shapeBefore, 0);
    }
    list.EndRecordedCommands();
    EndMeasure(rm);
    return {MeasuredSize(list), (static_cast<u64>(list.controlUsed) + 0x7fu) & 0x1ffffff80ull};
}

void SetupShapeItem::RecordBindingCaches(s32 copy) {
    if ((bindingFlags & ItemBindingFlag::FixedEntries) != 0 || pEntries == nullptr) return;
    const ShapeResource& shape = *pShape;
    // (the entries' GPU memory block lies right before them: AllocShapeBindingEntries)
    const auto& block = *(reinterpret_cast<const agl::GPUMemBlockBase*>(pEntries) - 1);
    agl::detail::MemoryPool* pPool = block.GetMemoryPool();
    const u64 poolOffset = block.GetMemoryPoolOffset();
    const u32 poolSerial = pPool != nullptr ? pPool->GetSerial() : 0u;
    // (the caches' control memory: behind the entries, each entry's copies one after another)
    const u16 dataSize = shape.cacheDataSize;
    const u32 shapeEntryStride = static_cast<u32>(shape.cacheCount) * sizeof(ShapeBindingCache) + sizeof(ShapeBindingEntry);
    u8* pControl = pEntries + static_cast<u64>(shapeEntryStride) * shape.entryCount + static_cast<s64>(dataSize) * copy;

    agl::lyr::OwnControlList list;
    list.pName = *reinterpret_cast<const ShapeItemOfGame*>(this)->GetName();
    list.flags = list.flags | agl::lyr::CommandListFlag::NoCommandCallback;
    for (s32 slot = 0; slot < ShapeProgramSlots; ++slot) {
        const s8 entryIndex = slotEntries[slot];
        if (entryIndex == NoEntry || pShape->slots[slot].owner != slot) continue;
        ShapeBindingEntry& entry = GetEntry(entryIndex);
        if (entry.pProgram == nullptr) continue;
        const ShapeProgramSlot& programSlot = shape.slots[slot];
        const u16 listSize = programSlot.cacheListSize;
        if (listSize == 0) continue;

        // (no control memory of the caches: the list's own; the game asks the list's class for it)
        u8* pListControl = pControl;
        u32 controlSize = dataSize;
        if (pControl == nullptr) {
            list.flags = list.flags & ~agl::lyr::CommandListFlag::HasControlMemory;
            pListControl = reinterpret_cast<u8*>(nn::util::AlignUp(reinterpret_cast<std::uintptr_t>(list.controlMemory), 8));
            controlSize = agl::lyr::OwnControlList::ControlSize;
        } else {
            list.flags = list.flags | agl::lyr::CommandListFlag::HasControlMemory;
        }
        list.flags = list.flags & ~(agl::lyr::CommandListFlag::HasCommands | agl::lyr::CommandListFlag::Ended);
        list.controlSize = controlSize;
        list.controlUsed = 0;
        // (the copy's place in 32 bits, then the block's offset in its pool)
        list.commandOffset = poolOffset + (static_cast<u32>(copy) * listSize + programSlot.cacheListOffset);
        list.commandSize = pPool != nullptr ? listSize : 0u;
        list.commandUsed = 0;
        list.poolSerial = poolSerial;
        list.pCommandPool = pPool;
        list.memoryBlock = reinterpret_cast<u64>(&block);
        list.pControlMemory = pListControl;

        agl::DrawHolder holder;
        holder.SetList(&list);
        list.BeginImmediate({.loadKind = nn::gfx::LoadListKind::BindingCache});
        const agl::lyr::OwnControlList* pVertexList = pShape->slots[slot].pVertexList;
        if (pVertexList != nullptr && NN_UTIL_HAS_ANY(pVertexList->flags, agl::lyr::CommandListFlag::HasCommands)) {
            MarkCallsLists(holder.pCommands);
            nn::gfx::CommandBuffer(holder.pCommands).CallCommands(pVertexList->recorded);
        }
        BindItemResources(*this, holder, static_cast<const DrawProgram*>(programSlot.pProgramObject),
                          static_cast<const ProgramTextures*>(programSlot.pTextures), 0, static_cast<u32>(copy), false);
        list.EndRecordedCommands();

        ShapeBindingCache& cache = entry.GetCaches()[copy];
        if (NN_UTIL_HAS_ANY(list.flags, agl::lyr::CommandListFlag::HasCommands)) {
            cache.flags |= ShapeBindingCache::Flag_HasCommands;
            // (valid when the list ended)
            if (NN_UTIL_HAS_ANY(list.flags, agl::lyr::CommandListFlag::Ended)) {
                cache.flags |= ShapeBindingCache::Flag_Valid;
            } else {
                cache.flags &= static_cast<u8>(~ShapeBindingCache::Flag_Valid);
            }
            cache.recorded = std::move(list.recorded);
        } else {
            cache.flags = 0;
            cache.recorded.Reset();
        }
        pControl += static_cast<u64>(shape.cacheCount) * dataSize;
    }
}

}  // namespace gsys
