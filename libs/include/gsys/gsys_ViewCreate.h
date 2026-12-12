#pragma once

#include "engine/engine_Boundary.h"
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
/// What the scene layout's +0xa0 points to the pointer of: +0x64 the byte offset of the LOD nibbles in an instance's
/// uniform block (ModelInstance::lodNibbles, which FlushInstanceLod copies there)
struct InstanceUniformLayout {
    u8 unk00[0x64] = {};
    u32 lodMemberOffset = 0;   // +0x64
};

struct SceneViewLayout {
    u8 reserved000[8] = {};
    agl::UniformBlock viewBlock;             // +0x008: a layout without memory
    u8 reserved090[0x10] = {};
    const InstanceUniformLayout* const* ppInstanceLayout = nullptr;   // +0x0a0: (the game loads it twice)
    u8 reserved0a8[0x380 - 0xa8] = {};
    sead::Buffer<s32> textureIds{};          // +0x380: a texture handle each
    s32 unk390 = 0;                          // two words each
    u8 reserved394[0xc] = {};
    s32 unk3a0 = 0;                          // two words each
};
static_assert(NN_OFFSETOF(SceneViewLayout, viewBlock) == 0x08);
static_assert(NN_OFFSETOF(SceneViewLayout, ppInstanceLayout) == 0xa0);
static_assert(NN_OFFSETOF(InstanceUniformLayout, lodMemberOffset) == 0x64);
static_assert(NN_OFFSETOF(SceneViewLayout, textureIds) == 0x380);
static_assert(NN_OFFSETOF(SceneViewLayout, unk3a0) == 0x3a0);

/// The engine's globals: the shared layout, the ids of the system textures, the default block
__attribute__((weak)) extern const SceneViewLayout* const s_pSceneViewLayout;
__attribute__((weak)) extern const s32 s_SystemTextureIds[];
inline const SceneViewLayout& GetSceneViewLayout() { return *s_pSceneViewLayout; }
inline s32 GetSystemTextureId(s32 slot) { return s_SystemTextureIds[slot]; }
const void* GetPrimitiveTexture(s32 index);
const agl::UniformBlock* GetDefaultBlock();
/// The setup member's 16 colours, red in the top byte (who sets them: U)
const u32* GetViewSetupColors();

/// The view's environment blocks, cameras and texture tables (gsys_ViewBlocksCreate.cpp)
GUEST_REPLACE(ubo_view_env_blocks_create) void CreateViewBlocks(RmViewRecord& view, const ViewBlocksSetup& setup, sead::Heap* pHeap);
/// The effects' default textures put into the core's slots (engine function, not ported)
void BindVfxDefaultTextures();
/// The frame's number (the frame object's +0xc; not ported)
u32 GetFrameNumber();

}  // namespace gsys
