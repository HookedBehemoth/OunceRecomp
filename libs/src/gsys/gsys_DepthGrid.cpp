#include "agl/agl_OcclusionDepth.h"
#include "gsys/gsys_ModelViews.h"
#include "gsys/gsys_Occluder.h"
#include "nn/util/util_Memory.h"

namespace gsys {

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

}  // namespace gsys

namespace agl {

void DepthBufferEx::WriteDepthGrid(const gsys::DepthGridStaging& staging) {
    ShaderStorageBlock& block = occlusionData[currentSlot];
    u8* pData = block.GetCpuAddress();
    block.AskCpuRead(sizeof(OcclusionDepthData));
    pData += block.GetLayout()->pMembers[0].offset + NN_OFFSETOF(OcclusionDepthData, occluderGrid);
    nn::util::CopyMemory(pData, &staging, sizeof(staging));
    block.FlushCurrentCopy();
}

}  // namespace agl
