#include "gsys/gsys_ModelViews.h"
#include "gsys/gsys_Occluder.h"
#include "nn/util/util_Memory.h"

namespace gsys {

namespace {
constexpr u32 DepthGridMemberOffset = 0x1550;   // the grid in the depth buffer block's first member
constexpr u64 CacheLineMask = 0x3f;
}  // namespace

void UploadDepthGrid(const agl::UniformBlock& block, const DepthGridStaging& staging) {
    const u32 memberOffset = block.GetLayout()->pMembers[0].offset;
    nn::util::CopyMemory(block.GetCpuAddress() + memberOffset + DepthGridMemberOffset, &staging, sizeof(staging));

    const u32 copySize = AlignedElementSize(block);
    const agl::detail::MemoryPool* pPool = block.GetMemoryPool();
    if (pPool == nullptr || !IsCpuCached(*pPool)) return;
    const u32 element = static_cast<u32>(block.GetCopies() >> agl::UniformBlock::kCurrentCopyShift) * block.GetElementCount();
    const u64 start = static_cast<u64>(element) * copySize + block.GetMemoryPoolOffset();
    const u64 alignedStart = start & ~CacheLineMask;
    const u64 alignedEnd = (start + block.GetSize() + CacheLineMask) & ~CacheLineMask;
    FlushMappedRange(*pPool, alignedStart, alignedEnd - alignedStart);
}

}  // namespace gsys
