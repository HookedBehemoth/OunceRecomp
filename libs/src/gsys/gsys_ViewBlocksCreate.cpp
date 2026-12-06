// A view's uniform blocks, cameras and texture tables, made with the view.
#include "gsys/gsys_EnvUniformBlock.h"
#include "gsys/gsys_ViewCreate.h"
#include "nn/util/util_Hash.h"
#include "nn/util/util_Memory.h"
#include "sead/sead_Delegate1.h"

namespace gsys {

namespace {

constexpr s32 kAlignment = 8;
constexpr s32 kCameraAlignment = 0x10;
constexpr u32 kMemberAlignment = 0x10;
constexpr u32 kEnvMemberCount = 10;
constexpr s32 kEnvMemberLights = 3;
constexpr s32 kEnvLightCount = 4;
constexpr s32 kViewMemberOnes = 12;
constexpr s32 kMaxTableWords = 30;   // a texture table copy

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

void InitEnvLights(agl::UniformBlock& block) {
    auto* pLights = reinterpret_cast<EnvBlockLight*>(block.GetMemberData(kEnvMemberLights));
    for (s32 i = 0; i < kEnvLightCount; ++i) {
        pLights[i].unk00 = {0.0f, 0.0f, 0.0f, 0.0f};
        pLights[i].unk10 = {0.0f, 0.0f, 0.0f};
        pLights[i].unk1c = {1.0f, 0.0f, 1.0f};
    }
    block.FlushCurrentCopy();
    block.SetCurrentCopy(0);
}

void CreateEnvBlocks(RmViewRecord& view, s32 count, s32 copies, sead::Heap* pHeap) {
    if (count > 0) {
        if (auto* pBlocks = new (pHeap, kAlignment, std::nothrow) EnvUniformBlock[static_cast<usize>(count)]) {
            view.envBlocks.setBuffer(count, pBlocks);
        }
    }
    for (s32 i = 0; i < view.envBlocks.size(); ++i) {
        agl::UniformBlock& block = view.envBlocks[i].block;
        if (i == 0) {
            DeclareEnvBlock(block, view.envUserDataSize, pHeap);
        } else {
            block.ShareLayout(view.envBlocks[0].block);
        }
        block.AllocateMemory(pHeap, copies, 1);
        InitEnvLights(block);

        EnvUniformBlock& env = view.envBlocks[i];
        env.pUserData = nullptr;
        env.userDataSize = 0;
        env.onWrite = sead::AnyDelegate1<EnvUserDataArg&>();
    }
}

void InitCameraCopy(agl::UniformBlock& block, u32 copy) {
    block.SetCurrentCopy(copy);
    nn::util::FillMemory(block.GetCpuAddress(), 0, block.GetSize() & ~3u);
    block.WriteMember(kViewMemberOnes, {1.0f, 1.0f, 1.0f, 1.0f});
    block.FlushCurrentCopy();
}

void CreateCameras(RmViewRecord& view, s32 count, s32 copies, sead::Heap* pHeap) {
    if (count > 0) {
        if (auto* pCameras = new (pHeap, kCameraAlignment, std::nothrow) agl::ViewCamera[static_cast<usize>(count)]) {
            for (s32 i = 0; i < count; ++i) pCameras[i].frustum.depthRangeZeroToOne = GetDepthRangeZeroToOne();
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
        camera.flags468 = agl::ViewCamera::Flag468_Unk6;
    }
}

// All tables' words are one allocation, whose first word counts the words given out
u64* TakeTableWords(u64* pWords, u64 count) {
    u64* pTaken = pWords + pWords[0];
    pWords[0] += count;
    return pTaken;
}

void CreateTextureTables(RmViewRecord& view, s32 count, s32 copies, sead::Heap* pHeap) {
    const SceneViewLayout& layout = GetSceneViewLayout();
    view.pTextureTableWords = new (pHeap, kAlignment, std::nothrow) u64[static_cast<usize>(count * copies * kMaxTableWords + 1)];
    view.pTextureTableWords[0] = 1;

    if (count > 0) {
        if (auto* pTables = new (pHeap, kAlignment, std::nothrow) ViewTextureTable[static_cast<usize>(count)]) {
            view.textureTables.setBuffer(count, pTables);
        }
    }
    for (ViewTextureTable& table : view.textureTables) {
        if (copies > 0) {
            if (auto** ppWords = new (pHeap, kAlignment, std::nothrow) u64*[static_cast<usize>(copies)]) {
                table.copies.setBuffer(copies, ppWords);
            }
        }
        table.current = 0;
        for (u64*& pWords : table.copies) {
            const s32 words = layout.textureIds.size() + (layout.unk3a0 + layout.unk390) * 2;
            pWords = TakeTableWords(view.pTextureTableWords, static_cast<u64>(static_cast<s64>(words)));
        }
    }
}

u8 FindTableIndex(const SceneViewLayout& layout, s32 textureId) {
    for (s32 i = 0; i < layout.textureIds.size(); ++i) {
        if (layout.textureIds[i] == textureId) return static_cast<u8>(i);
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
