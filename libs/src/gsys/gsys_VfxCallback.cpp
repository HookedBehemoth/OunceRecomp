// What gsys' callback object adds to the effects' draws. It is the game's only one, and its other functions do nothing.
#include "gsys/gsys_VfxCallback.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstring>
#include <iterator>
#include <limits>

#include "../vfx/vfx_RendererResources.h"
#include "engine/engine_Calls.h"
#include "gsys/gsys_JobRecord.h"
#include "gsys/gsys_ScenePhaseParts.h"
#include "gsys/gsys_VfxDraw.h"
#include "gsys/gsys_VfxSystemBind.h"
#include "nn/gfx/gfx_CommandBuffer.h"
#include "nn/util/util_Arithmetic.h"
#include "nn/util/util_Memory.h"
#include "nn/gfx/gfx_CommandBuffer.h"
#include "nn/gfx/gfx_Enum.h"

namespace gsys {

namespace {

constexpr f32 kUnitLengthEpsilon = 9.094947e-14f;
constexpr f32 kInfinityRescale = 1.25e-20f;

}  // namespace

void ApplyVfxBlendOverride(nn::vfx::Renderer* pRenderer,
                           u64 passBit,
                           const nn::vfx::CallbackDrawArgs& args,
                           nn::gfx::CommandBuffer* pCmd,
                           const nn::gfx::BlendState* const blendStates[5]) {
    const nn::vfx::CameraBlock* pCb = args.pCamera;
    if ((passBit & VfxBlendPassMask) == 0) {
        if (!(passBit & VfxBlendPassGrouped)) return;
        const auto* pGs = static_cast<const VfxGroupSet*>(pCb->pGroups);
        if (!pGs || pGs->pCullScene == nullptr) return;
    }
    const bool flag5 = pRenderer->TestFlag(5);
    const bool flag6 = pRenderer->TestFlag(6);
    const u64 index = flag6 ? 4ull : static_cast<u64>(flag5 ? 1u : 0u);
    const nn::gfx::BlendState* pState = blendStates ? blendStates[index] : nullptr;
    if (pCmd && pState) {
        pCmd->SetBlendState(pState);
    }
}

bool CullVfxEmitterSet(const nn::vfx::EmitterSet* pEmitterSet,
                       const nn::vfx::EmitterSetInfo* pInfo,
                       const GridOccluder* pOccluder) {
    if (!pEmitterSet || !pInfo) return false;
    const nn::vfx::CameraBlock* pCb = pInfo->pCamera;
    if (!pCb) return true;
    const u32 k = pCb->method - 4u;
    if (k <= 0x15u && ((0x201003u >> k) & 1u)) return true;

    const auto* pGs = static_cast<const VfxGroupSet*>(pCb->pGroups);
    const VfxCullView* pView = pGs->pCullView;
    if (!pView) return true;

    const u8* pCullState = pEmitterSet->GetCullState();
    if (pCullState && (pCullState[0xb] & 4u)) return true;
    if (!pEmitterSet->IsViewCullEnabled()) return true;
    if (static_cast<const VfxGsysState*>(hr_pVfxGsys)->cullFlags & 4u) return true;

    const f32* pCullRadius = pEmitterSet->GetCullRadius();
    f32 rad = 0.0f;
    if (pCullRadius && *pCullRadius != 0.0f) {
        rad = *pCullRadius;
    } else {
        rad = s_VfxGsysDefaults.defaultCullRadius;
    }

    const f32* scale = pEmitterSet->GetScale();
    // The largest scale component.
    const f32 s = scale[0] > scale[1] ? std::max(scale[2], scale[0]) : std::max(scale[2], scale[1]);

    f32 c[4] = {0.0f, 0.0f, 0.0f, 0.0f};
    const f32* pCullCentre = pEmitterSet->GetCullCentre();
    if (pCullCentre) nn::util::CopyMemory(c, pCullCentre, 12);

    const f32 r = s * rad;
    f32 cs[3];
    for (s32 i = 0; i < 3; ++i) cs[i] = c[i] * s;

    const f32 (*world)[4] = pEmitterSet->GetWorldMatrix();
    f32 p[3];
    for (s32 i = 0; i < 3; ++i) {
        p[i] = world[0][i] * cs[0] + world[1][i] * cs[1] + world[2][i] * cs[2] + world[3][i];
    }

    if (pCb->cullPlaneSetIndex != -1) {
        if (r <= 0.0f) return false;
        const auto* pM = static_cast<const VfxCullScene*>(pGs->pCullScene);
        const u32 vi = pCb->viewIndex < pM->recordCount ? pCb->viewIndex : 0u;
        const VfxCullRecord* pRec = &pM->pRecords[vi];
        const u32 set = static_cast<u32>(pCb->cullPlaneSetIndex);
        const VfxCullPlanes* pPl = &pRec->pSubs[set < pRec->subCount ? set : 0u];
        for (s32 i = 0; i < pPl->count; ++i) {
            const f32* q = pPl->planes[i < 24 ? i : 0];
            const f32 d = q[0] * p[0] + q[1] * p[1] + q[2] * p[2] - q[3];
            if (r < d) return false;
        }
    }

    if (const auto* pCam = static_cast<const VfxCullCamera*>(pCb->pCameraExtra)) {
        f32 q[4];
        for (s32 i = 0; i < 4; ++i) {
            q[i] = pCam->view[0][i] * p[0] + pCam->view[1][i] * p[1] + pCam->view[2][i] * p[2] + pCam->view[3][i];
        }
        const f32 nz = -q[2];
        if ((pCam->nearZ - r) > nz) return false;
        if (pCam->farZ < (nz - r)) return false;
        for (s32 j = 0; j < 4; ++j) {
            const f32 d = pCam->planes[j][0] * q[0] + pCam->planes[j][1] * q[1] + pCam->planes[j][2] * q[2] -
                          pCam->planes[j][3];
            if (!(d < r)) return false;
        }
    }

    if (!pEmitterSet->IsOccluderCullEnabled()) return true;
    if (!pOccluder) return true;
    const f32 (*vr)[4] = pView->occluder.current.view.m;
    const f32 z = vr[2][0] * p[0] + vr[2][1] * p[1] + vr[2][2] * p[2] + vr[2][3];
    const f32 nearest = -(z + r);
    if (pOccluder->minDepth > nearest) return true;
    const f32 x = vr[0][0] * p[0] + vr[0][1] * p[1] + vr[0][2] * p[2] + vr[0][3];
    const f32 y = vr[1][0] * p[0] + vr[1][1] * p[1] + vr[1][2] * p[2] + vr[1][3];
    const sead::Sphere3f viewSphere{{x, y, z}, r};
    const u32 t = TestOccluderSphere(*pOccluder, viewSphere, nearest);
    return t != 1u;
}

bool CheckVfxRendererDraw(const nn::vfx::Renderer* pRenderer, const nn::vfx::RenderInfo& info, u32 resType) {
    if (resType <= 0x19u && ((1u << resType) & 0x02010010u) != 0) {
        if (info.pEmitterSet->GetValue360() != 0) return false;
    }

    if (!pRenderer->TestFlag(0)) return true;

    const nn::vfx::CameraBlock* pCam = info.pCamera;
    const s32 drawPass = pRenderer->GetDrawPass();
    const u32 variation = pCam->variation;

    if (resType <= 0x1cu && ((1u << resType) & 0x14200000u) != 0) {
        if (variation != 1u && pRenderer->TestFlag(1)) return false;
    } else if (static_cast<u32>(drawPass) <= 0x16u &&
               ((0x400082u >> drawPass) & 1u) != 0 && variation == 1u) {
        return false;
    }

    if (drawPass == 5 && pCam->variation == 1u && pRenderer->TestFlag(2)) {
        return false;
    }
    return true;
}

void SwitchVfxRendererPass(const nn::vfx::Renderer* pRenderer,
                           nn::vfx::RenderInfo& info,
                           f32 afterDofAutoSwitchDist) {
    if (pRenderer->GetDrawPass() != 7) return;
    if (pRenderer->TestFlag(3)) return;
    const auto* pGs = static_cast<const VfxGsysState*>(hr_pVfxGsys);
    const u32 idx = 1u - pGs->dofRecordIndex;
    const VfxDofSwitchRecord& rec = pGs->dofRecords[idx < 2u ? idx : 0u];
    if (rec.enabled != 1u) return;

    const auto* pEm = reinterpret_cast<const VfxEmitterTranslation*>(info.pEmitter);
    f32 t[3];
    for (s32 k = 0; k < 3; ++k) t[k] = pEm->scale[k] * pEm->pDir[k] + pEm->pBase[k];

    const f32 (*world)[4] = info.pEmitterSet->GetWorldMatrix();
    f32 pos[3];
    for (s32 k = 0; k < 3; ++k) {
        pos[k] = t[0] * world[0][k] + t[1] * world[1][k] + t[2] * world[2][k] + world[3][k];
    }

    const f32 ex = pGs->cameraEye[0];
    const f32 ey = pGs->cameraEye[1];
    const f32 ez = pGs->cameraEye[2];
    f32 dx = pGs->cameraLook[0] - ex;
    f32 dy = pGs->cameraLook[1] - ey;
    f32 dz = pGs->cameraLook[2] - ez;
    f32 len = nn::util::Sqrt(dx * dx + dy * dy + dz * dz);
    if (len <= kUnitLengthEpsilon) {
        dx = 0.0f;
        dy = 0.0f;
        dz = 0.0f;
    } else {
        if (len == std::numeric_limits<f32>::infinity()) {
            dx *= kInfinityRescale;
            dy *= kInfinityRescale;
            dz *= kInfinityRescale;
            len = nn::util::Sqrt(dx * dx + dy * dy + dz * dz);
        }
        const f32 inv = 1.0f / len;
        dx *= inv;
        dy *= inv;
        dz *= inv;
    }

    const f32 px = pos[0] - ex;
    const f32 py = pos[1] - ey;
    const f32 pz = pos[2] - ez;
    const f32 dist = dx * px + dy * py + dz * pz;
    info.rendererPass = dist >= rec.nearDistance + afterDofAutoSwitchDist ? 6 : 7;
}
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

const VfxGsysState& GetState() { return *static_cast<VfxGsysState*>(hr_pVfxGsys); }

VfxGfxContext& GetContext(const nn::vfx::CameraBlock& camera) { return *static_cast<VfxGfxContext*>(camera.pGfxContext); }

const VfxGroupSet& GetGroups(const nn::vfx::CameraBlock& camera) { return *static_cast<const VfxGroupSet*>(camera.pGroups); }

/// The polygon offset of a cascade, with the culling of the renderer's surface
void BindCascadeOffset(const nn::vfx::Renderer& renderer, const nn::vfx::CameraBlock& camera) {
    constexpr s32 kFirstCascade = 4;
    constexpr u32 kOffsetFill = 4;
    constexpr nn::gfx::Face kCullFaces[] = {nn::gfx::Face::None, nn::gfx::Face::Back, nn::gfx::Face::Front};
    const auto& pass = *static_cast<const RmViewRecord*>(GetGroups(camera).pCullView);
    const nn::vfx::ParticleResource* pResource = nn::vfx::GetCommonResource(*renderer.GetResource());
    const s32 surface = pResource != nullptr ? pResource->displaySurfaceType : 0;

    void* pCmd = GetContext(camera).commandBuffer.GetNativeCommandBuffer();
    nn::gfx::CommandBuffer cmd(pCmd);
    nn::gfx::PolygonDesc polygon;
    if (static_cast<u32>(surface) < std::size(kCullFaces)) polygon.cullMode = static_cast<u8>(kCullFaces[surface]);
    polygon.frontFace = static_cast<u8>(nn::gfx::FrontFace::Ccw);
    polygon.polygonMode = static_cast<u8>(nn::gfx::PolygonMode::Fill);
    polygon.offsetEnables = kOffsetFill;
    cmd.BindPolygonDesc(polygon);
    f32 units = 0.0f;
    f32 factor = 0.0f;
    pass.GetPolygonOffset(kFirstCascade + camera.cullPlaneSetIndex, units, factor);
    cmd.GetBackend()->SetPolygonOffsetClamp(pCmd, factor, units, 0.0f);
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
            if (camera.variation == 0) nn::gfx::CommandBuffer::Wrap(command).SetDepthStencilState(&GetState().opaqueDepthState);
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
            if (GetGroups(camera).pCullScene == nullptr) {
                nn::gfx::CommandBuffer::Wrap(*pColors).GetBackend()->SetDepthClamp(pColors->GetNativeCommandBuffer(), true);
            }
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
    return CullVfxEmitterSet(&emitterSet, &info, pView != nullptr ? &pView->occluder : nullptr);
}

void PrepareVfxRenderer(nn::vfx::Renderer& renderer, nn::vfx::RenderInfo& info) {
    constexpr char kName[] = "NSurface/AfterDofAutoSwitchDist";
    constexpr s32 kFlag_StaysAfterDof = 3;
    if (renderer.GetDrawPass() != VfxDrawMethod_AfterDof || renderer.TestFlag(kFlag_StaysAfterDof)) return;
    const f32* pDistance = nullptr;
    info.pEmitter->FindRendererFloat(&pDistance, *nn::vfx::GetRendererData(*renderer.GetResource()), kName);
    if (pDistance != nullptr) {
        SwitchVfxRendererPass(&renderer, info, *pDistance);
    } else {
        SwitchVfxRendererPass(&renderer, info);
    }
}

bool CheckVfxRenderer(const nn::vfx::Renderer& renderer, const nn::vfx::RenderInfo& info) {
    return CheckVfxRendererDraw(&renderer, info, nn::vfx::GetResourceDrawPass(*renderer.GetResource()));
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

    const u32 type = nn::vfx::GetResourceDrawPass(*renderer.GetResource());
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
    nn::gfx::CommandBuffer nvnCommand = nn::gfx::CommandBuffer::Wrap(command);
    if (slots.vertex != kNoSlot) nvnCommand.SetConstantBuffer(slots.vertex, nn::gfx::ShaderStage_Vertex, address, sizeof(block));
    if (slots.pixel != kNoSlot) nvnCommand.SetConstantBuffer(slots.pixel, nn::gfx::ShaderStage_Pixel, address, sizeof(block));
}

void BindVfxPass(nn::vfx::Renderer& renderer, u64 passBit, const nn::vfx::CallbackDrawArgs& args) {
    const auto& fog = GetState().fogBlendStates;
    const nn::gfx::BlendState* const states[5] = {&fog[0], &fog[1], nullptr, nullptr, &fog[2]};
    nn::gfx::CommandBuffer command = nn::gfx::CommandBuffer::Wrap(GetContext(*args.pCamera).commandBuffer);
    ApplyVfxBlendOverride(&renderer, passBit, args, &command, states);
}

bool VfxSystemCallback::OnEmitterSetValuesInit(nn::vfx::EmitterSet* pSet, const nn::vfx::EmitterSetOwner&,
                                               nn::vfx::EmitterSetEventInfo&) {
    if (pSet == nullptr) return true;
    const u8* pEnabled = nullptr;
    pSet->FindBool(&pEnabled, "IsUserDataEnabled");
    return true;
}

bool VfxSystemCallback::OnEmitterModulesInit(nn::vfx::Emitter* pEmitter, const nn::vfx::EmitterOwner&,
                                             nn::vfx::EmitterEventInfo&) {
    if (pEmitter == nullptr) return true;
    const u8* pDisableAfterDof = nullptr;
    pEmitter->FindBool(&pDisableAfterDof, "NSurface/DisableAfterDofAutoSwitch");
    const s32* pBlendType = nullptr;
    pEmitter->FindInt(&pBlendType, "RenderSettings/BlendType");
    const s32* pUnderwater = nullptr;
    pEmitter->FindInt(&pUnderwater, "NSurface/UnderwaterDrawType");
    const u8* pDisableCube = nullptr;
    pEmitter->FindBool(&pDisableCube, "NSurface/DisableCubeMapDraw");
    const u8* pWetAll = nullptr;
    pEmitter->FindBool(&pWetAll, "NSurface/EnableWetToAllModel");

    nn::vfx::Renderer* const* ppRenderers = pEmitter->RenderersRef();
    const s32 rendererCount = pEmitter->GetRendererCount();
    for (s32 i = 0; i < rendererCount; ++i) {
        nn::vfx::Renderer* pRenderer = ppRenderers[i];
        if (pRenderer == nullptr) continue;
        if (pDisableAfterDof != nullptr) pRenderer->SetFlag(3, (*pDisableAfterDof & 1u) != 0);
        if (pUnderwater != nullptr) pRenderer->SetFlag(1, *pUnderwater == 3);
        if (pDisableCube != nullptr) pRenderer->SetFlag(2, (*pDisableCube & 1u) != 0);
        if (pWetAll != nullptr) pRenderer->SetFlag(7, (*pWetAll & 1u) != 0);
        if (pBlendType != nullptr) {
            if (*pBlendType == 0) pRenderer->SetFlag(4, true);
            else if (*pBlendType == 1) pRenderer->SetFlag(5, true);
            else if (*pBlendType == 4) pRenderer->SetFlag(6, true);
        }
    }
    return true;
}

nn::vfx::EmitterState VfxSystemCallback::OnEmitterSetState(f32, nn::vfx::EmitterSet* pSet, nn::vfx::StateCallbackInfo&) {
    if (pSet == nullptr) return nn::vfx::EmitterState_Continue;
    return nn::vfx::EmitterState_Continue;
}

}  // namespace gsys
