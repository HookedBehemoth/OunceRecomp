#include "agl/agl_OcclusionDepth.h"
#include "gsys/gsys_ModelViews.h"
#include "gsys/gsys_Occluder.h"
#include "nn/util/util_Memory.h"

namespace gsys {

namespace {
constexpr u64 CacheLineMask = 0x3f;
}  // namespace

void StageDepthGrid(const GridOccluder& o, DepthGridStaging& staging) {
    if ((o.flags & 0x21u) != 1u) {
        staging.width = 1;
        staging.height = 1;
        staging.invWidth = 1.0f;
        staging.invHeight = 1.0f;
        staging.cells[0] = o.current.farZ;
        return;
    }

    const s32 w = o.currentProj.nx;
    const s32 h = o.currentProj.ny;
    staging.width = w;
    staging.height = h;
    staging.invWidth = 1.0f / static_cast<f32>(w);
    staging.invHeight = 1.0f / static_cast<f32>(h);
    if (h < 1 || w < 1) return;

    u32 dst = 0;
    for (s32 j = 0; j < h; ++j) {
        for (s32 i = 0; i < w; ++i) {
            if (dst >= DepthGridMaxCells) return;
            const GridCell& c = o.pCells[j * w + i];
            staging.cells[dst++] = (c.flags & 3u) == 0 ? c.depth : o.current.farZ;
        }
    }
}

void UploadDepthGrid(const agl::UniformBlock& block, const DepthGridStaging& staging) {
    const u32 memberOffset = block.GetLayout()->pMembers[0].offset;
    nn::util::CopyMemory(block.GetCpuAddress() + memberOffset + NN_OFFSETOF(agl::OcclusionDepthData, occluderGrid), &staging, sizeof(staging));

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
