// What gsys' callback object adds to the effects' draws. It is the game's only one, and its other functions do nothing.
#include "gsys/gsys_VfxCallback.h"
#include "nn/util/util_MinMax.h"
#include "nn/vfx/vfx_EmitterInit.h"

#include <bit>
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
#include "nn/os/os_Atomic.h"
#include "nn/util/util_Arithmetic.h"
#include "nn/util/util_Math.h"
#include "nn/util/util_Memory.h"
#include "nn/gfx/gfx_CommandBuffer.h"
#include "nn/gfx/gfx_Enum.h"
#include "nn/util/util_BitUtil.h"

namespace gsys {

namespace {

constexpr f32 kUnitLengthEpsilon = 9.094947e-14f;
constexpr f32 kInfinityRescale = 1.25e-20f;

/// A renderer's flag bits as the callbacks use them (nn::vfx::Renderer's): set when it is made and started, from its
/// tag and settings (OnRendererCreate, OnRendererStart)
enum class SurfaceRendererFlag : s32 {
    Surface = 0,            // a surface renderer (kSurfaceRendererTag): the others have none of the bits below
    UnderwaterType3 = 1,    // NSurface/UnderwaterDrawType 3, for a pass it moves: drawn in variation 1 only
    NoCubeMapDraw = 2,      // NSurface/DisableCubeMapDraw (pass 5): not in variation 1
    NoAfterDofSwitch = 3,   // NSurface/DisableAfterDofAutoSwitch, or the set's flag
    BlendType0 = 4,         // RenderSettings/BlendType 0 (nothing reads it: the blend state 0 is the one without a bit)
    BlendType1 = 5,         // RenderSettings/BlendType 1: the blend state 1
    BlendType4 = 6,         // RenderSettings/BlendType 4: the blend state 4
    WetToAllModel = 7,      // NSurface/EnableWetToAllModel (pass 0xf): the green channel, not the red
};

bool HasFlag(const nn::vfx::Renderer& renderer, SurfaceRendererFlag flag) { return renderer.TestFlag(static_cast<s32>(flag)); }
void SetFlag(nn::vfx::Renderer& renderer, SurfaceRendererFlag flag, bool isSet) { renderer.SetFlag(static_cast<s32>(flag), isSet); }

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
    const bool isType1 = HasFlag(*pRenderer, SurfaceRendererFlag::BlendType1);
    const bool isType4 = HasFlag(*pRenderer, SurfaceRendererFlag::BlendType4);
    const u64 index = isType4 ? 4ull : static_cast<u64>(isType1 ? 1u : 0u);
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
        rad = s_pVfxGsysDefaults->defaultCullRadius;
    }

    const f32* scale = pEmitterSet->GetScale();
    // The largest scale component.
    const f32 s = scale[0] > scale[1] ? nn::util::Max(scale[2], scale[0]) : nn::util::Max(scale[2], scale[1]);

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

    if (!HasFlag(*pRenderer, SurfaceRendererFlag::Surface)) return true;

    const nn::vfx::CameraBlock* pCam = info.pCamera;
    const s32 drawPass = pRenderer->GetDrawPass();
    const u32 variation = pCam->variation;

    if (resType <= 0x1cu && ((1u << resType) & 0x14200000u) != 0) {
        if (variation != 1u && HasFlag(*pRenderer, SurfaceRendererFlag::UnderwaterType3)) return false;
    } else if (static_cast<u32>(drawPass) <= 0x16u &&
               ((0x400082u >> drawPass) & 1u) != 0 && variation == 1u) {
        return false;
    }

    if (drawPass == 5 && pCam->variation == 1u && HasFlag(*pRenderer, SurfaceRendererFlag::NoCubeMapDraw)) {
        return false;
    }
    return true;
}

void SwitchVfxRendererPass(const nn::vfx::Renderer* pRenderer,
                           nn::vfx::RenderInfo& info,
                           f32 afterDofAutoSwitchDist) {
    if (pRenderer->GetDrawPass() != 7) return;
    if (HasFlag(*pRenderer, SurfaceRendererFlag::NoAfterDofSwitch)) return;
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

/// The flags of the values below: whether the vector or the colour is given (each in its own byte)
enum class VfxSetValueFlag : u8 {
    Color = 1u << 3,
    Vector = 1u << 7,
};
NN_UTIL_ENUM_FLAGS(VfxSetValueFlag)

// Those values in the object that the set's user gives it (EmitterSet::GetCullState)
struct VfxSetValues {
    u8 reserved00[8] = {};
    VfxSetValueFlag vectorFlags = {};
    u8 reserved09[2] = {};
    VfxSetValueFlag colorFlags = {};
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
// vfx_gsys_renderer_polygon_state
void BindCascadeOffset(const nn::vfx::Renderer& renderer, const nn::vfx::CameraBlock& camera) {
    constexpr s32 kFirstCascade = 4;
    constexpr u32 kOffsetFill = 4;
    constexpr nn::gfx::Face kCullFaces[] = {nn::gfx::Face::None, nn::gfx::Face::Back, nn::gfx::Face::Front};
    const auto& pass = *static_cast<const RmViewRecord*>(GetGroups(camera).pCullView);
    const nn::vfx::ShaderResourceBase* pResource = nn::vfx::GetCommonResource(*renderer.GetResource());
    const s32 surface = pResource != nullptr ? pResource->displaySurfaceType : 0;

    NvnCommandBufferObject* pCmd = GetContext(camera).commandBuffer.GetNativeCommandBuffer();
    nn::gfx::CommandBuffer cmd(pCmd);
    nn::gfx::PolygonDesc polygon;
    if (static_cast<u32>(surface) < std::size(kCullFaces)) polygon.cullMode = static_cast<u8>(kCullFaces[surface]);
    polygon.frontFace = static_cast<u8>(nn::gfx::FrontFace::Cw);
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
    nn::gfx::CommandBuffer* pColors = &GetContext(camera).commandBuffer;
    switch (camera.method) {
        case VfxDrawMethod_SceneOpaque:
        case VfxDrawMethod_SceneMask:
            if (camera.variation == 0) nn::gfx::CommandBuffer::Wrap(command).SetDepthStencilState(&GetState().opaqueDepthState);
            break;
        case 0x19:
            SetVfxColorWriteMask(pColors, nn::gfx::ChannelMask_R);
            break;
        case 4:
            SetVfxColorWriteMask(pColors, nn::gfx::ChannelMask_R | nn::gfx::ChannelMask_G);
            break;
        case 0xe:
            SetVfxColorWriteMask(pColors, GetState().isDungeonMode == 1 ? nn::gfx::ChannelMask_B : nn::gfx::ChannelMask_G);
            break;
        case 0xf:
            SetVfxColorWriteMask(pColors, HasFlag(renderer, SurfaceRendererFlag::WetToAllModel) ? nn::gfx::ChannelMask_G : nn::gfx::ChannelMask_R);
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
    if (nn::util::HasAny(pValues->vectorFlags, VfxSetValueFlag::Vector)) block.vector = pValues->vector;
    block.scale = pValues->scale;
    if (nn::util::HasAny(pValues->colorFlags, VfxSetValueFlag::Color)) block.color = pValues->color;
    return block;
}

}  // namespace

bool CheckVfxEmitterSet(const nn::vfx::EmitterSet& emitterSet, const nn::vfx::EmitterSetInfo& info) {
    const VfxCullView* pView = info.pCamera != nullptr ? GetGroups(*info.pCamera).pCullView : nullptr;
    return CullVfxEmitterSet(&emitterSet, &info, pView != nullptr ? &pView->occluder : nullptr);
}

void PrepareVfxRenderer(nn::vfx::Renderer& renderer, nn::vfx::RenderInfo& info) {
    constexpr char kName[] = "NSurface/AfterDofAutoSwitchDist";
    if (renderer.GetDrawPass() != VfxDrawMethod_AfterDof || HasFlag(renderer, SurfaceRendererFlag::NoAfterDofSwitch)) return;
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
    const u64 offset = nn::util::AlignUp(*info.pCoreCursor, kAlignment);
    *info.pCoreCursor = offset + sizeof(VfxSetBlock);
    if (pRing == nullptr) return;
    const VfxSetBlock block = MakeSetBlock(*info.pEmitterSet);
    std::memcpy(pRing + offset, &block, sizeof(block));

    const u32 type = nn::vfx::GetResourceDrawPass(*renderer.GetResource());
    if ((type == VfxDrawMethod_SkyCloud && camera.variation != 1) || type == VfxDrawMethod_FogPrePassHalf ||
        type == VfxDrawMethod_SceneTranslucentHalf || type == VfxDrawMethod_AfterDofHalf) {
        BindVfxDepthTexture(camera);
    }

    const nn::vfx::ShaderResourceBase* pResource = nn::vfx::GetCommonResource(*renderer.GetResource());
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

namespace {

constexpr u64 kSurfaceRendererTag = 0xd6588e7ca18f9c7e;   // the renderers the game's surface settings are for

nn::vfx::Heap& GetSetHeap() {
    return *static_cast<VfxManager*>(hr_pVfxManager)->pSystem->GetHostSetHeap();
}

}  // namespace

// f_82bf0f40: gives the set's data back, and its owner's when no set keeps it any more
void VfxSystemCallback::OnEmitterSetDestroy(nn::vfx::EmitterSet* pSet, const nn::vfx::EmitterSetDestroyInfo&) {
    if (!pSet->IsAlive()) return;
    auto* pData = static_cast<VfxSetUserData*>(pSet->GetUserData());
    if (pData == nullptr) return;
    VfxSetUserDataOwner* pOwner = pData->pOwner;
    const s32 count = nn::os::AtomicRef<s32>(pOwner->referenceCount).fetch_sub(1);
    if (count == 1 && pOwner->referenceCount == 0) GetSetHeap().Free(pOwner);
    pData->pOwner = nullptr;
    GetSetHeap().Free(pData);
    pSet->SetUserData(nullptr);
}

// f_80559ea0: a surface renderer of these passes is drawn in these methods
bool VfxSystemCallback::OnRendererCreate(nn::vfx::Renderer* pRenderer, nn::vfx::RendererResource*,
                                         nn::vfx::RendererCreateInfo&) {
    if (!nn::vfx::HasRendererTag(*pRenderer->GetResource(), kSurfaceRendererTag)) return true;
    SetFlag(*pRenderer, SurfaceRendererFlag::Surface, true);
    u64 mask = 0;
    switch (pRenderer->GetDrawPass()) {
        case 7:
        case 0x1c: mask = 0xc0; break;
        case 0x1a: mask = 2; break;
        case 0x15: mask = 0x400000; break;
        default: return true;
    }
    pRenderer->SetMethodMask(mask);
    return true;
}

// f_80559f70: the surface renderer's settings, as flags and its pass
bool VfxSystemCallback::OnRendererStart(nn::vfx::Renderer* pRenderer, nn::vfx::RendererResource*,
                                        nn::vfx::RendererStartInfo& info) {
    const auto* pSetData = static_cast<const u8*>(info.pEmitterSet->GetUserData());
    const s32 pass = pRenderer->GetDrawPass();
    if ((pass & ~1) == 0xc) info.pEmitter->SetComputeMask(2);
    if (!HasFlag(*pRenderer, SurfaceRendererFlag::Surface)) return true;

    const auto findBool = [&](std::string_view name) -> u8 {
        const u8* pValue = nullptr;
        pRenderer->FindBool(&pValue, name);
        return pValue != nullptr ? *pValue : 0;
    };
    s32 newPass = -1;
    switch (pass) {
        case 0xf: SetFlag(*pRenderer, SurfaceRendererFlag::WetToAllModel, (findBool("NSurface/EnableWetToAllModel") & 1) != 0); break;
        case 5: SetFlag(*pRenderer, SurfaceRendererFlag::NoCubeMapDraw, (findBool("NSurface/DisableCubeMapDraw") & 1) != 0); break;
        case 0x1a: newPass = 1; break;
        case 0x15: newPass = 0x16; break;
        case 0x1c: newPass = 7; break;
        default: break;
    }
    if (newPass >= 0) {
        pRenderer->SetDrawPass(newPass);
        const s32* pUnderwater = nullptr;
        pRenderer->FindInt(&pUnderwater, "NSurface/UnderwaterDrawType");
        SetFlag(*pRenderer, SurfaceRendererFlag::UnderwaterType3, pUnderwater != nullptr && *pUnderwater == 3);
    }
    u8 stays = findBool("NSurface/DisableAfterDofAutoSwitch");
    if (pSetData != nullptr) stays |= (pSetData[0xb] & 0x40) >> 6;
    SetFlag(*pRenderer, SurfaceRendererFlag::NoAfterDofSwitch, (stays & 1) != 0);

    const s32* pBlendType = nullptr;
    pRenderer->FindInt(&pBlendType, "RenderSettings/BlendType");
    switch (*pBlendType) {   // (the game does not check that there is one)
        case 0: SetFlag(*pRenderer, SurfaceRendererFlag::BlendType0, true); break;
        case 1: SetFlag(*pRenderer, SurfaceRendererFlag::BlendType1, true); break;
        case 4: SetFlag(*pRenderer, SurfaceRendererFlag::BlendType4, true); break;
        default: break;
    }
    return true;
}

bool VfxNameFilter::Contains(const char* pName, const char* pSecondName) {
    // Equal up to the first 0, and within 0x400001 characters
    const auto isEqual = [](const char* pA, const char* pB) {
        for (u32 left = 0x400001; left != 0; --left, ++pA, ++pB) {
            if (*pA != *pB) return false;
            if (*pA == '\0') return true;
        }
        return false;
    };
    nn::os::LockMutex(&mutex);
    bool isFound = false;
    for (u32 i = 0; i < recordCount; ++i) {
        VfxNameFilterRecord& record = pRecords[i];
        if (record.isUsed != 1) continue;
        *(record.pName + static_cast<u64>(record.nameSize) - 1) = '\0';
        if (record.pName != pName && !isEqual(record.pName, pName)) continue;
        *(record.pSecondName + static_cast<u64>(record.secondNameSize) - 1) = '\0';
        if (record.pSecondName == pSecondName || isEqual(record.pSecondName, pSecondName)) {
            isFound = true;
            break;
        }
    }
    nn::os::UnlockMutex(&mutex);
    return isFound;
}

namespace {

constexpr f32 FacingEpsilon = std::bit_cast<f32>(0x29cccccdu);      // g_83e604ac
constexpr f32 FacingRescale = std::bit_cast<f32>(0x1f13cd3bu);      // g_83e60ccc: for a length that is +inf
constexpr f32 FacingNearlyZ = std::bit_cast<f32>(0x3f7fbe77u);      // g_83e60ac4

// A vector made unit length: zero when not longer than the epsilon, rescaled first when its length overflows
nn::util::Float3 NormalizeFacing(f32 x, f32 y, f32 z) {
    const f32 length = nn::util::math::sqrt(nn::util::math::fma(z, z, nn::util::math::fma(y, y, x * x)));
    if (length <= FacingEpsilon) return {0.0f, 0.0f, 0.0f};
    if (length == std::numeric_limits<f32>::infinity()) {
        const f32 a = x * FacingRescale, b = y * FacingRescale, c = z * FacingRescale;
        const f32 inverse = 1.0f / nn::util::math::sqrt(nn::util::math::fma(c, c, nn::util::math::fma(b, b, a * a)));
        return {inverse * a, inverse * b, inverse * c};
    }
    const f32 inverse = 1.0f / length;
    return {inverse * x, inverse * y, inverse * z};
}

// The set's matrix turned so that its Y axis points along the data's direction, its axes as long as the old
// matrix's second row, its translation's y the data's height (in f_80040cd0)
void FaceDirection(nn::vfx::EmitterSet* pSet, const VfxSetUserData& data) {
    nn::util::MatrixColumnMajor4x3f matrix = pSet->GetMatrix();
    const f32 vx = data.direction.x, vy = data.direction.y, vz = data.direction.z;
    const f32 lengthSquared =
        nn::util::math::fma(matrix.c[2].y, matrix.c[2].y, nn::util::math::fma(matrix.c[1].y, matrix.c[1].y, matrix.c[0].y * matrix.c[0].y));
    // Across the direction and z, or x when the direction is nearly z
    f32 rx = 0.0f, rz = 1.0f;
    if (nn::util::math::fabs(nn::util::math::fma(vy, 0.0f, vx * 0.0f) + vz) > FacingNearlyZ) {
        rx = 1.0f;
        rz = 0.0f;
    }
    const nn::util::Float3 u = NormalizeFacing(nn::util::math::fma(rz, vy, -(vz * 0.0f)), nn::util::math::fma(rx, vz, -(rz * vx)),
                                               nn::util::math::fma(-rx, vy, vx * 0.0f));
    const nn::util::Float3 w = NormalizeFacing(nn::util::math::fma(u.y, vz, -(u.z * vy)), nn::util::math::fma(u.z, vx, -(u.x * vz)),
                                               nn::util::math::fma(u.x, vy, -(u.y * vx)));
    const f32 length = nn::util::math::sqrt(lengthSquared);
    const f32 tx = matrix.c[3].x, tz = matrix.c[3].z;
    matrix.c[0] = {u.x * length, u.y * length, u.z * length, 0.0f};
    matrix.c[1] = {length * vx, vy * length, vz * length, 0.0f};
    matrix.c[2] = {w.x * length, w.y * length, w.z * length, 0.0f};
    matrix.c[3] = {tx, data.facingHeight, tz, 0.0f};
    pSet->SetMatrix(matrix);
}

// The largest of four plane distances; NaN when one is
f32 MaxPropagatingNan(const f32 (&values)[4]) {
    f32 largest = values[0];
    for (s32 i = 1; i < 4; ++i) {
        if (nn::util::math::isnan(largest) || nn::util::math::isnan(values[i])) {
            largest = std::numeric_limits<f32>::quiet_NaN();
        } else if (values[i] > largest) {
            largest = values[i];
        }
    }
    return largest;
}

}  // namespace

// f_80040cd0: the set's cull and hide bits from the game's data, its facing and its motion; Finish / Stop from the
// state's flags
nn::vfx::EmitterState VfxSystemCallback::OnEmitterSetState(f32, nn::vfx::EmitterSet* pSet, nn::vfx::StateCallbackInfo&) {
    auto* pData = static_cast<VfxSetUserData*>(pSet->GetUserData());
    if (pData == nullptr) return nn::vfx::EmitterState_Continue;
    VfxGsysState& state = *s_pVfxGsys;
    VfxSetUserDataOwner* pOwner = pData->pOwner;
    const VfxOwnerInfo* pInfo = pOwner != nullptr ? pOwner->pInfo : nullptr;
    using Flag = VfxSetUserDataFlag;
    const Flag original = pData->flags;
    Flag flags = original & ~Flag::Culled;
    pData->flags = flags;

    // Culled: by the state, or (after 300 frames) when the set's sphere is outside the view and the set did not
    // move since the last time
    u32 isCulled = nn::util::HasAny(original, Flag::CullWithState) ? (state.flags >> VfxGsysState::EventPlaysBit & 1) : 0;
    if (isCulled == 0 && state.noSetCull != 1) {
        if (pSet->GetTime() > 300.0f && pSet->IsViewCullEnabled()) {
            if (pInfo != nullptr && ((pInfo->flags >> 28 & 1) != 0 || (pInfo->pResource->flags1b >> 2 & 1) != 0)) {
                flags = original | Flag::Culled;
                isCulled = 1;
                pData->flags = flags;
            } else {
                isCulled = 0;
            }
            if (!nn::util::HasAny(flags, Flag::NoOccluderCull) && pSet->IsOccluderCullEnabled()) {
                const f32* pRadius = pSet->GetCullRadius();
                const f32 radius =
                    pRadius != nullptr && *pRadius != 0.0f ? *pRadius : s_pVfxGsysDefaults->defaultCullRadius;
                const f32* pScale = pSet->GetScale();
                const f32 largestXz = pScale[0] > pScale[2] ? pScale[0] : pScale[2];
                const f32 largestYz = pScale[1] > pScale[2] ? pScale[1] : pScale[2];
                const f32 scale = pScale[0] > pScale[1] ? largestXz : largestYz;
                const f32 r = scale * radius;
                f32 centre[3] = {0.0f, 0.0f, 0.0f};
                if (const f32* pCentre = pSet->GetCullCentre()) std::memcpy(centre, pCentre, sizeof(centre));
                for (f32& value : centre) value = value * scale;
                const f32 (*world)[4] = pSet->GetWorldMatrix();
                f32 position[3];
                for (s32 i = 0; i < 3; ++i) {
                    position[i] = nn::util::math::fma(world[2][i], centre[2],
                                           nn::util::math::fma(world[1][i], centre[1], nn::util::math::fma(world[0][i], centre[0], world[3][i])));
                }
                const nn::util::Float4* pView = state.cullView;
                const f32 view[3] = {
                    nn::util::math::fma(pView[2].x, position[2], nn::util::math::fma(pView[1].x, position[1], nn::util::math::fma(pView[0].x, position[0], pView[3].x))),
                    nn::util::math::fma(pView[2].y, position[2], nn::util::math::fma(pView[1].y, position[1], nn::util::math::fma(pView[0].y, position[0], pView[3].y))),
                    nn::util::math::fma(pView[2].z, position[2], nn::util::math::fma(pView[1].z, position[1], nn::util::math::fma(pView[0].z, position[0], pView[3].z))),
                };
                const f32 depth = -view[2];
                bool isMovedTest = false;
                if (state.cullNear - r > depth || state.cullFar < depth - r) {
                    isMovedTest = pOwner != nullptr;
                } else if (pOwner != nullptr) {
                    f32 distances[4];
                    for (s32 i = 0; i < 4; ++i) {
                        const nn::util::Float4& plane = state.cullPlanes[i];
                        distances[i] = nn::util::math::fma(plane.z, view[2], nn::util::math::fma(plane.x, view[0], nn::util::math::fma(plane.y, view[1], -plane.w)));
                    }
                    isMovedTest = !(MaxPropagatingNan(distances) < r);
                }
                if (isMovedTest && pOwner->pInfo != nullptr) {
                    const f32* pPosition = pSet->GetSortAxis();
                    const nn::util::Float3 last = pData->lastCulledPosition;
                    pData->lastCulledPosition = {pPosition[0], pPosition[1], pPosition[2]};
                    const bool isSameXy = last.y == pPosition[1] && last.x == pPosition[0];
                    isCulled |= static_cast<u32>(isSameXy) & static_cast<u32>(last.z == pPosition[2]);
                }
            }
            if ((state.cullFlags & 4) != 0) isCulled = 0;
        } else {
            isCulled = 0;
        }
    }
    isCulled = static_cast<u32>(pSet->GetFadingValue() ^ 1) & isCulled;
    if (pInfo == nullptr) {
        pSet->SetValue368(isCulled & 1);
    } else {
        const u32 isUnlimited = pInfo->unk20 == 0 ? 1 : static_cast<u32>((pInfo->flags & 0x10) == 0);
        pSet->SetValue368(isUnlimited & isCulled);
        const VfxOwnerEffect* pEffect = pInfo->pResource->pEffect;
        if (pSet->GetTime() == 0.0f && pEffect != nullptr && (pEffect->flags >> 8 & 1) != 0) pData->flags = pData->flags | Flag::CopiedEffectBit8;
    }

    // Hidden: by name, by the state's counts, by the game's effect
    flags = pData->flags & ~(Flag::HiddenByName | Flag::HiddenByFilter | Flag::HiddenByEffect | Flag::HiddenByResource);
    pData->flags = flags;
    u32 result = 0;   // bit 0: stop, bit 1: finish, bit 2: hidden
    const VfxOwnerInfo* pNamed = pData->pOwner != nullptr ? pData->pOwner->pInfo : nullptr;
    if (pNamed != nullptr && (state.flags >> VfxGsysState::EventPlaysBit & 1) != 0 && state.nameFilter.nameCount >= 1) {
        const char* pName = pNamed->pResource != nullptr ? pNamed->pResource->pNameSource->pName : "";
        const bool isListed = state.nameFilter.Contains(pName, *pNamed->ppName);
        flags = pData->flags;
        if (isListed) {
            flags |= Flag::HiddenByName;
            result = 4;
            pData->flags = flags;
        }
    }
    if (pInfo == nullptr && !nn::util::HasAny(flags, Flag::NoStopWithoutOwner) && pSet->IsOccluderCullEnabled()) {
        result |= nn::util::HasAny(flags, Flag::FinishWithoutOwner) ? 2 : 1;
    }
    if (nn::util::HasAny(flags, Flag::HideWithFilter) && state.nameFilter.unk04 >= 1) {
        flags |= Flag::HiddenByFilter;
        result |= 4;
        pData->flags = flags;
    }
    if (nn::util::HasAny(flags, Flag::StopWithState)) result |= state.flags >> VfxGsysState::EventPlaysBit & 1;
    if (nn::util::HasAny(flags, Flag::FinishWithState)) result |= state.flags >> 10 & 2;
    if (pSet->GetTime() == 0.0f && nn::util::HasAny(flags, Flag::FaceDirection)) FaceDirection(pSet, *pData);
    if (pInfo != nullptr) {
        const VfxOwnerEffect* pEffect = pInfo->pResource->pEffect;
        if (pEffect == nullptr) {
            flags = pData->flags;
            if ((pInfo->flags >> 25 & 1) != 0 && pSet->IsOccluderCullEnabled()) {
                result |= 4;
                flags |= Flag::HiddenByEffect;
                pData->flags = flags;
            }
        } else {
            u32 effectFlags = pEffect->flags;
            if ((effectFlags & 1) != 0 && !nn::util::HasAny(pData->flags, Flag::KeepFromEffectHide) && (effectFlags >> 12 & 1) == 0) {
                const Flag current = pData->flags;
                if ((1.0f - pEffect->unk1c) * pEffect->unk18 == 0.0f || (effectFlags & 0xe) != 6 ||
                    (pInfo->flags & 0x2000000) != 0) {
                    if ((pSet->GetOccluderCull() & 1) != 0 || (pData->pOwner->flags50 >> 3 & 1) != 0) {
                        result |= 4;
                        pData->flags = current | Flag::HiddenByEffect;
                        effectFlags = pEffect->flags;
                    }
                }
            }
            flags = pData->flags;
            if ((effectFlags >> 5 & 1) != 0 && pSet->IsOccluderCullEnabled()) {
                result |= 4;
                flags |= Flag::HiddenByEffectFlag;
                pData->flags = flags;
            }
            if ((pInfo->pResource->flags1b & 1) != 0) {
                result |= 4;
                flags |= Flag::HiddenByResource;
                pData->flags = flags;
            }
        }
        result |= nn::util::ToUnderlying(flags) >> 11 & 4;   // Culled
        pSet->SetMethodBit(0, (result & 4) == 0);
    }

    // The motion: from the base position along the velocity, the time since the start to the exponent
    if (pData->exponent != 0.0f && pSet->GetFadingValue() == 1) {
        const f32 time = pSet->GetTime();
        f32 start = pData->startTime;
        if (start == 0.0f) {
            start = time;
            pData->startTime = time;
        }
        const f32 k = nn::util::Pow((time + 1.0f) - start, pData->exponent);
        const f32 x = nn::util::math::fma(pData->velocity.x, k, pData->basePosition.x);
        const f32 y = nn::util::math::fma(pData->velocity.y, k, pData->basePosition.y);
        const f32 z = nn::util::math::fma(pData->velocity.z, k, pData->basePosition.z);
        nn::util::MatrixColumnMajor4x3f matrix = pSet->GetMatrix();
        for (s32 i = 0; i < 3; ++i) matrix.c[i].w = 0.0f;
        matrix.c[3] = {x, y, z, 0.0f};
        pSet->SetMatrix(matrix);
    }
    if ((result & 2) != 0) return nn::vfx::EmitterState(1);
    return nn::vfx::EmitterState((result & 1) << 1);
}

// vfx_gsys_eset_cull
bool VfxSystemCallback::CheckEmitterSetDraw(nn::vfx::EmitterSet* pSet, nn::vfx::EmitterSetInfo& info) {
    return CheckVfxEmitterSet(*pSet, info);
}

// vfx_gsys_renderer_pass_switch
void VfxSystemCallback::OnRendererPrepare(nn::vfx::Renderer* pRenderer, nn::vfx::RenderInfo& info) {
    PrepareVfxRenderer(*pRenderer, info);
}

// vfx_gsys_renderer_draw_check
bool VfxSystemCallback::CheckRendererDraw(nn::vfx::Renderer* pRenderer, nn::vfx::RenderInfo& info) {
    return CheckVfxRenderer(*pRenderer, info);
}

// vfx_gsys_renderer_bind
void VfxSystemCallback::OnRendererBind(nn::gfx::CommandBuffer* pCmd, nn::vfx::Renderer* pRenderer,
                                       nn::vfx::RenderInfo& info) {
    BindVfxRenderer(*pRenderer, info, *pCmd);
}

// vfx_gsys_blend_override
void VfxSystemCallback::OnPassBind(nn::gfx::CommandBuffer*, nn::vfx::Renderer* pRenderer, s32, u64 passBit,
                                   nn::vfx::CallbackDrawArgs& args) {
    BindVfxPass(*pRenderer, passBit, args);
}

}  // namespace gsys
