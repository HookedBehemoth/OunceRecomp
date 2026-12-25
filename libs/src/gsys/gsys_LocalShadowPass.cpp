#include <cfloat>
#include "agl/agl_Draw.h"
#include "agl/agl_DrawRecord.h"
#include "agl/agl_OcclusionDepth.h"
#include "nn/util/util_Math.h"
#include <cstring>

#include "gsys/gsys_LocalShadow.h"

namespace gsys {

namespace {

constexpr u32 kDepthShadowPassByte = 8;          // the key's passByte: the depth shadow pass
constexpr PassWord kKeyPassFlags = PassWord::PassGroupUnk4;
constexpr s32 kMapTargetMode = 1;                // BeginLocalShadowMap: set and cleared
constexpr f32 kSphereRadius = 0.3f;              // the block's sphere radius
constexpr f32 kRangeExtendDampEnd = 0.001f;      // the height damp end with kRangeExtend (the start 0)
constexpr u32 kWriteMaskBase = 0xfffffff0u;
constexpr u32 kWriteMaskG = 2u, kWriteMaskB = 4u;
constexpr u16 kTargetKindFullHeight = 3;

/// The pass key of the light's casters (the depth shadow pass in view slot `slot`)
PassCallKey MakeCastersKey(LocalShadowManager& manager, RenderQueue* pQueue, u32 slot,
                           const LocalShadowPassKeyWords& words) {
    PassCallKey call;
    RenderPassKey& key = call.key;
    key.itemMask = 0xffffffffu;
    key.passByte = kDepthShadowPassByte;
    key.viewIndex = slot;
    key.subIndex = slot;
    key.passFlags = kKeyPassFlags;
    key.channelMask = 0xffffffffull;
    key.slotOverride = -1;
    key.passKind = -1;
    for (f32& f : key.blendColor) f = 1.0f;
    key.perShapeDraw.bind(&manager, &LocalShadowManager::DrawBiasPerShape);
    key.pName = "LocalDepthShadow::drawDepth";
    key.scissor[0] = key.scissor[1] = FLT_MAX;
    key.scissor[2] = key.scissor[3] = -FLT_MAX;
    key.viewport.vtable = words.viewportVtable;
    key.viewport.bounds.x0 = key.viewport.bounds.y0 = FLT_MAX;
    key.viewport.bounds.x1 = key.viewport.bounds.y1 = -FLT_MAX;
    key.viewport.bounds.mode = agl::s_ViewportMode;
    key.viewport.bounds.depthNear = 0.0f;
    key.viewport.bounds.depthFar = 1.0f;
    call.pQueue = pQueue;
    call.range = 0xffffffff00000000ull;   // start 0, count -1: the whole queue
    return call;
}

}  // namespace

bool LocalShadowManager::KeepsMap(const LocalShadowLight& light) const {
    return mode == LocalManagerMode::kSkipDepth && light.type == LocalLightType::kSkipDepth &&
           (light.flags & LocalLightFlag::kDepthSkip21) != 0 &&
               !NN_UTIL_HAS_ANY(light.state, LocalLightState::kDepthPending);
}

/// The casters' bias pair: the override settings', the light's own, or the manager's
const nn::util::Float2& LocalShadowManager::GetCasterBias(const LocalShadowLight& light) const {
    if (overridesOn == 1 && (overridesPolygonOffset & 1) != 0 && (light.flags & LocalLightFlag::kTakesOverrides) != 0)
        return overridePolygonOffset;
    return (light.flags & LocalLightFlag::kOwnBias) != 0 ? light.ownBias : defaultBias;
}

void LocalShadowManager::DrawLight(const LocalShadowLightSlot& slot, agl::JobHolder* pHolder,
                                   const LocalShadowEntryInputs& in, LocalShadowTargets* pTargets) {
    LocalShadowLight& light = *slot.pLight;
    if ((light.flags & LocalLightFlag::kDrawDepth) == 0) return;
    light.pDrawMarks[light.drawMarkCount - 1] = 0;

    if (!KeepsMap(light)) {
        const nn::util::Float2& bias = GetCasterBias(light);
        // The light's pass list (clamped to the first) and its slot in it
        const s32 perList = kLocalShadowLightsPerList[lightsPerListIndex];
        const s32 list = slot.lightIndex / perList;
        const u32 listIndex = static_cast<u32>(list) < passListCount ? static_cast<u32>(list) : 0u;
        const LightPassListEntry& entry = pPassList[listIndex];
        const u32 viewSlot = static_cast<u32>(slot.lightIndex - list * perList);
        entry.pView->depthBias[0] = bias.y;
        entry.pView->depthBias[1] = bias.x;

        BeginLocalShadowMap(&light, pHolder, kMapTargetMode);
        const PassCallKey key = MakeCastersKey(*this, entry.pQueue, viewSlot, in.passKey);
        DrawPassByKey(*entry.pView, *pHolder, key);
        PopLocalShadowMapTarget(&light.depthTarget, pHolder);
        light.state = light.state & ~LocalLightState::kDepthPending;
        if (light.pTextureHandle != nullptr) PublishLocalShadowMapHandle(&light);
    }
    light.pDrawMarks[light.drawMarkCount - 1] = 0;

    if (NN_UTIL_HAS_ANY(flags, LocalManagerFlag::kResolve)) {
        const ResolveTargetSize size = BeginLocalShadowResolve(pTargets, pHolder);
        agl::DrawState state;
        if (MakeLocalShadowBlendState(&state, light)) {
            SetLocalShadowBlendState(state, pHolder, light.aoScale);
            const LocalShadowResolveProgram* pProgram = SelectLocalShadowResolveProgram(*this, light);
            BindLocalShadowResolveProgram(pProgram, pHolder);
            BindLocalShadowResolveTextures(pProgram, &light, pHolder);
            LocalShadowBlock* pBlock = AllocLocalShadowBlock();
            if (pBlock != nullptr) FillLocalShadowBlock(pBlock, light, *in.pCamera, size);
            DrawLocalShadowResolve(pProgram, pBlock, pHolder);
        }
        EndLocalShadowResolve(pTargets, pHolder);
    }
    light.flags |= LocalLightFlag::kDrawn;
}

bool MakeLocalShadowBlendState(agl::DrawState* pState, const LocalShadowLight& light) {
    if (light.aoType == 0 && light.shadowAlpha <= 0.0f) return false;
    // The defaults (a constructed state) but no depth write, the depth tested greater or equal, the front culled, and
    // target 0 blending MIN with factors One / One
    agl::DrawState& s = *pState;
    agl::record::Initialize(s);
    s.depthWrite = 0;
    s.colorMask = kWriteMaskBase | (light.shadowAlpha > 0.0f ? kWriteMaskG : 0u) | (light.aoType != 0 ? kWriteMaskB : 0u);
    constexpr u8 kOne = static_cast<u8>(nn::gfx::BlendFunc::One);
    constexpr u8 kMin = static_cast<u8>(nn::gfx::BlendEquation::Min);
    s.blend[0] = {kOne, kOne, kOne, kOne, kMin, kMin};
    s.depthFunc = static_cast<u8>(nn::gfx::CompareFunc::Gequal);
    s.cullMode = static_cast<u8>(nn::gfx::Face::Front);
    return true;
}

const LocalShadowResolveProgram* SelectLocalShadowResolveProgram(const LocalShadowManager& manager,
                                                                 const LocalShadowLight& light) {
    const LocalShadowResolveProgramSet& set = *manager.pResolvePrograms->pSet;
    const auto stride = [&set](u32 option) -> s32 {
        return set.pOptions[option < set.optionCount ? option : 0u].stride;
    };
    const bool jitter = NN_UTIL_HAS_ANY(manager.flags, LocalManagerFlag::kJitter) &&
        light.type != LocalLightType::kNoJitter;
    s32 variation = light.pcfType * stride(0);
    if (light.glass != 0.0f) variation += stride(1);
    if (jitter) variation += stride(2);
    if (light.shadowAlpha > 0.0f) variation += stride(3);
    variation += light.aoType * stride(4);
    if ((light.flags & LocalLightFlag::kPixelDistFadeout) != 0) variation += stride(5);
    if (variation <= 0) return set.pProgram0;
    const u32 index = static_cast<u32>(variation - 1);
    return &set.pVariations[index < set.variationCount ? index : 0u];
}

void FillLocalShadowLightValues(LocalShadowBlock* pBlock, const LocalShadowLight& light) {
    LocalShadowBlock& block = *pBlock;
    block.shadowMatrix = light.shadowMatrix;
    block.spherePosition = light.spherePosition;
    block.sphereRadius = kSphereRadius;
    block.shadowPcfOffset[0] = block.shadowPcfOffset[1] = light.shadowPcfOffset;
    block.aoPcfOffset[0] = block.aoPcfOffset[1] = light.aoPcfOffset;
    if ((light.flags & LocalLightFlag::kRangeExtend) != 0) {
        block.heightDampStart = 0.0f;
        block.heightDampEnd = kRangeExtendDampEnd;
    } else {
        block.heightDampStart = light.heightDampStart;
        block.heightDampEnd = light.heightDampEnd;
    }
    block.shadowAlpha = light.shadowAlpha;
    block.glass = light.glass;
    block.boxMinY = light.box.min.y;
    block.boxMaxY = light.box.max.y;
    block.aoUpperDamp[0] = light.aoUpperDamp[0];
    block.aoUpperDamp[1] = light.aoUpperDamp[1];
    block.fadeOutStart = light.fadeOutStart;
    block.fadeOutEnd = light.fadeOutEnd;
    block.aoScale = light.aoScale;
}

void FillLocalShadowBlock(LocalShadowBlock* pBlock, const LocalShadowLight& light, const LocalShadowMainCamera& camera,
                          const ResolveTargetSize& size) {
    LocalShadowBlock& block = *pBlock;
    const f32 tanHalfFovy = nn::util::math::tan(camera.fovy * 0.5f);
    const f32 tanAspect = tanHalfFovy * camera.aspect;

    // The box in the camera's view: R = view x box (both affine)
    f32 r[4][4] = {};
    for (s32 i = 0; i < 3; i++) {
        for (s32 j = 0; j < 4; j++) {
            f32 sum = 0.0f;
            for (s32 k = 0; k < 3; k++) sum += camera.view.m[i][k] * light.boxMatrix.m[k][j];
            r[i][j] = sum + (j == 3 ? camera.view.m[i][3] : 0.0f);
        }
    }
    r[3][3] = 1.0f;

    // The clip matrix P x R
    for (s32 i = 0; i < 4; i++) {
        for (s32 j = 0; j < 4; j++) {
            f32 sum = 0.0f;
            for (s32 k = 0; k < 4; k++) sum += camera.projection.m[i][k] * r[k][j];
            block.boxClip.m[i][j] = sum;
        }
    }

    // R's inverse (affine: the 3x3 part's adjugate over its determinant, the translation moved back)
    const f32 c00 = r[1][1] * r[2][2] - r[1][2] * r[2][1];
    const f32 c01 = r[1][2] * r[2][0] - r[1][0] * r[2][2];
    const f32 c02 = r[1][0] * r[2][1] - r[1][1] * r[2][0];
    const f32 det = r[0][0] * c00 + r[0][1] * c01 + r[0][2] * c02;
    f32 inv[4][4] = {};
    if (det != 0.0f) {
        const f32 rcp = 1.0f / det;
        inv[0][0] = c00 * rcp;
        inv[0][1] = (r[0][2] * r[2][1] - r[0][1] * r[2][2]) * rcp;
        inv[0][2] = (r[0][1] * r[1][2] - r[0][2] * r[1][1]) * rcp;
        inv[1][0] = c01 * rcp;
        inv[1][1] = (r[0][0] * r[2][2] - r[0][2] * r[2][0]) * rcp;
        inv[1][2] = (r[0][2] * r[1][0] - r[0][0] * r[1][2]) * rcp;
        inv[2][0] = c02 * rcp;
        inv[2][1] = (r[0][1] * r[2][0] - r[0][0] * r[2][1]) * rcp;
        inv[2][2] = (r[0][0] * r[1][1] - r[0][1] * r[1][0]) * rcp;
        for (s32 i = 0; i < 3; i++) inv[i][3] = -(inv[i][0] * r[0][3] + inv[i][1] * r[1][3] + inv[i][2] * r[2][3]);
        inv[3][3] = 1.0f;
    }
    for (s32 i = 0; i < 4; i++)
        for (s32 j = 0; j < 4; j++) block.boxInverse.m[i][j] = inv[i][j];

    // D in view space
    const nn::util::Float3& d = light.direction;
    nn::util::Float3 dView;
    dView.x = camera.view.m[0][0] * d.x + camera.view.m[0][1] * d.y + camera.view.m[0][2] * d.z;
    dView.y = camera.view.m[1][0] * d.x + camera.view.m[1][1] * d.y + camera.view.m[1][2] * d.z;
    dView.z = camera.view.m[2][0] * d.x + camera.view.m[2][1] * d.y + camera.view.m[2][2] * d.z;

    // The target size (at least 1; a full-height target keeps its height)
    const u32 width = size.width > 1 ? size.width : 1u;
    const u32 height = size.kind == kTargetKindFullHeight ? size.height : (size.height > 1 ? size.height : 1u);

    block.cameraWorld = camera.invView;
    block.cameraNear = camera.nearZ;
    block.cameraRange = camera.farZ - camera.nearZ;
    block.tanAspect = tanAspect;
    block.negTan = -tanHalfFovy;
    block.tanAspectZero = tanAspect * 0.0f;
    block.tanNegZero = tanHalfFovy * -0.0f;
    FillLocalShadowLightValues(&block, light);
    block.directionView = dView;
    block.invTargetSize = {1.0f / static_cast<f32>(width), 1.0f / static_cast<f32>(height)};
}

}  // namespace gsys
