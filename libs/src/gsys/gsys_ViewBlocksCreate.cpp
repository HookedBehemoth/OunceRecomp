// A view's uniform blocks, cameras and texture tables, made with the view (gsys::CreateViewBlocks). The objects are
// the engine's, made in place as its inlined constructors make them: the game's code reads them too.
#include <new>

#include "agl/agl_OcclusionDepth.h"
#include "engine/engine_Calls.h"
#include "gsys/gsys_EnvUniformBlock.h"
#include "gsys/gsys_ViewCreate.h"
#include "nn/util/util_Hash.h"
#include "nn/util/util_Memory.h"
#include "sead/sead_Delegate1.h"

namespace gsys {

const agl::UniformBlock* GetDefaultBlock() { return agl::s_pRenderManager->pDefaultBlock; }

namespace {

constexpr s32 kAlignment = 8;
constexpr s32 kCameraAlignment = 0x10;
constexpr u32 kMemberAlignment = 0x10;
constexpr u32 kEnvMemberCount = 10;
constexpr s32 kEnvMemberLights = 3;
constexpr s32 kEnvLightCount = 4;
constexpr s32 kViewMemberOnes = 12;
constexpr s32 kMaxTableWords = 30;   // a texture table copy
constexpr agl::ViewCameraViewFlag kNewCameraFlags = agl::ViewCameraViewFlag::Unk6;
constexpr f32 kCameraViewParam = 2.0f;

// The members' types (agl's numbers)
constexpr u8 kTypeVec3 = 7;
constexpr u8 kTypeVec4 = 8;
constexpr u8 kTypeWords = 0x14;

// A light of the environment block (its unk28 is not set)
struct EnvBlockLight {
    nn::util::Float4 unk00;
    nn::util::Float3 unk10;
    nn::util::Float3 unk1c;
    f32 unk28[2];
};
static_assert(sizeof(EnvBlockLight) == 0x30);

/// sead's nothrow array allocation on the heap (the thread's current one for null): null when it fails
void* AllocateArray(usize size, sead::Heap* pHeap, s32 alignment) {
    return ::operator new[](size, pHeap, alignment, std::nothrow);
}

/// The empty writer (sead's dummy delegate, its table only), as the engine's AnyDelegate1 holds it
void ClearEnvWriter(EnvUniformBlock& env) {
    *reinterpret_cast<const void**>(&env.onWrite) = engine::pEnvWriteDummyVirtuals;
}

/// An environment block as the inlined constructor leaves it
void ConstructEnvBlock(EnvUniformBlock& env) {
    env.block.ConstructOfGame();
    ClearEnvWriter(env);
    env.writeClaimed = 0;
}

void DeclareEnvBlock(agl::UniformBlock& block, u32 userDataSize, sead::Heap* pHeap) {
    block.Declare(kEnvMemberCount, pHeap);
    block.AddMember(1, 4, kTypeWords, kMemberAlignment);
    block.AddMember(1, 12, kTypeWords, kMemberAlignment);
    block.AddMember(2, 12, kTypeWords, kMemberAlignment);
    block.AddMember(kEnvLightCount, 12, kTypeWords, kMemberAlignment);
    block.AddMember(1, 3, kTypeVec3, kMemberAlignment);
    block.AddMember(1, 3, kTypeVec3, kMemberAlignment);
    block.AddMember(1, 3, kTypeVec3, kMemberAlignment);
    block.AddMember(6, 4, kTypeVec4, kMemberAlignment);
    block.AddMember(1, 8, kTypeWords, kMemberAlignment);
    if (userDataSize != 0) block.AddMember(1, userDataSize / sizeof(u32), kTypeWords, kMemberAlignment);
}

/// The lights of the current copy, flushed; the first copy is the current one after
void InitEnvLights(agl::UniformBlock& block) {
    auto* pLights = reinterpret_cast<EnvBlockLight*>(block.GetMemberData(kEnvMemberLights));
    for (s32 i = 0; i < kEnvLightCount; ++i) {
        pLights[i].unk00 = {0.0f, 0.0f, 0.0f, 0.0f};
        pLights[i].unk10 = {0.0f, 0.0f, 0.0f};
        pLights[i].unk1c = {1.0f, 0.0f, 1.0f};
    }
    block.SetCurrentCopy(0);
}

void CreateEnvBlocks(RmViewRecord& view, s32 count, s32 copies, sead::Heap* pHeap) {
    if (count > 0) {
        auto* pBlocks = static_cast<EnvUniformBlock*>(AllocateArray(static_cast<usize>(count) * sizeof(EnvUniformBlock), pHeap, kAlignment));
        if (pBlocks != nullptr) {
            for (s32 i = 0; i < count; ++i) ConstructEnvBlock(pBlocks[i]);
            view.envBlocks.setBuffer(count, pBlocks);
        }
    }
    for (s32 i = 0; i < view.envBlocks.size(); ++i) {
        agl::UniformBlock& block = view.envBlocks.mBuffer[i].block;
        if (i == 0) {
            DeclareEnvBlock(block, view.envUserDataSize, pHeap);
        } else {
            block.ShareLayout(view.envBlocks.mBuffer[0].block);
        }
        block.AllocateMemory(pHeap, copies, 1);
        InitEnvLights(block);

        EnvUniformBlock& env = view.envBlocks[i];
        env.pUserData = nullptr;
        env.userDataSize = 0;
        ClearEnvWriter(env);
    }
}

/// A camera as the inlined constructor leaves it (the cull volume, the user data and the padding as they were)
void ConstructCamera(agl::ViewCamera& camera) {
    camera.viewMatrix = sead::Frustum::kIdentity43;
    camera.inverseView = sead::Frustum::kIdentity43;
    camera.frustum.ConstructOfGame(static_cast<u8>(agl::s_GraphicsDepthMode));   // (its low byte)
    camera.pOccluder = nullptr;
    camera.pCluster = nullptr;
    camera.pDepthGrid = nullptr;
    camera.occluderIndexThreshold = 0;
    camera.viewParam = kCameraViewParam;
    camera.viewBlock.ConstructOfGame();
    camera.viewFlags = agl::ViewCameraViewFlag::None;
    camera.flags = agl::ViewCameraFlag::None;
    camera.id = 0xffffffffu;
}

void InitCameraCopy(agl::UniformBlock& block, u32 copy) {
    block.SetCurrentCopy(copy);
    nn::util::FillMemory(block.GetCpuAddress(), 0, block.GetSize() & ~3u);
    block.WriteMember(kViewMemberOnes, {1.0f, 1.0f, 1.0f, 1.0f});
}

void CreateCameras(RmViewRecord& view, s32 count, s32 copies, sead::Heap* pHeap) {
    if (count > 0) {
        auto* pCameras = static_cast<agl::ViewCamera*>(AllocateArray(static_cast<usize>(count) * sizeof(agl::ViewCamera), pHeap, kCameraAlignment));
        if (pCameras != nullptr) {
            for (s32 i = 0; i < count; ++i) ConstructCamera(pCameras[i]);
            view.cameraCount = static_cast<u32>(count);
            view.pCameras = pCameras;
        }
    }
    const u32 viewHash = nn::util::UpdateCrc32(nn::util::Crc32InitialValue, reinterpret_cast<u64>(&view));
    for (u32 i = 0; i < view.cameraCount; ++i) {
        agl::ViewCamera& camera = view.pCameras[i];
        camera.viewBlock.ShareLayout(GetSceneViewLayout().viewBlock);
        camera.viewBlock.AllocateMemory(pHeap, copies, 1);
        for (s32 copy = 0; copy < copies; ++copy) InitCameraCopy(camera.viewBlock, static_cast<u32>(copy));
        camera.id = ~nn::util::UpdateCrc32(viewHash, reinterpret_cast<u64>(&camera));
        camera.viewFlags = kNewCameraFlags;
    }
}

// All tables' words are one allocation, whose first word counts the words given out
u64* TakeTableWords(u64* pWords, u64 count) {
    u64* pTaken = pWords + pWords[0];
    pWords[0] += count;
    return pTaken;
}

/// A texture table as the inlined constructor leaves it
void ConstructTextureTable(ViewTextureTable& table) {
    table.copies.mSize = 0;
    table.copies.mBuffer = nullptr;
    table.written = 0;
}

void CreateTextureTables(RmViewRecord& view, s32 count, s32 copies, sead::Heap* pHeap) {
    const SceneViewLayout& layout = GetSceneViewLayout();
    const s32 tableCopies = count * copies;
    // (as the engine's new[] of a negative count: a size of all ones)
    const usize wordsSize = tableCopies < 0 ? ~usize{0} : static_cast<usize>(tableCopies * kMaxTableWords + 1) * sizeof(u64);
    view.pTextureTableWords = static_cast<u64*>(AllocateArray(wordsSize, pHeap, kAlignment));
    view.pTextureTableWords[0] = 1;

    if (count > 0) {
        auto* pTables = static_cast<ViewTextureTable*>(AllocateArray(static_cast<usize>(count) * sizeof(ViewTextureTable), pHeap, kAlignment));
        if (pTables != nullptr) {
            for (s32 i = 0; i < count; ++i) ConstructTextureTable(pTables[i]);
            view.textureTables.setBuffer(count, pTables);
        }
    }
    for (ViewTextureTable& table : view.textureTables) {
        if (copies > 0) {
            constexpr usize kPointerSize = sizeof(nn::gfx::DescriptorHandle*);
            if (void* const pMemory = AllocateArray(static_cast<usize>(copies) * kPointerSize, pHeap, kAlignment)) {
                table.copies.setBuffer(copies, static_cast<nn::gfx::DescriptorHandle**>(pMemory));
            }
        }
        table.written = 0;
        for (nn::gfx::DescriptorHandle*& pHandles : table.copies) {
            const s32 words = layout.textureIds.ids.size() + (layout.textureIds.unk20.size() + layout.textureIds.unk10.size()) * 2;
            u64* const pWords = TakeTableWords(view.pTextureTableWords, static_cast<u64>(static_cast<s64>(words)));
            pHandles = reinterpret_cast<nn::gfx::DescriptorHandle*>(pWords);
        }
    }
}

u8 FindTableIndex(const SceneViewLayout& layout, s32 textureId) {
    for (s32 i = 0; i < layout.textureIds.ids.size(); ++i) {
        if (layout.textureIds.ids.mBuffer[i] == textureId) return static_cast<u8>(i);
    }
    return RmViewTextureState::NotInTable;
}

}  // namespace

void CreateViewBlocks(RmViewRecord& view, const ViewBlocksSetup& setup, sead::Heap* pHeap) {
    const s32 copies = static_cast<s32>(setup.copies);
    view.envUserDataSize = static_cast<u32>(setup.envUserDataSize);
    CreateEnvBlocks(view, static_cast<s32>(setup.envBlockCount), copies, pHeap);
    CreateCameras(view, static_cast<s32>(setup.cameraCount), copies, pHeap);
    CreateTextureTables(view, static_cast<s32>(setup.textureTableCount), copies, pHeap);

    for (s32 i = 0; i < RmViewRecord::TextureCount; ++i) {
        view.textureStates[i].tableIndex = FindTableIndex(GetSceneViewLayout(), GetSystemTextureId(i));
    }
    view.unk4c8 = 0;
    for (f32& distance : view.splitDistances) distance = 0.0f;
    for (f32& value : view.unk4e8) value = 0.0f;
    view.WriteSceneView(0);

    for (const agl::UniformBlock*& pBlock : view.pBlocks538) pBlock = GetDefaultBlock();
}

}  // namespace gsys
