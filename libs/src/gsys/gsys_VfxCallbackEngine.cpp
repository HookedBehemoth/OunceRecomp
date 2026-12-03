// What gsys' callback object adds to the effects' draws, for the objects the engine made. It is the game's only one, and
// its other functions do nothing.
#include <bit>
#include <cstring>
#include <iterator>

#include "../gfx/gfx_NvnBackend.h"
#include "../vfx/vfx_EngineObjects.h"
#include "engine/engine_Calls.h"
#include "gsys/gsys_JobRecord.h"
#include "gsys/gsys_ScenePhaseParts.h"
#include "gsys/gsys_VfxCallback.h"
#include "gsys/gsys_VfxDraw.h"
#include "gsys/gsys_VfxSystemBind.h"
#include "nvn/nvn_Enum.h"
#include "nvn/nvn_Procs.h"
#include "nvn/nvn_State.h"

namespace gsys {
namespace {

// The shader block of an emitter set's own values
struct VfxSetBlock {
    f32 values[8] = {};
    nn::util::Float3 vector{};
    f32 scale = 1.0f;
    nn::util::Float3 color{};
    f32 reserved3c = 0.0f;
};
static_assert(sizeof(VfxSetBlock) == 0x40);

// Those values in the object that the set's user gives it (EmitterSet::GetCullState)
struct VfxSetValues {
    static constexpr u8 Flag_Vector = 1u << 7;
    static constexpr u8 Flag_Color = 1u << 3;

    u8 reserved00[8] = {};
    u8 vectorFlags = 0;
    u8 reserved09[2] = {};
    u8 colorFlags = 0;
    u8 reserved0c[0x10] = {};
    f32 values[8] = {};          // +0x1c
    u8 reserved3c[8] = {};
    f32 scale = 0.0f;            // +0x44
    u8 reserved48[0x28] = {};
    nn::util::Float3 vector{};   // +0x70
    u8 reserved7c[0xc] = {};
    nn::util::Float3 color{};    // +0x88
};
static_assert(NN_OFFSETOF(VfxSetValues, values) == 0x1c);
static_assert(NN_OFFSETOF(VfxSetValues, scale) == 0x44);
static_assert(NN_OFFSETOF(VfxSetValues, vector) == 0x70);
static_assert(NN_OFFSETOF(VfxSetValues, color) == 0x88);

const VfxGsysState& GetState() { return scene::GetObject<VfxGsysState>(engine::GetAddresses().pVfxGsys); }

VfxGsysGlobals GetGlobals() { return {&GetState(), static_cast<const VfxGsysDefaults*>(engine::GetAddresses().pVfxDefaults)}; }

VfxGfxContext& GetContext(const nn::vfx::CameraBlock& camera) { return *static_cast<VfxGfxContext*>(camera.pGfxContext); }

const VfxGroupSet& GetGroups(const nn::vfx::CameraBlock& camera) { return *static_cast<const VfxGroupSet*>(camera.pGroups); }

/// The polygon offset of a cascade, with the culling of the renderer's surface
void BindCascadeOffset(const nn::vfx::Renderer& renderer, const nn::vfx::CameraBlock& camera) {
    constexpr s32 kFirstCascade = 4;
    constexpr u32 kOffsetFill = 4;
    constexpr nvn::Face kCullFaces[] = {nvn::Face::None, nvn::Face::Back, nvn::Face::Front};
    const auto& pass = *reinterpret_cast<const JobPass*>(GetGroups(camera).pCullView);
    const nn::vfx::ParticleResource* pResource = nn::vfx::GetCommonResource(*renderer.GetResource());
    const s32 surface = pResource != nullptr ? pResource->displaySurfaceType : 0;

    const nvn::Procs& procs = nvn::GetProcs();
    void* pCmd = GetContext(camera).commandBuffer.GetNativeCommandBuffer();
    nvn::PolygonState state{};
    if (static_cast<u32>(surface) < std::size(kCullFaces)) procs.PolygonStateSetCullFace(&state, static_cast<u32>(kCullFaces[surface]));
    procs.PolygonStateSetFrontFace(&state, static_cast<u32>(nvn::FrontFace::Ccw));
    procs.PolygonStateSetPolygonMode(&state, static_cast<u32>(nvn::PolygonMode::Fill));
    procs.PolygonStateSetPolygonOffsetEnables(&state, kOffsetFill);
    procs.CommandBufferBindPolygonState(pCmd, &state);
    const u32* pOffset = pass.polygonOffsets[kFirstCascade + camera.cullPlaneSetIndex];
    procs.CommandBufferSetPolygonOffsetClamp(pCmd, std::bit_cast<f32>(pOffset[1]), std::bit_cast<f32>(pOffset[0]), 0.0f);
}

/// The states of the draw methods that have their own
void BindMethodState(const nn::vfx::Renderer& renderer, const nn::vfx::CameraBlock& camera, const nn::gfx::CommandBuffer& command) {
    constexpr u32 kRed = 1;
    constexpr u32 kGreen = 2;
    constexpr u32 kBlue = 4;
    constexpr s32 kFlag_SecondChannel = 7;
    nn::gfx::CommandBuffer* pColors = &GetContext(camera).commandBuffer;
    switch (camera.method) {
        case VfxDrawMethod_SceneOpaque:
        case VfxDrawMethod_SceneMask:
            if (camera.variation == 0) nn::gfx::NvnCommandBuffer(command).SetDepthStencilState(&GetState().opaqueDepthState);
            break;
        case 0x19:
            SetVfxColorWriteMask(pColors, kRed);
            break;
        case 4:
            SetVfxColorWriteMask(pColors, kRed | kGreen);
            break;
        case 0xe:
            SetVfxColorWriteMask(pColors, GetState().unkEea0 == 1 ? kBlue : kGreen);
            break;
        case 0xf:
            SetVfxColorWriteMask(pColors, renderer.TestFlag(kFlag_SecondChannel) ? kGreen : kRed);
            break;
        case VfxDrawMethod_SkyCloud:
            if (GetGroups(camera).pCullScene == nullptr) nvn::GetProcs().CommandBufferSetDepthClamp(pColors->GetNativeCommandBuffer(), 1);
            break;
        default:
            break;
    }
}

VfxSetBlock MakeSetBlock(const nn::vfx::EmitterSet& emitterSet) {
    VfxSetBlock block;
    const auto* pValues = reinterpret_cast<const VfxSetValues*>(emitterSet.GetCullState());
    if (pValues == nullptr) return block;
    std::memcpy(block.values, pValues->values, sizeof(block.values));
    if ((pValues->vectorFlags & VfxSetValues::Flag_Vector) != 0) block.vector = pValues->vector;
    block.scale = pValues->scale;
    if ((pValues->colorFlags & VfxSetValues::Flag_Color) != 0) block.color = pValues->color;
    return block;
}

}  // namespace

bool CheckVfxEmitterSet(const nn::vfx::EmitterSet& emitterSet, const nn::vfx::EmitterSetInfo& info) {
    const VfxCullView* pView = info.pCamera != nullptr ? GetGroups(*info.pCamera).pCullView : nullptr;
    return CullVfxEmitterSet(&emitterSet, &info, GetGlobals(), pView != nullptr ? &pView->occluder : nullptr);
}

void PrepareVfxRenderer(nn::vfx::Renderer& renderer, nn::vfx::RenderInfo& info) {
    constexpr usize kFunction_FindFloat = 3;
    constexpr char kName[] = "NSurface/AfterDofAutoSwitchDist";
    constexpr s32 kFlag_StaysAfterDof = 3;
    if (renderer.GetDrawPass() != VfxDrawMethod_AfterDof || renderer.TestFlag(kFlag_StaysAfterDof)) return;
    const f32* pDistance = nullptr;
    engine::GetCalls().vfx_object_find_float(engine::GetVirtual(&renderer, kFunction_FindFloat), &renderer, &pDistance, kName,
                                             sizeof(kName) - 1);
    if (pDistance != nullptr) {
        SwitchVfxRendererPass(&renderer, info, GetGlobals(), *pDistance);
    } else {
        SwitchVfxRendererPass(&renderer, info, GetGlobals());
    }
}

bool CheckVfxRenderer(const nn::vfx::Renderer& renderer, const nn::vfx::RenderInfo& info) {
    return CheckVfxRendererDraw(&renderer, info, nn::vfx::GetEngineResourceType(*renderer.GetResource()));
}

void BindVfxRenderer(const nn::vfx::Renderer& renderer, nn::vfx::RenderInfo& info, const nn::gfx::CommandBuffer& command) {
    constexpr u64 kAlignment = 0x100;
    constexpr s32 kCustomBlock = 2;
    constexpr s8 kNoSlot = -1;
    const nn::vfx::CameraBlock& camera = *info.pCamera;
    if (camera.viewKind == static_cast<s32>(VfxViewKind::Kind4)) BindCascadeOffset(renderer, camera);
    BindMethodState(renderer, camera, command);
    BindVfxTargetTextures(camera);

    const nn::vfx::TemporaryBuffer& ring = *info.pCoreRingBuffer;
    const s32 copy = static_cast<s32>(info.bufferSlot);
    u8* pRing = ring.Map(copy);
    const u64 offset = (*info.pCoreCursor + kAlignment - 1) & ~(kAlignment - 1);
    *info.pCoreCursor = offset + sizeof(VfxSetBlock);
    if (pRing == nullptr) return;
    const VfxSetBlock block = MakeSetBlock(*info.pEmitterSet);
    std::memcpy(pRing + offset, &block, sizeof(block));

    const u32 type = nn::vfx::GetEngineResourceType(*renderer.GetResource());
    if ((type == VfxDrawMethod_SkyCloud && camera.variation != 1) || type == VfxDrawMethod_FogPrePassHalf ||
        type == VfxDrawMethod_SceneTranslucentHalf || type == VfxDrawMethod_AfterDofHalf) {
        BindVfxDepthTexture(camera);
    }

    const nn::vfx::ParticleResource* pResource = nn::vfx::GetCommonResource(*renderer.GetResource());
    if (pResource == nullptr) return;
    const s8 variation = pResource->variationIndex[info.variation];
    const nn::vfx::SlotPair& slots = pResource->variations.pItems[variation].customConstantBufferSlots[kCustomBlock];
    const nn::gfx::GpuAddress address(ring.GetBaseAddress().GetValue() + ring.GetStride() * static_cast<u64>(static_cast<s64>(copy)) + offset,
                                      ring.GetBaseAddress().GetExtra());
    nn::gfx::NvnCommandBuffer nvnCommand(command);
    if (slots.vertex != kNoSlot) nvnCommand.SetConstantBuffer(slots.vertex, nn::gfx::ShaderStage_Vertex, address, sizeof(block));
    if (slots.pixel != kNoSlot) nvnCommand.SetConstantBuffer(slots.pixel, nn::gfx::ShaderStage_Pixel, address, sizeof(block));
}

void BindVfxPass(nn::vfx::Renderer& renderer, u64 passBit, const nn::vfx::CallbackDrawArgs& args) {
    const auto& fog = GetState().fogBlendStates;
    const nn::gfx::BlendState* const states[5] = {&fog[0], &fog[1], nullptr, nullptr, &fog[2]};
    nn::gfx::NvnCommandBuffer command(GetContext(*args.pCamera).commandBuffer);
    ApplyVfxBlendOverride(&renderer, passBit, args, &command, states);
}

}  // namespace gsys
