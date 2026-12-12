#include <cstring>
#include <new>

#include "gsys/gsys_ModelItems.h"
#include "agl/agl_DrawHolder.h"
#include "engine/engine_Calls.h"
#include "nn/gfx/gfx_ResourceBackend.h"
#include "sead/sead_Heap.h"

namespace gsys {

namespace {

using nn::g3d::ShapeMemberTable;

constexpr s32 InstanceAlignment = 8;
/// A GPU memory block's alignment on its heap
constexpr s32 BlockAlignment = 8;
/// The bytes of an NVN buffer builder
constexpr usize BufferBuilderSize = 0x100;
constexpr s32 ReportSize = 0x20;
constexpr u32 ReportAlignment = 0x10;
constexpr u32 ReportMemoryKind = 0x20;
constexpr u64 ReportPassed = 1;
/// An instance's own query: a row per frame, one report each
constexpr s32 OwnQueryRows = 3;
constexpr s32 OwnQuerySlots = 1;

constexpr f32 Identity[3][4] = {{1.0f, 0.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 1.0f, 0.0f}};
constexpr f32 Zero[4] = {};

template <typename T>
void WriteMember(u8* pElement, s32 member, const T& value) {
    std::memcpy(pElement + GetShapeBlock().GetLayout()->pMembers[member].offset, &value, sizeof(value));
}

}  // namespace

void WriteShapeBlockDefaults(u8* pElement, s32 skinCount, s32 index, u32 serial) {
    const agl::UniformBlock& shape = GetShapeBlock();
    const agl::UniformBlockMember* pMembers = shape.GetLayout()->pMembers;
    u8* pWorld = pElement + pMembers[ShapeMemberTable::Member_World].offset;
    for (const auto& row : Identity) {
        std::memcpy(pWorld, row, sizeof(row));
        pWorld += shape.GetMemberStride(ShapeMemberTable::Member_World) * sizeof(u32);
    }
    WriteMember(pElement, ShapeMemberTable::Member_SkinCount, skinCount);
    WriteMember(pElement, ShapeMemberTable::Member_Seed, 0.0f);
    WriteMember(pElement, ShapeMemberTable::Member_Index, index);
    WriteMember(pElement, ShapeMemberTable::Member_Unk4, 0.0f);
    WriteMember(pElement, ShapeMemberTable::Member_Offset, nn::util::Float3{0.0f, 0.0f, 0.0f});
    WriteMember(pElement, ShapeMemberTable::Member_Serial, serial);
    WriteMember(pElement, ShapeMemberTable::Member_Translation, nn::util::Float3{0.0f, 0.0f, 0.0f});
    WriteMember(pElement, ShapeMemberTable::Member_Unk8, 0.0f);
    WriteMember(pElement, ShapeMemberTable::Member_Opacity, 1.0f);
    u8* pRow = pElement + pMembers[ShapeMemberTable::Member_Rows].offset;
    for (s32 row = 0; row < ShapeMemberTable::RowCount; ++row) {
        std::memcpy(pRow, Zero, sizeof(Zero));
        pRow += shape.GetMemberStride(ShapeMemberTable::Member_Rows) * sizeof(u32);
    }
}

namespace {

/// Every copy of the instance's element, in date
void InitInstanceElements(ModelInstance& instance, s32 index, u32 serial) {
    instance.outdated = 0;
    for (u32 copy = 0; copy < instance.GetCopyCount(); ++copy) {
        WriteShapeBlockDefaults(instance.MapElement(copy), 0, index, serial);
        FlushElement(*instance.pUniformBlock, instance.GetElement(copy));
    }
}

void InitViewRecords(ModelInstance& instance, s32 viewCount, ModelInstanceHeap& heap) {
    instance.pViewRecords = nullptr;
    if (viewCount < 1) return;
    void* pMemory = AllocFromModelInstanceHeap(heap, sizeof(InstanceViewRecord) * static_cast<u64>(viewCount), InstanceAlignment);
    instance.pViewRecords = static_cast<InstanceViewRecord*>(pMemory);
    if (pMemory == nullptr) return;
    for (s32 v = 0; v < viewCount; ++v) {
        InstanceViewRecord& record = *new (&instance.pViewRecords[v]) InstanceViewRecord;
        record.pLodSource = &record.lod;
        record.visibilityMask = 0xffffffff;
        record.screenSize = 1.0f;
        record.querySlotCount = 0xffffffff;
        record.previousSlotCount = 0xffffffff;
    }
}

}  // namespace

void QueryBlock::MakeBuffer() {
    agl::RenderManager& manager = agl::GetRenderManager();
    if (state & kQueryBlockBufferLive) manager.FinalizeBuffer(&buffer, agl::RenderManager::ObjectKind_QueryBuffer);
    alignas(8) u8 builder[BufferBuilderSize];
    nn::gfx::GetResourceBackend().BufferBuilderFill(builder, agl::GetGraphicsDevice().pNvnDevice,
                                                    const_cast<agl::detail::MemoryPool*>(pMemory),
                                                    static_cast<s64>(reportOffset), reportBytes);
    manager.InitializeBuffer(&buffer, builder, agl::RenderManager::ObjectKind_QueryBuffer);
    state |= kQueryBlockBufferLive;
}

void QueryBlock::Allocate(void* pHeap, s32 rows, s32 slots) {
    const s32 count = slots * rows;
    const u64 size = static_cast<u64>(static_cast<s64>(count));
    agl::GPUMemBlockDesc desc;
    desc.size = size;
    desc.pHeap = pHeap;
    desc.alignment = ReportAlignment;
    desc.kind = ReportMemoryKind;
    desc.pName = engine::pOcclusionQueryName;

    // (the block made as the engine inlines its making: agl's block of the query's reports, its memory `count` reports)
    auto* pBlock = static_cast<agl::GPUMemBlockBase*>(
        agl::detail::AllocHeapMemory(pHeap, sizeof(agl::GPUMemBlockBase), BlockAlignment));
    pBlock->Construct(engine::pOcclusionQueryMemoryVirtuals, pHeap != nullptr ? pHeap : sead::GetCurrentHeap());
    // (the thread's heap asked again when the memory failed, its answer unused, as the game's check does)
    if (!agl::AllocGPUMemBlock(*pBlock, desc, ReportSize) && pHeap == nullptr) sead::GetCurrentHeap();
    pBlock->SetKind(static_cast<u16>(ReportMemoryKind));
    pMemory = pBlock->GetMemoryPool();
    reportOffset = pMemory ? pBlock->GetMemoryPoolOffset() : 0;
    poolSerial = pMemory ? pMemory->GetSerial() : 0;
    pReportMemory = pBlock;

    auto* pFlags = static_cast<u8*>(agl::detail::AllocHeapMemory(pHeap, size, InstanceAlignment));
    if (count != 0) std::memset(pFlags, 0, size);
    state |= kQueryBlockOwnsMemory;
    if (count > 0 && pFlags != nullptr) {
        flagCount = static_cast<u32>(count);
        pSlotFlags = pFlags;
    }
    rowCount = static_cast<u8>(rows);
    slotsPerRow = static_cast<u16>(slots);
    reportBytes = static_cast<u32>(count) * ReportSize;
    std::memset(pSlotFlags, 0, size);

    MakeBuffer();

    // (every report says the object was seen)
    u8* pReports = pReportMemory->GetMemoryPool() ? static_cast<u8*>(pReportMemory->GetMemoryPool()->GetCpuAddress()) : nullptr;
    if (pReports != nullptr) pReports += reportOffset;
    std::memset(pReports, 0, reportBytes);
    for (s32 i = 0; i < count; ++i) std::memcpy(pReports + ReportSize * i, &ReportPassed, sizeof(ReportPassed));
    if (pMemory && IsCpuCached(*pMemory)) {
        constexpr u64 FlushMask = 0x3f;
        const u64 first = reportOffset & ~FlushMask;
        FlushMappedRange(*pMemory, first, ((reportOffset + reportBytes + FlushMask) & ~FlushMask) - first);
    }
}

void InitModelInstances(ModelInstance* pFirst, s32 count, const ModelInstanceParams& params, SetupAllocContext* pCtx) {
    const bool ownQueries = params.ownQueries == 1;
    const u64 sphereSize = ownQueries ? sizeof(InstanceConditionalBlock) : sizeof(f32) * 4;
    // (any nonzero value asks for the queries' room)
    const u64 sphereRoom = params.ownQueries != 0 ? sizeof(InstanceConditionalBlock) : sizeof(f32) * 4;
    const s32 recordSize = params.viewCount * count * static_cast<s32>(sizeof(InstanceViewRecord));
    ModelInstanceHeap heap;
    InitModelInstanceHeap(heap, pCtx->pAllocator, static_cast<s64>(sphereRoom * count) + recordSize + sizeof(agl::UniformBlock),
                          InstanceAlignment);
    auto* pUniformBlock = new (AllocFromModelInstanceHeap(heap, sizeof(agl::UniformBlock), InstanceAlignment)) agl::UniformBlock;
    // (the engine's block: its memory is the game's ubo_object_pool_alloc's, which calls the block's own virtual functions)
    pUniformBlock->ConstructOfGame();
    if (count < 1) {
        FlushElement(*pUniformBlock, 0);
        return;
    }
    u8* pSpheres = static_cast<u8*>(AllocFromModelInstanceHeap(heap, sphereSize * count, InstanceAlignment));
    for (s32 i = 0; i < count; ++i) {
        if (ownQueries) {
            new (pSpheres + sphereSize * i) InstanceConditionalBlock;
        } else {
            std::memcpy(pSpheres + sphereSize * i, Zero, sizeof(Zero));
        }
    }

    const agl::UniformBlock& shape = GetShapeBlock();
    ShapeMemberTable table;
    for (s32 member = 0; member < ShapeMemberTable::MemberCount; ++member) table.offset[member] = shape.GetLayout()->pMembers[member].offset;

    for (s32 i = 0; i < count; ++i) {
        ModelInstance& instance = pFirst[i];
        instance.index = static_cast<u16>(i);
        const u32 serial = GetSceneList().instanceSerial++;
        if (i == 0) {
            pUniformBlock->InitLayout(shape.GetLayout(), shape.GetSize());
            pUniformBlock->AllocateMemoryOfGame(static_cast<sead::Heap*>(pCtx->pGpuHeap), 1, static_cast<s32>(params.copyCount) * count);
        }
        instance.pUniformBlock = pUniformBlock;
        instance.ring = static_cast<u16>((instance.ring & ~nn::g3d::RingState::CountMask) |
                                         (params.copyCount << nn::g3d::RingState::CountShift));
        InitViewRecords(instance, params.viewCount, heap);

        instance.pConditionalBlock = reinterpret_cast<InstanceConditionalBlock*>(pSpheres + sphereSize * i);
        if (ownQueries) {
            instance.flags |= ModelInstanceFlag::kEntryFrom90;
            instance.pConditionalBlock->Allocate(pCtx->pGpuHeap, OwnQueryRows, OwnQuerySlots);
            instance.pConditionalBlock->nearViews = 0;
        }
        instance.pWorldSphere = instance.GetComputedSphere();
        InitInstanceElements(instance, i, serial);
        SetModelWorldMatrixFull(1.0f, instance, Zero, &Identity[0][0], 0, table);
    }
    FlushElement(*pUniformBlock, 0);
}

}  // namespace gsys
