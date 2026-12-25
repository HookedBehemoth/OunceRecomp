#pragma once

#include "engine/engine_Boundary.h"
#include "gsys/gsys_Env.h"
#include "nn/g3d/g3d_ShapeObj.h"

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

/// The ids of what a table of bindless handles holds, each kind in its order. The engine fills the three from lists with
/// room for 32, 14 and 16 ids: the numbers of textures, uniform buffers and storage buffers a console shader stage binds
struct TextureIdLists {
    /// The system textures' (s_SystemTextureIds), each once
    GUEST_CALL(system_texture_id_lists_init) void InitializeForSystem(sead::Heap* pHeap);

    sead::Buffer<s32> ids{};                 // +0x00: textures, a word of the table each: its handle
    // (two words of the table each; no list the engine makes has any, so what they are is only the guess above)
    sead::Buffer<s32> unk10{};               // +0x10
    sead::Buffer<s32> unk20{};               // +0x20
};
static_assert(NN_OFFSETOF(TextureIdLists, unk20) == 0x20);

/// The gsys_context block's layout: its 26 members
GUEST_CALL(ubo_context_layout_init) void InitializeViewBlockLayout(agl::UniformBlock& block, sead::Heap* pHeap);

/// The scene views' shared layout: the camera blocks' members and what a texture table holds
struct SceneViewLayout {
    /// Its blocks' layouts and the system textures' ids, on the context's heap (ubo_view_block_templates_init, without the
    /// list the engine records to measure with)
    void Initialize(const SetupAllocContext& context);

    const void* pVirtuals = nullptr;         // +0x000: the image's
    agl::UniformBlock viewBlock;             // +0x008: a layout without memory
    /// +0x090: the instances' and shapes' block (gsys_shape), a layout without memory: its members by
    /// nn::g3d::ShapeMemberTable's numbers (the LOD nibbles, ModelInstance::lodNibbles, are member 8's)
    agl::UniformBlock shapeBlock;
    agl::lyr::OwnControlList measureList;    // +0x118: the engine's list to measure with (its console memory unused)
    TextureIdLists textureIds;               // +0x380: the system textures'
};
static_assert(NN_OFFSETOF(SceneViewLayout, viewBlock) == 0x08);
static_assert(NN_OFFSETOF(SceneViewLayout, shapeBlock) == 0x90);
static_assert(NN_OFFSETOF(SceneViewLayout, measureList) == 0x118);
static_assert(NN_OFFSETOF(SceneViewLayout, textureIds) == 0x380);
static_assert(sizeof(SceneViewLayout) == 0x3b0);

/// The engine's globals: the shared layout, the ids of the system textures, the default block
__attribute__((weak)) extern const SceneViewLayout* s_pSceneViewLayout;
__attribute__((weak)) extern const s32 s_SystemTextureIds[];
inline const SceneViewLayout& GetSceneViewLayout() { return *s_pSceneViewLayout; }
/// The members' offsets of the instances' uniform block, from the scene layout
nn::g3d::ShapeMemberTable ReadShapeMembers();
inline s32 GetSystemTextureId(s32 slot) { return s_SystemTextureIds[slot]; }
const agl::UniformBlock* GetDefaultBlock();
/// The setup member's 16 colours, red in the top byte (who sets them: U)
const u32* GetViewSetupColors();

/// The view's environment blocks, cameras and texture tables (gsys_ViewBlocksCreate.cpp)
GUEST_REPLACE(ubo_view_env_blocks_create) void CreateViewBlocks(RmViewRecord& view, const ViewBlocksSetup& setup, sead::Heap* pHeap);
/// The effects' default textures put into the current core's slots: the white texture's and a depth one's (f_80dd77e0)
void BindVfxDefaultTextures();
/// The frame's number (the frame object's +0xc; not ported)
u32 GetFrameNumber();

}  // namespace gsys
