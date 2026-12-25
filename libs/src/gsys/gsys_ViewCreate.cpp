// A view's creation, when a scene loads.
#include "gsys/gsys_ViewCreate.h"
#include "agl/agl_TextureSampling.h"
#include "gsys/gsys_RenderPipeline.h"
#include "gsys/gsys_VfxDraw.h"
#include "nn/vfx/vfx_System.h"
#include "sead/sead_Delegate1.h"

namespace gsys {

namespace {

constexpr s32 kAlignment = 8;
constexpr u32 kCameraCount = 0x1c;
constexpr u32 kTextureTableCount = 0x20;
constexpr u32 kCopies = 2;
constexpr u32 kClusterCameraCount = 3;

void CreateDrawList(ViewDrawList& list, s32 capacity, sead::Heap* pHeap) {
    if (auto* pEntries = new (pHeap, kAlignment, std::nothrow) ViewDrawEntry[static_cast<usize>(capacity)]) {
        list.capacity = static_cast<u32>(capacity);
        list.pEntries = pEntries;
    }
}

RmViewShadowHolder* CreateShadowHolder(sead::Heap* pHeap) {
    auto* pHolder = new (pHeap, kAlignment) RmViewShadowHolder;
    for (s32& group : pHolder->vfxGroups) group = -1;
    return pHolder;
}

nn::gfx::DescriptorSlot SlotOf(const agl::TextureSamplerData& texture) {
    return nn::gfx::DescriptorSlot(static_cast<u64>(static_cast<s64>(texture.textureId)));
}

using MemberType = agl::UniformBlockMemberType;

struct ShapeMember {
    MemberType type;
    u8 count;
};
/// gsys_shape's, in nn::g3d::ShapeMemberTable's order
constexpr ShapeMember kShapeMembers[nn::g3d::ShapeMemberTable::MemberCount] = {
    {MemberType::Vec4, 3},  {MemberType::Uint, 1},  {MemberType::Float, 1}, {MemberType::Uint, 1},  {MemberType::Int, 1},
    {MemberType::Vec3, 1},  {MemberType::Int, 1},   {MemberType::Vec3, 1},  {MemberType::Int, 1},   {MemberType::Float, 1},
    {MemberType::Float, 1}, {MemberType::Float, 1}, {MemberType::Float, 1}, {MemberType::Vec4, 1},  {MemberType::Vec4, 8},
};
constexpr u32 kShapeMemberCapacity = 22;   // (what the engine makes room for; it has 15)

}  // namespace

void SceneViewLayout::Initialize(const SetupAllocContext& context) {
    shapeBlock.Declare(kShapeMemberCapacity, context.pAllocator);
    for (const ShapeMember& member : kShapeMembers) shapeBlock.AddMember(member.type, member.count);
    InitializeViewBlockLayout(viewBlock, context.pAllocator);
    textureIds.InitializeForSystem(context.pAllocator);
}

void BindVfxDefaultTextures() {
    const agl::TextureSamplerData& slotTexture = *agl::s_pPrimitiveTextures->Get(agl::PrimitiveTexture::White2D);
    const agl::TextureSamplerData& coreTexture = *agl::s_pPrimitiveTextures->Get(agl::PrimitiveTexture::Depth32_1);
    if (s_pVfxManager == nullptr) return;
    nn::vfx::System& system = *s_pVfxManager->pSystem;
    system.SetCoreSlot(static_cast<s32>(GetCoreIndex(s_CoreIndexSlot)), SlotOf(slotTexture));
    system.SetCoreTexture(static_cast<s32>(GetCoreIndex(s_CoreIndexSlot)), SlotOf(coreTexture));
}

void RmViewRecord::Create(u32 slot, const ViewSetup& setup, const ViewHeaps& heaps) {
    pShadowHolder = CreateShadowHolder(heaps.pHeap);
    BindVfxDefaultTextures();
    viewSlot = static_cast<u8>(slot);
    CreateViewBlocks(*this, {setup.envBlockCount, kCameraCount, kTextureTableCount, kCopies, setup.envUserDataSize}, heaps.pHeap);

    const s32 capacity = setup.drawListCapacity;
    if (capacity > 0) {
        for (ViewDrawList& list : drawLists) CreateDrawList(list, capacity, heaps.pHeap);
        if (auto** ppEntries = new (heaps.pHeap, kAlignment, std::nothrow) ViewDrawEntry*[static_cast<usize>(capacity)]) {
            ppSorted = ppEntries;
            sortedCount = 0;
            sortedCapacity = capacity;
        }
        flags54dc |= Flag54dc_DrawLists;
    }

    BeginFrameOfGame(false, 0, 0);
    unk0b = 0;
    for (u32 i = 5; i <= 22; ++i) GetCamera(i).viewFlags = GetCamera(i).viewFlags | agl::ViewCameraViewFlag::Unk0;
    for (u32 i = 0; i <= 9; ++i) GetCamera(i).viewFlags = GetCamera(i).viewFlags | agl::ViewCameraViewFlag::Unk4;

    occluder.Create(setup.occluderWidth, setup.occluderHeight, heaps.pHeap, heaps.pDebugHeap);
    occluder.producerProj.SetSize(setup.occluderWidth, setup.occluderHeight);
    occluder.currentProj.SetSize(setup.occluderWidth, setup.occluderHeight);
    occluder.flags |= GridOccluderFlag::kRebuildLevels;

    smallBlock.Create(setup.cluster, heaps.pHeap);
    for (u32 i = 0; i < kClusterCameraCount; ++i) GetCamera(i).pCluster = &smallBlock;
}

}  // namespace gsys
