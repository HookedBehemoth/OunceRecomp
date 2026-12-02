#pragma once

#include "gsys/gsys_Env.h"

namespace gsys {

/// What a view's environment blocks and cameras are made with
struct ViewBlocksSetup {
    u32 envBlockCount = 0;
    u32 cameraCount = 0;
    u32 textureCount = 0;        // (meaning U)
    u32 copies = 0;
    u64 unk10 = 0;
};
static_assert(sizeof(ViewBlocksSetup) == 0x18);

/// The view's environment blocks, cameras and texture tables (ubo_view_env_blocks_create; not ported)
void CreateViewBlocks(RmViewRecord& view, const ViewBlocksSetup& setup, sead::Heap* pHeap);
/// The effects' default textures put into the core's slots (engine function, not ported)
void BindVfxDefaultTextures();
/// The frame's number (the frame object's +0xc; not ported)
u32 GetFrameNumber();

}  // namespace gsys
