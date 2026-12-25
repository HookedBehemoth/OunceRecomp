#include <cstring>

#include "gsys/gsys_ModelItems.h"
#include "agl/agl_DrawHolder.h"
#include "gsys/gsys_RenderPipeline.h"
#include "gsys/gsys_ViewCreate.h"
#include "engine/engine_Calls.h"
#include "nn/gfx/gfx_ResourceBackend.h"
#include "nn/os/os_Atomic.h"
#include "sead/sead_Heap.h"
#include "nn/util/util_BitUtil.h"

namespace gsys {

namespace {

using nn::g3d::ShapeMemberTable;

constexpr s32 InstanceAlignment = 8;
/// A GPU memory block's alignment on its heap
constexpr s32 BlockAlignment = 8;
/// The room of an NVN buffer builder on the stack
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

const agl::UniformBlock& GetShapeBlock() { return GetSceneViewLayout().shapeBlock; }

void InitInstanceElements(const InstanceElementRef& ref, s32 skinCount, s32 index, u32 serial) {
    *ref.pOutdated = 0;
    const u32 copies = (*ref.pRing >> nn::g3d::RingState::CountShift) & 3u;
    for (u32 copy = 0; copy < copies; ++copy) {
        const agl::UniformBlock& block = *ref.pBlock;
        const s32 element = static_cast<s32>(copy) + ref.firstElement;
        WriteShapeBlockDefaults(block.GetCpuAddress() + static_cast<s64>(block.GetAlignedSize()) * element, skinCount, index,
                                serial);
        FlushElement(block, static_cast<u32>(element));
    }
}

namespace {

/// The instances' memory, taken in order from one allocation (the engine's allocator on the stack: no bound checked)
struct InstanceArena {
    u8* pBase = nullptr;
    u64 used = 0;

    void* Alloc(u64 size, u64 alignment) {
        const u64 cursor = reinterpret_cast<u64>(pBase) + used;
        const u64 aligned = nn::util::AlignUpToMultiple(cursor, alignment);
        used = used + size + (aligned - cursor);
        return reinterpret_cast<void*>(aligned);
    }
};

/// A view record at its start: no LOD forced, seen in every view, no queries (its byte +0x17 left as it was)
void InitViewRecord(InstanceViewRecord& record) {
    record.querySlotCount = 0xffffffff;
    record.previousSlotCount = 0xffffffff;
    record.resultSum = 0;
    record.viewDepth = 0.0f;
    record.lod = 0;
    record.occluderBits = 0;
    record.flags = 0;
    record.pQueryBlock = nullptr;
    record.pPreviousBlock = nullptr;
    record.resultRatio = 0.0f;
    record.readbackFrame = 0;
    record.pLodSource = &record.lod;
    record.visibilityMask = 0xffffffff;
    record.screenSize = 1.0f;
}

/// An instance's own query, a sphere query (its inlined constructor: the shape's center and radius are the instance's
/// sphere; +0x14, +0x1c, +0x3c and the report buffer +0x50 left as they were)
void ConstructInstanceQuery(InstanceConditionalBlock& query) {
    *reinterpret_cast<const void**>(&query) = engine::pSphereQueryVtable + agl::kVirtualTableHeader;
    query.reportBytes = 0;
    query.slotsPerRow = 0;
    query.rowCount = 0;
    query.row = 0;
    query.meshKind = 2;
    query.state = agl::cull::OcclusionQueryReportsState::None;
    query.nearViews = 0;
    query.flagCount = 0;
    query.pSlotFlags = nullptr;
    query.slotTotal = 0;
    query.issueFrame = 0;
    query.reportOffset = 0;
    query.poolSerial = 0;
    query.pMemory = nullptr;
    query.pReportMemory = nullptr;
    std::memset(query.sphere, 0, sizeof(query.sphere));
}

}  // namespace

void QueryBlock::MakeBuffer() {
    agl::RenderManager& manager = agl::GetRenderManager();
    if (NN_UTIL_HAS_ANY(state, agl::cull::OcclusionQueryReportsState::BufferLive)) manager.FinalizeBuffer(&buffer, agl::RenderManager::ObjectKind_QueryBuffer);
    NvnObjectStorage<NvnBufferBuilderObject, BufferBuilderSize> builder;
    nn::gfx::GetResourceBackend().BufferBuilderFill(&builder.object, agl::GetGraphicsDevice().pNvnDevice,
                                                    const_cast<agl::detail::MemoryPool*>(pMemory)->GetNvnMemoryPool(),
                                                    static_cast<s64>(reportOffset), reportBytes);
    manager.InitializeBuffer(&buffer, &builder.object, agl::RenderManager::ObjectKind_QueryBuffer);
    state = state | agl::cull::OcclusionQueryReportsState::BufferLive;
}

void QueryBlock::Allocate(sead::Heap* pHeap, s32 rows, s32 slots) {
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
    if (!pBlock->Allocate(desc, ReportSize) && pHeap == nullptr) sead::GetCurrentHeap();
    pBlock->SetKind(static_cast<u16>(ReportMemoryKind));
    pMemory = pBlock->GetMemoryPool();
    reportOffset = pMemory ? pBlock->GetMemoryPoolOffset() : 0;
    poolSerial = pMemory ? pMemory->GetSerial() : 0;
    pReportMemory = pBlock;

    auto* pFlags = static_cast<u8*>(agl::detail::AllocHeapMemory(pHeap, size, InstanceAlignment));
    if (count != 0) std::memset(pFlags, 0, size);
    state = state | agl::cull::OcclusionQueryReportsState::OwnsMemory;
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
    // (the queries' room for any nonzero ownQueries, the queries made for 1 only)
    const s64 sphereRoom = params.ownQueries != 0 ? static_cast<s64>(count) * static_cast<s64>(sizeof(InstanceConditionalBlock))
                                                  : static_cast<s64>(count) * static_cast<s64>(sizeof(f32) * 4);
    const s32 recordSize = params.viewCount * count * static_cast<s32>(sizeof(InstanceViewRecord));
    const s64 size = sphereRoom + recordSize + static_cast<s64>(sizeof(agl::UniformBlock));
    sead::Heap* pHeap = pCtx->pAllocator != nullptr ? pCtx->pAllocator : sead::GetCurrentHeap();
    InstanceArena arena;
    arena.pBase = static_cast<u8*>(pHeap->TryAlloc(static_cast<usize>(size), InstanceAlignment));

    // (the engine's block: its memory is the game's ubo_object_pool_alloc's, which calls the block's own virtual functions)
    auto* pUniformBlock = static_cast<agl::UniformBlock*>(arena.Alloc(sizeof(agl::UniformBlock), InstanceAlignment));
    if (pUniformBlock != nullptr) pUniformBlock->ConstructOfGame();
    if (count < 1) {
        FlushElement(*pUniformBlock, 0);
        return;
    }

    const bool ownQueries = params.ownQueries == 1;
    InstanceConditionalBlock* pQueries = nullptr;
    f32 (*pSpheres)[4] = nullptr;
    if (ownQueries) {
        pQueries = static_cast<InstanceConditionalBlock*>(arena.Alloc(sizeof(InstanceConditionalBlock) * static_cast<u64>(count),
                                                                      InstanceAlignment));
        if (pQueries != nullptr) {
            for (s32 i = 0; i < count; ++i) ConstructInstanceQuery(pQueries[i]);
        }
    } else {
        pSpheres = static_cast<f32(*)[4]>(arena.Alloc(sizeof(f32) * 4 * static_cast<u64>(count), InstanceAlignment));
        if (pSpheres != nullptr) std::memset(pSpheres, 0, sizeof(f32) * 4 * static_cast<u64>(count));
    }

    const agl::UniformBlock& shape = GetShapeBlock();
    for (s32 i = 0; i < count; ++i) {
        ModelInstance& instance = pFirst[i];
        instance.index = static_cast<u16>(i);
        // (an atomic add, relaxed, as the game's ldadd: model sets are made on several threads)
        const u32 serial =
            nn::os::AtomicRef<u32>(GetPipelineManager().instanceSerial).fetch_add(1, nn::os::MemoryOrder_Relaxed);
        if (i == 0) {
            pUniformBlock->InitLayout(shape.GetLayout(), shape.GetSize());
            pUniformBlock->AllocateMemoryOfGame(pCtx->pGpuHeap, 1, static_cast<s32>(params.copyCount) * count);
        }
        instance.pUniformBlock = pUniformBlock;
        instance.ring = static_cast<u16>((instance.ring & ~nn::g3d::RingState::CountMask) |
                                         (params.copyCount << nn::g3d::RingState::CountShift));

        InstanceViewRecord* pRecords = nullptr;
        if (params.viewCount >= 1) {
            pRecords = static_cast<InstanceViewRecord*>(
                arena.Alloc(sizeof(InstanceViewRecord) * static_cast<u64>(params.viewCount), InstanceAlignment));
            if (pRecords != nullptr) {
                for (s32 v = 0; v < params.viewCount; ++v) InitViewRecord(pRecords[v]);
            }
        }
        instance.pViewRecords = pRecords;

        if (ownQueries) {
            instance.flags |= ModelInstanceFlag::kEntryFrom90;
            instance.pConditionalBlock = &pQueries[i];
            instance.pConditionalBlock->Allocate(pCtx->pGpuHeap, OwnQueryRows, OwnQuerySlots);
            instance.pConditionalBlock->nearViews = 0;
            instance.pWorldSphere = instance.pConditionalBlock->sphere;
        } else {
            instance.pConditionalBlock = reinterpret_cast<InstanceConditionalBlock*>(pSpheres[i]);
            instance.pWorldSphere = pSpheres[i];
        }

        InstanceElementRef ref;
        ref.pBlock = instance.pUniformBlock;
        ref.firstElement = static_cast<s32>(instance.GetCopyCount() * instance.index);
        ref.pOutdated = &instance.outdated;
        ref.pRing = &instance.ring;
        InitInstanceElements(ref, 0, i, serial);
        SetModelWorldMatrixFull(1.0f, instance, Zero, &Identity[0][0], 0);
    }
    FlushElement(*pUniformBlock, 0);
}

}  // namespace gsys
