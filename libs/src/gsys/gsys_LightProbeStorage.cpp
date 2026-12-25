// The light probes' memory, made with the probes' file.
#include "gsys/gsys_LightProbeStorage.h"
#include "sead/sead_Heap.h"

#include <new>

#include "nn/util/util_Memory.h"
#include "gsys/gsys_BakeStream.h"
#include "sead/sead_Delegate1.h"
#include "nn/util/util_BitUtil.h"

namespace gsys {

namespace {

constexpr s32 kAlignment = 8;
constexpr u64 kBlockAlignment = 0x40;
constexpr u32 kMemberAlignment = 4;
constexpr u8 kTypeWords = 0x14;
constexpr u32 kMemoryAlignment = 0x40;
constexpr u32 kMemoryKind = 0x400;
constexpr s32 kCellCopies = 2;
constexpr u32 kSizeWords = sizeof(LightProbeSizes) / sizeof(u32);
constexpr u32 kHeaderWords = sizeof(LightProbeHeader) / sizeof(u32);
constexpr u32 kCellWords = sizeof(LightProbeCellData) / sizeof(u32);
constexpr u32 kNodeWords = sizeof(LightProbeNodeData) / sizeof(u32);
constexpr u32 kProbeWords = sizeof(LightProbeData) / sizeof(u32);

template <typename T>
T* NewArray(s32 count, sead::Heap* pHeap) {
    if (count <= 0) return nullptr;
    return new (pHeap, kAlignment, std::nothrow) T[static_cast<usize>(count)];
}

/// All the free places of a level's kind, `stride` elements each
void FillFreePlaces(LightProbeFreePlaces& free, s32 capacity, u32 first, u32 stride, sead::Heap* pHeap) {
    nn::os::LockMutex(&free.mutex);
    if (s32* pPlaces = NewArray<s32>(capacity, pHeap)) free.places.SetBuffer(pPlaces, capacity);
    for (s32 i = 0; i < capacity; ++i) free.places.Push(static_cast<s32>(first + stride * static_cast<u32>(i)));
    nn::os::UnlockMutex(&free.mutex);
}

/// The block over `offset` of the memory, with one member
void CreateBlock(agl::ShaderStorageBlock& block, u32 count, u32 words, const agl::GPUMemAddress& memory, u64 offset,
                 s32 copies, sead::Heap* pHeap) {
    block.DeclareOfGame(1, pHeap);
    block.AddMember(count, words, kTypeWords, kMemberAlignment);
    agl::GPUMemAddress address = memory;
    address.offset += offset;
    block.SetBuffer(address, copies, 1);
}

}  // namespace

u32 LightProbeStorage::GetProbeCount() const {
    u32 count = 0;
    for (s32 i = 0; i < levelCount; ++i) {
        const LightProbeLevel& level = levels.get(i);
        count += static_cast<u32>(level.cellCapacity) * level.probesPerCell;
    }
    return count;
}

u32 LightProbeStorage::GetNodeCount() const {
    u32 count = 0;
    for (s32 i = 0; i < levelCount; ++i) {
        const LightProbeLevel& level = levels.get(i);
        count += static_cast<u32>(level.cellCapacity) * level.nodesPerCell;
    }
    return count;
}

bool LightProbeStorage::CreateLevels(const LightProbeStorageSetup& setup, sead::Heap* pHeap) {
    const s32 count = pMeta->levelCount;
    LightProbeLevel* pLevels = NewArray<LightProbeLevel>(count, pHeap);
    if (pLevels == nullptr) return false;
    levels.setBuffer(count, pLevels);
    levelCount = pMeta->levelCount;

    u32 firstProbe = 0;
    u32 firstNode = 0;
    for (s32 i = 0; i < levelCount; ++i) {
        const LightProbeStorageSetup::Level& levelSetup = setup.levels[i];
        LightProbeLevel& level = levels.get(i);
        level.probesPerCell = levelSetup.probesPerCell;
        level.nodesPerCell = levelSetup.nodesPerCell;
        level.cellCapacity = levelSetup.cellCapacity;
        level.firstProbe = firstProbe;
        level.firstNode = firstNode;
        LightProbeCell* pCells = NewArray<LightProbeCell>(GetCellCount(), pHeap);
        if (pCells == nullptr) return false;
        level.cells.setBuffer(GetCellCount(), pCells);
        firstProbe += static_cast<u32>(levelSetup.cellCapacity) * levelSetup.probesPerCell;
        firstNode += static_cast<u32>(levelSetup.cellCapacity) * levelSetup.nodesPerCell;
    }
    return true;
}

bool LightProbeStorage::CreateRequests(s32 capacity, sead::Heap* pHeap) {
    nn::os::LockMutex(&requestMutex);
    LightProbeRequest* pRequests = NewArray<LightProbeRequest>(capacity, pHeap);
    if (pRequests != nullptr) {
        requests.SetBuffer(pRequests, capacity);
    } else {
        Finalize();   // (under the lock)
    }
    nn::os::UnlockMutex(&requestMutex);
    return pRequests != nullptr;
}

bool LightProbeStorage::CreateCells(sead::Heap* pHeap) {
    const s32 count = GetCellCount();
    LightProbeCellData* pCells = NewArray<LightProbeCellData>(count, pHeap);
    if (pCells == nullptr) return false;
    cells.setBuffer(count, pCells);
    return true;
}

void LightProbeStorage::CreateFreePlaces(sead::Heap* pHeap) {
    for (LightProbeLevel& level : levels) {
        FillFreePlaces(level.probes, level.cellCapacity, level.firstProbe, level.probesPerCell, pHeap);
        FillFreePlaces(level.nodes, level.cellCapacity, level.firstNode, level.nodesPerCell, pHeap);
    }
}

bool LightProbeStorage::CreateBlocks(sead::Heap* pHeap) {
    const u32 probeCount = GetProbeCount();
    const u32 nodeCount = GetNodeCount();
    const u64 headerOffset = nn::util::AlignUp<u64>(sizeof(LightProbeSizes), kBlockAlignment);
    const u64 cellOffset = headerOffset + nn::util::AlignUp<u64>(sizeof(LightProbeHeader), kBlockAlignment);
    const u64 nodeOffset = cellOffset + kCellCopies * nn::util::AlignUp<u64>(static_cast<u64>(cells.size()) * sizeof(LightProbeCellData), kBlockAlignment);
    const u64 probeOffset = nodeOffset + nn::util::AlignUp<u64>(u64{nodeCount} * sizeof(LightProbeNodeData), kBlockAlignment);

    agl::GPUMemBlockDesc desc;
    desc.size = probeOffset + u64{probeCount} * sizeof(LightProbeData);
    desc.pHeap = pHeap;
    desc.alignment = kMemoryAlignment;
    desc.kind = kMemoryKind;
    desc.pName = "Unknown";
    auto* pBlock = static_cast<agl::GameGPUMemBlock*>(
        agl::detail::AllocHeapMemory(pHeap, sizeof(agl::GPUMemBlockBase), kAlignment));
    pBlock->Construct(engine::pGpuMemBlockVirtuals, pHeap != nullptr ? pHeap : sead::GetCurrentHeap());
    if (!pBlock->Allocate(desc, 1) || pBlock->GetMemoryPool() == nullptr) {
        pBlock->Delete();
        return false;
    }

    agl::GPUMemAddress memory;
    memory.offset = pBlock->GetMemoryPoolOffset();
    memory.poolSerial = pBlock->GetMemoryPool()->GetSerial();
    memory.pPool = pBlock->GetMemoryPool();
    memory.pBlock = pBlock;
    CreateBlock(sizeBlock, 1, kSizeWords, memory, 0, 1, pHeap);
    CreateBlock(headerBlock, 1, kHeaderWords, memory, headerOffset, 1, pHeap);
    CreateBlock(cellBlock, static_cast<u32>(cells.size()), kCellWords, memory, cellOffset, kCellCopies, pHeap);
    CreateBlock(nodeBlock, nodeCount, kNodeWords, memory, nodeOffset, 1, pHeap);
    CreateBlock(probeBlock, probeCount, kProbeWords, memory, probeOffset, 1, pHeap);
    return true;
}

void LightProbeStorage::WriteBlocks() {
    sizes.cell = sizeof(LightProbeCellData);
    sizes.node = sizeof(LightProbeNodeData);
    sizes.probe = sizeof(LightProbeData);
    nn::util::CopyMemory(sizeBlock.GetMemberData(0), &sizes, sizeof(sizes));
    nn::util::CopyMemory(headerBlock.GetMemberData(0), &header, sizeof(header));
    nn::util::CopyMemory(cellBlock.GetMemberData(0), cells.data(), static_cast<usize>(cells.size()) * sizeof(LightProbeCellData));

    auto* pNodes = reinterpret_cast<LightProbeNodeData*>(nodeBlock.GetCpuAddress());
    const u32 nodeCount = GetNodeCount();
    for (u32 i = 0; i < nodeCount; ++i) pNodes[i] = LightProbeNodeData{};
    nn::util::FillMemory(probeBlock.GetCpuAddress(), 0, GetProbeCount() * sizeof(LightProbeData));

    for (const agl::ShaderStorageBlock* pBlock : {&sizeBlock, &headerBlock, &cellBlock, &nodeBlock, &probeBlock}) {
        pBlock->FlushCurrentCopy();
    }
}

bool LightProbeStorage::CreateAll(const LightProbeStorageSetup& setup, sead::Heap* pHeap) {
    pMeta = setup.pMeta;
    header = pMeta->header;
    if (!CreateLevels(setup, pHeap)) {
        Finalize();
        return false;
    }
    if (!CreateRequests(setup.requestCapacity, pHeap)) return false;
    if (!CreateCells(pHeap)) {
        Finalize();
        return false;
    }
    CreateFreePlaces(pHeap);
    if (!CreateBlocks(pHeap)) {
        Finalize();
        return false;
    }
    WriteBlocks();
    return true;
}

bool LightProbeStorage::Create(const LightProbeStorageSetup& setup, sead::Heap* pHeap) {
    if (NN_UTIL_HAS_ANY(flags, LightProbeStorageFlag::Created)) return false;
    flags = LightProbeStorageFlag::Created;
    if (!CreateAll(setup, pHeap)) return false;
    referenceCount = 0;
    return true;
}

void LightProbeStorage::Update() {
    nn::os::LockMutex(&requestMutex);
    const s32 count = requests.count;
    for (s32 i = 0; i != count; ++i) requests.At(i).delay -= 1;
    nn::os::UnlockMutex(&requestMutex);

    nn::os::LockMutex(&requestMutex);
    while (requests.count != 0 && requests.At(0).delay <= 0) {
        const LightProbeRequest& request = requests.At(0);
        requests.Pop();
        LightProbeFreePlaces& probes = levels.get(request.level).probes;
        nn::os::LockMutex(&probes.mutex);
        probes.places.Push(request.firstProbe);
        nn::os::UnlockMutex(&probes.mutex);
        LightProbeFreePlaces& nodes = levels.get(request.level).nodes;
        nn::os::LockMutex(&nodes.mutex);
        nodes.places.Push(request.firstNode);
        nn::os::UnlockMutex(&nodes.mutex);
        s_pProbeManager->pWorker->SendMessage(ProbeWorker::Message_Wake, sead::MessageQueue::BlockType::NoBlock);
    }
    nn::os::UnlockMutex(&requestMutex);

    // (the copy the game makes: one minus the current one)
    cellBlock.SetCurrentCopy(1u - cellBlock.GetCurrentCopy());
    nn::os::LockMutex(&cellMutex);
    nn::util::CopyMemory(cellBlock.GetMemberData(0), cells.data(),
                         static_cast<usize>(static_cast<s64>(cells.size())) * sizeof(LightProbeCellData));
    nn::os::UnlockMutex(&cellMutex);
    cellBlock.FlushCurrentCopy();
}

void LightProbeStorage::WriteCell(const LightProbeFile*, const LightProbeCellData& cell, const LightProbeFile& file) {
    // (the places as unsigned words, each element's offset added in 64 bits)
    u8* pProbes = probeBlock.GetCpuAddress() + u64{static_cast<u32>(cell.firstProbe)} * sizeof(LightProbeData);
    for (s32 i = 0; i != file.probeCount; ++i) {
        nn::util::CopyMemory(pProbes + u64{static_cast<u32>(i)} * sizeof(LightProbeData), &file.pProbes[i],
                             sizeof(LightProbeData));
    }
    probeBlock.FlushCurrentCopy();

    u8* pNodes = nodeBlock.GetCpuAddress() + u64{static_cast<u32>(cell.firstNode)} * sizeof(LightProbeNodeData);
    for (s32 i = 0; i != file.nodeCount; ++i) {
        const LightProbeFileNode& source = file.pNodes[i];
        auto* pNode = reinterpret_cast<LightProbeNodeData*>(pNodes + u64{static_cast<u32>(i)} * sizeof(LightProbeNodeData));
        for (s32 j = 0; j < 8; ++j) pNode->unk00[j] = static_cast<s16>(source.unk00[j]);
        pNode->unk18 = source.unk28;
        pNode->unk10 = source.unk20;
        pNode->unk1c = source.unk2c;
    }
    nodeBlock.FlushCurrentCopy();
}

}  // namespace gsys
