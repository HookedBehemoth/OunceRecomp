#pragma once

#include "gsys/gsys_Env.h"

namespace gsys {

/// What a view's environment blocks and cameras are made with
struct ViewBlocksSetup {
    u32 envBlockCount = 0;
    u32 cameraCount = 0;
    u32 textureTableCount = 0;
    u32 copies = 0;
    u64 envUserDataSize = 0;
};
static_assert(sizeof(ViewBlocksSetup) == 0x18);

/// The scene views' shared layout: the camera blocks' members and what a texture table holds
struct SceneViewLayout {
    u8 reserved000[8] = {};
    agl::UniformBlock viewBlock;             // +0x008: a layout without memory
    u8 reserved090[0x380 - 0x90] = {};
    sead::Buffer<s32> textureIds{};          // +0x380: a texture handle each
    s32 unk390 = 0;                          // two words each
    u8 reserved394[0xc] = {};
    s32 unk3a0 = 0;                          // two words each
};
static_assert(NN_OFFSETOF(SceneViewLayout, viewBlock) == 0x08);
static_assert(NN_OFFSETOF(SceneViewLayout, textureIds) == 0x380);
static_assert(NN_OFFSETOF(SceneViewLayout, unk3a0) == 0x3a0);

/// The engine's globals: the shared layout, the id of system texture `slot`, the default texture's handle, and whether
/// the depth range is 0..1
const SceneViewLayout& GetSceneViewLayout();
s32 GetSystemTextureId(s32 slot);
u64 GetDefaultTextureHandle();
u8 GetDepthRangeZeroToOne();

/// The view's environment blocks, cameras and texture tables (gsys_ViewBlocksCreate.cpp)
void CreateViewBlocks(RmViewRecord& view, const ViewBlocksSetup& setup, sead::Heap* pHeap);
/// The effects' default textures put into the core's slots (engine function, not ported)
void BindVfxDefaultTextures();
/// The frame's number (the frame object's +0xc; not ported)
u32 GetFrameNumber();

}  // namespace gsys
