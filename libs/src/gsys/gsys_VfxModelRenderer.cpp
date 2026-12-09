// gsys' model renderer (custom renderer 4): a model of the scene for each particle, placed where the particle is.
// The model is fixed: the broken grass piece. No effect file of the game uses this renderer
#include "gsys/gsys_VfxModelRenderer.h"

#include <cmath>
#include <cstring>
#include <memory>

#include "engine/engine_Calls.h"
#include "engine/engine_Virtual.h"
#include "gsys/gsys_Env.h"
#include "gsys/gsys_VfxCallback.h"
#include "gsys/gsys_VfxParticleValue.h"
#include "nn/util/util_Trigonometric.h"
#include "nn/vfx/vfx_Emission.h"
#include "nn/vfx/vfx_EmitterCalc.h"
#include "nn/vfx/vfx_EmitterInit.h"
#include "nn/vfx/vfx_Renderer.h"
#include "nn/vfx/vfx_Resource.h"
#include "nn/vfx/vfx_System.h"

namespace gsys {
namespace {

constexpr const char* kArchiveName = "Obj_Plant_A";
constexpr const char* kModelName = "Obj_Plant_Grass_A_02_Brk_D_Fxmdl";
constexpr usize kNameCapacity = 0x80;
constexpr f32 kDegreeToRadian = 0.017453292f;

// An effect model's resource entry (res_effect_model_request): +0x14 its model's index in the scene's pool
struct EffectModelResource {
    u8 reserved00[0x14];
    u32 modelIndex;   // +0x14
};

// The set's name with ".eset", in 0x7f characters at most
void MakeSetFileName(char (&out)[kNameCapacity], const char* pSetName) {
    usize length = 0;
    if (pSetName != nullptr) {
        while (length < kNameCapacity - 1 && pSetName[length] != '\0') ++length;
        std::memcpy(out, pSetName, length);
    }
    constexpr char kSuffix[] = ".eset";
    const usize room = kNameCapacity - 1 - length;
    const usize suffix = room < sizeof(kSuffix) - 1 ? room : sizeof(kSuffix) - 1;
    std::memcpy(out + length, kSuffix, suffix);
    out[length + suffix] = '\0';
}

// The renderer (vtable g_84b3c820, 0x1c0 bytes in the engine). Its Draw is empty (f_82be9960); it has no OnCalc
class ModelRenderer final : public nn::vfx::Renderer {
public:
    bool OnStart(nn::vfx::RendererStartInfo& info) override;   // f_82be9970
    bool OnParticleInit(nn::vfx::ParticleAccessor& particle, nn::vfx::ParticleInitInfo& info) override;   // f_82be9b50
    void OnParticleCalc(f32 step, nn::vfx::ParticleAccessor& particle, nn::vfx::ParticleCalcInfo& info) override;   // f_82be9d40
    void OnParticleKill(nn::vfx::ParticleAccessor& particle, nn::vfx::ParticleKillInfo& info) override;   // f_82bea1b0
    bool HasStartEvent() const override { return true; }           // f_82bea360
    bool HasParticleInitEvent() const override { return true; }    // f_82bea370
    bool HasParticleCalcEvent() const override { return true; }    // f_82bea380
    bool HasParticleKillEvent() const override { return true; }    // f_82bea390

private:
    u32 m_ModelIndex = 0;                 // +0x1a0
    RmModelScene* m_pScene = nullptr;     // +0x1a8: the main scene, whose pool has the models
    u64 m_Unk1b0 = 0;                     // +0x1b0 (set 0 by CreateRenderer, not read)
    u64 m_Unk1b8 = 0;
};
static_assert(sizeof(ModelRenderer) == 0x1c0);

// The resource (vtable g_84b3c458): the base's Init and Finalize
class ModelRendererResource final : public nn::vfx::ShaderResourceBase {
public:
    using nn::vfx::RendererResource::Init;
    bool Init(const char* pName, nn::vfx::RendererResourceInitInfo& info) override {   // f_8087fec0
        return InitModules(*reinterpret_cast<const nn::vfx::RendererData*>(pName), info);
    }
    void Finalize(const nn::vfx::RendererFinalizeInfo& info) override { FinalizeModules(info); }   // f_8087fa20
    nn::vfx::AlignedSize GetRendererSize() override { return {sizeof(ModelRenderer), 8}; }   // f_82be9790
    // f_82be97b0: in the emitter's memory, else from the sets' heap
    nn::vfx::Renderer* CreateRenderer(nn::vfx::RendererCreateInfo& info) override {
        void* pMemory = nullptr;
        if (info.pAllocator != nullptr) {
            const nn::vfx::AlignedSize size = GetRendererSize();
            pMemory = info.pAllocator->Allocate(size.size, size.alignment);
        } else {
            pMemory = info.pContext->GetHostSetHeap()->Allocate(sizeof(ModelRenderer), 8);
        }
        if (pMemory == nullptr) return nullptr;
        std::memset(pMemory, 0, sizeof(ModelRenderer));
        ModelRenderer* pRenderer = std::construct_at(static_cast<ModelRenderer*>(pMemory));
        return pRenderer->Init(*this, info) ? pRenderer : nullptr;
    }
};

// The set's actor's link tested as the game's inlined code does: only its holder's lock is left of it
void TouchOwnerLink(const nn::vfx::EmitterSet& set) {
    const auto* pData = static_cast<const VfxSetUserData*>(set.GetUserData());
    if (pData != nullptr && pData->pOwner != nullptr && pData->pOwner->link.IsSet()) pData->pOwner->link.Touch();
}

// The model asked for by the set's file name (the engine first looks it up once more, f_83b508d0, and drops what it
// finds). Fails without a main scene or when the resource has no free entry
bool ModelRenderer::OnStart(nn::vfx::RendererStartInfo& info) {
    if (info.pEmitter == nullptr) return false;
    RmModelScene* pScene = *s_pRmRoot->ppMainScene;
    if (pScene == nullptr) return false;
    char setFileName[kNameCapacity];
    MakeSetFileName(setFileName, info.pEmitterSet->OwnerRef()->pName);
    const auto* pResource = engine::CallCode<const EffectModelResource*>(
        "vfx_model_request", engine::addresses.pEffectModelRequest, s_pVfxGsysDefaults->pEffectModelResources,
        kArchiveName, kModelName, static_cast<const char*>(setFileName), true);
    if (pResource == nullptr) return false;
    m_pScene = pScene;
    m_ModelIndex = pResource->modelIndex;
    return true;
}

// A model of the pool for the particle (none: the particle dies), unturned at the origin until its first calc
bool ModelRenderer::OnParticleInit(nn::vfx::ParticleAccessor& particle, nn::vfx::ParticleInitInfo& info) {
    Renderer::OnParticleInit(particle, info);   // f_80c973b0
    if (info.pEmitter == nullptr) return false;
    TouchOwnerLink(*info.pEmitterSet);
    if (m_pScene == nullptr) return false;
    auto* pModel = engine::CallCode<VfxSceneModel*>("vfx_model_create", engine::addresses.pEffectModelCreate,
                                                    m_pScene->pEffectModels, m_ModelIndex, static_cast<const char*>(nullptr));
    info.userData = reinterpret_cast<u64>(pModel);
    if (pModel == nullptr) return false;
    pModel->flags |= VfxSceneModel::Flag_Written;
    constexpr f32 kIdentity[3][4] = {{1.0f, 0.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 1.0f, 0.0f}};
    std::memcpy(pModel->matrix, kIdentity, sizeof(kIdentity));
    pModel->scale = {1.0f, 1.0f, 1.0f};
    return true;
}

// The model to the particle's place in the world: the particle's local position through the set's matrix, then
// through the emitter's own transform (scale, rotation in degrees as Rz.Ry.Rx, translation). The model stays unturned
// at scale 1. Its matrix goes to the frame's queue, else (queue full) into the model itself
void ModelRenderer::OnParticleCalc(f32, nn::vfx::ParticleAccessor& particle, nn::vfx::ParticleCalcInfo& info) {
    if (info.pEmitter == nullptr || info.pEmitterSet == nullptr || s_pVfxGsys->areLightsOn != 1) return;
    auto* pModel = reinterpret_cast<VfxSceneModel*>(info.userData);
    if (pModel == nullptr) return;
    pModel->flags |= VfxSceneModel::Flag_Moved;
    nn::vfx::Emitter& emitter = *info.pEmitter;
    const auto& local =
        *reinterpret_cast<const nn::util::Float3*>(GetParticleValue(particle, emitter.GetPositionAttribute()));
    const nn::util::Float3& scale = emitter.GetScale();
    const nn::util::Float3 rotate = emitter.CalcRotate();
    const nn::util::Float3 translate = emitter.CalcTranslate();
    nn::util::Float3 sin;
    nn::util::Float3 cos;
    nn::util::VectorSinCosEst(&sin, &cos, {rotate.x * kDegreeToRadian, rotate.y * kDegreeToRadian,
                                           rotate.z * kDegreeToRadian});
    // the emitter's matrix by columns, scaled
    const f32 syCz = sin.y * cos.z;
    const f32 sySz = sin.y * sin.z;
    const nn::util::Float3 axes[3] = {
        {cos.y * cos.z * scale.x, cos.y * sin.z * scale.x, -sin.y * scale.x},
        {std::fma(syCz, sin.x, -cos.x * sin.z) * scale.y, std::fma(sySz, sin.x, cos.x * cos.z) * scale.y,
         cos.y * sin.x * scale.y},
        {std::fma(syCz, cos.x, sin.x * sin.z) * scale.z, std::fma(sySz, cos.x, -sin.x * cos.z) * scale.z,
         cos.y * cos.x * scale.z},
    };
    const auto turn = [&axes](const nn::util::Float4& v) {   // the emitter's axes times a set column
        nn::util::Float3 out;
        out.x = std::fma(axes[2].x, v.z, std::fma(axes[1].x, v.y, axes[0].x * v.x));
        out.y = std::fma(axes[2].y, v.z, std::fma(axes[1].y, v.y, axes[0].y * v.x));
        out.z = std::fma(axes[2].z, v.z, std::fma(axes[1].z, v.y, axes[0].z * v.x));
        return out;
    };
    const nn::util::MatrixColumnMajor4x3f set = info.pEmitterSet->GetMatrix();
    nn::util::Float3 position;
    position.x = std::fma(axes[2].x, set.c[3].z, std::fma(axes[1].x, set.c[3].y, std::fma(axes[0].x, set.c[3].x, translate.x)));
    position.y = std::fma(axes[2].y, set.c[3].z, std::fma(axes[1].y, set.c[3].y, std::fma(axes[0].y, set.c[3].x, translate.y)));
    position.z = std::fma(axes[2].z, set.c[3].z, std::fma(axes[1].z, set.c[3].y, std::fma(axes[0].z, set.c[3].x, translate.z)));
    const nn::util::Float3 column0 = turn(set.c[0]);
    const nn::util::Float3 column1 = turn(set.c[1]);
    const nn::util::Float3 column2 = turn(set.c[2]);
    position.x = std::fma(column2.x, local.z, std::fma(column1.x, local.y, std::fma(column0.x, local.x, position.x)));
    position.y = std::fma(column2.y, local.z, std::fma(column1.y, local.y, std::fma(column0.y, local.x, position.y)));
    position.z = std::fma(column2.z, local.z, std::fma(column1.z, local.y, std::fma(column0.z, local.x, position.z)));

    // (the engine makes the rotation's axes unit length from the unit axes: they stay 1, and so does the scale)
    const f32 matrix[3][4] = {{1.0f, 0.0f, 0.0f, position.x}, {0.0f, 1.0f, 0.0f, position.y}, {0.0f, 0.0f, 1.0f, position.z}};
    const nn::util::Float3 unitScale{1.0f, 1.0f, 1.0f};
    if (s_pVfxGsys->modelMatrices.Push(pModel, matrix, unitScale)) return;
    pModel->flags |= VfxSceneModel::Flag_Written;
    std::memcpy(pModel->matrix, matrix, sizeof(matrix));
    pModel->scale = unitScale;
}

// The model back to the pool
void ModelRenderer::OnParticleKill(nn::vfx::ParticleAccessor&, nn::vfx::ParticleKillInfo& info) {
    TouchOwnerLink(*info.pEmitterSet);
    if (info.userData == 0 || m_pScene == nullptr) return;
    engine::CallCode<void>("vfx_model_release", engine::addresses.pEffectModelRelease, m_pScene->pEffectModels,
                           reinterpret_cast<VfxSceneModel*>(info.userData));
}

}  // namespace

nn::vfx::RendererResource* CreateVfxModelResource(nn::vfx::InitContext* pContext) {
    if (pContext == nullptr || pContext->GetHostHeap() == nullptr) return nullptr;
    void* pMemory = pContext->GetHostHeap()->Allocate(sizeof(ModelRendererResource), alignof(ModelRendererResource));
    return pMemory != nullptr ? std::construct_at(static_cast<ModelRendererResource*>(pMemory)) : nullptr;
}

}  // namespace gsys
