// gsys' interaction module (custom module 1): each frame a particle pushes the water's surface and the wind's fluid
// with its scale and alpha, and posts its position for the confetti repulsion (docs/graphics/vfx-sim.md "Interaction")
#include "gsys/gsys_VfxInteraction.h"

#include <cstring>
#include <memory>

#include "gsys/gsys_Env.h"
#include "gsys/gsys_Foliage.h"
#include "gsys/gsys_PushQueues.h"
#include "gsys/gsys_VfxCallback.h"
#include "gsys/gsys_Water.h"
#include "nn/util/util_Math.h"
#include "nn/util/util_Matrix.h"
#include "nn/vfx/vfx_Emission.h"
#include "nn/vfx/vfx_EmitterCalc.h"
#include "nn/vfx/vfx_EmitterInit.h"
#include "nn/vfx/vfx_Renderer.h"
#include "nn/vfx/vfx_Resource.h"
#include "nn/vfx/vfx_System.h"

namespace gsys {
namespace {

bool IsSet(const u8* pValue) { return pValue != nullptr && *pValue == 1; }

const u8* RecordOf(const nn::vfx::ParticleAccessor& particle, const nn::vfx::ParticleAttributeRef& attr) {
    const nn::vfx::ParticleAttributeBuffer* pBuffer = particle.pAttributes;
    return pBuffer->pData + pBuffer->stride * static_cast<s64>(particle.index) + attr.offset;
}

// A particle's vector value where the engine keeps it (f_8003d220 then the kind's place)
nn::util::Float3 ReadParticleFloat3(const nn::vfx::ParticleAccessor& particle, const nn::vfx::ParticleAttributeRef& attr) {
    const u8* pCpu = reinterpret_cast<const u8*>(particle.pCpuSlot);
    switch (attr.source) {
        case nn::vfx::ParticleAttributeSource_CpuSlot00: return *reinterpret_cast<const nn::util::Float3*>(pCpu);
        case nn::vfx::ParticleAttributeSource_CpuSlot0c: return *reinterpret_cast<const nn::util::Float3*>(pCpu + 0xc);
        case nn::vfx::ParticleAttributeSource_CpuSlot28: return *reinterpret_cast<const nn::util::Float3*>(pCpu + 0x28);
        default: return *reinterpret_cast<const nn::util::Float3*>(RecordOf(particle, attr));
    }
}

// A particle's scalar value where the engine keeps it (the hook's switch: the life slot, the CPU slot's four, else the
// record)
f32 ReadParticleFloat(const nn::vfx::ParticleAccessor& particle, const nn::vfx::ParticleAttributeRef& attr) {
    const u8* pCpu = reinterpret_cast<const u8*>(particle.pCpuSlot);
    switch (attr.source) {
        case nn::vfx::ParticleAttributeSource_LifeSlot: return *reinterpret_cast<const f32*>(particle.pLifeSlot);
        case nn::vfx::ParticleAttributeSource_CpuSlot18: return *reinterpret_cast<const f32*>(pCpu + 0x18);
        case nn::vfx::ParticleAttributeSource_CpuSlot1c: return *reinterpret_cast<const f32*>(pCpu + 0x1c);
        case nn::vfx::ParticleAttributeSource_CpuSlot20: return *reinterpret_cast<const f32*>(pCpu + 0x20);
        case nn::vfx::ParticleAttributeSource_CpuSlot24: return *reinterpret_cast<const f32*>(pCpu + 0x24);
        default: return *reinterpret_cast<const f32*>(RecordOf(particle, attr));
    }
}

// The set's actor's velocity (its proc +0x388); 0 without an actor
nn::util::Float3 ActorVelocity(const nn::vfx::EmitterSet& set) {
    const auto* pUserData = static_cast<const VfxSetUserData*>(set.GetUserData());
    if (pUserData == nullptr) return {};
    VfxSetUserDataOwner* pOwner = pUserData->pOwner;
    if (pOwner == nullptr || !pOwner->link.IsSet() || !pOwner->link.IsAlive()) return {};
    pOwner->link.Touch();
    nn::os::MutexType* pUseLock = nullptr;
    const u8* pProc = static_cast<const u8*>(pOwner->link.Acquire(&pUseLock));
    if (pProc == nullptr) return {};
    const nn::util::Float3 velocity = *reinterpret_cast<const nn::util::Float3*>(pProc + 0x388);
    if (pUseLock != nullptr) nn::os::UnlockMutex(pUseLock);
    return velocity;
}

// The game scene's render scene ([[the game scene]+0x1e8])
RmScene* CurrentScene() {
    if (s_pFoliageGameScene == nullptr) return nullptr;
    return reinterpret_cast<RmScene*>(s_pFoliageGameScene->pRenderScene);
}

constexpr f32 kWindHeightRange = 4.0f;         // of the focus's (else the centre's) height
constexpr f32 kDefaultConfettiRadius = 0.7f;   // g_83e612a4
constexpr u32 kWindQueue = 1;                  // the fluid's force queue (its +0x2440)

// The interaction module (vtable g_84b3b778, 0xe8 bytes; the engine's slots +0x318 / +0x368)
class InteractionModule final : public nn::vfx::Module {
public:
    // f_82be8540: the first renderer's alpha and scale; false (the emitter ends) without a renderer, its particle alpha
    // or its scale
    bool OnStart(nn::vfx::ModuleStartInfo&) override {
        nn::vfx::Emitter* pEmitter = GetEmitter();
        if (pEmitter == nullptr || pEmitter->GetRendererCount() <= 0) return false;
        m_pRenderer = pEmitter->RenderersRef()[0];
        if (m_pRenderer == nullptr) return false;
        if (m_pRenderer->FindFloatChannel(&m_ParticleAlpha, "ParticleColor0/ParticleAlpha") != nn::vfx::FindResult::Found) {
            return false;
        }
        m_pRenderer->FindFloatChannel(&m_GlobalAlpha, "GlobalColor0/Alpha");
        if (m_pRenderer->FindFloat3(&m_pScaleBase, "ParticleScaleBasic/ParticleScaleBaseValue") != nn::vfx::FindResult::Found) {
            return false;
        }
        m_pRenderer->FindFloat3(&m_pScaleRandomness, "ParticleScaleBasic/ParticleScaleRandomness");
        m_pRenderer->FindFloat3Channel(&m_ScaleAnimation, "ParticleScaleBasic/ParticleScaleAnimationValue");
        FindBool(&m_pEnableWaterSurfaceInteraction, "EnableWaterSurfaceInteraction");
        FindBool(&m_pEnableWindInteraction, "EnableWindInteraction");
        FindFloat(&m_pWaterSurfaceVelocityIntensity, "WaterSurfaceVelocityIntensity");
        FindFloat(&m_pWaterSurfaceVorticity, "WaterSurfaceVorticity");
        FindFloat(&m_pWaterSurfaceActorVelocityIntensity, "WaterSurfaceActorVelocityIntensity");
        FindFloat(&m_pWindVelocityIntensity, "WindVelocityIntensity");
        FindFloat(&m_pWindVorticity, "WindVorticity");
        FindFloat(&m_pWindActorVelocityIntensity, "WindActorVelocityIntensity");
        FindBool(&m_pEnableConfettiRepulsion, "EnableConfettiRepulsion");
        FindFloat(&m_pConfettiRepulsionRadius, "ConfettiRepulsionRadius");
        return true;
    }

    void OnParticleCalc(f32 step, nn::vfx::ParticleAccessor& particle, nn::vfx::ParticleCalcInfo& info) override;

    bool HasStartEvent() const override { return true; }          // f_82be8790
    bool HasParticleCalcEvent() const override { return true; }   // f_82be8780

private:
    static f32 Evaluate(const nn::vfx::FloatChannelRef& channel, const nn::vfx::ChannelParticle& particle) {
        return channel.pAnimation != nullptr ? channel.Evaluate(particle) : 1.0f;
    }

    nn::vfx::Renderer* m_pRenderer = nullptr;                     // +0x30
    nn::vfx::FloatChannelRef m_ParticleAlpha{};                   // +0x38
    nn::vfx::FloatChannelRef m_GlobalAlpha{};                     // +0x48
    const nn::util::Float3* m_pScaleBase = nullptr;               // +0x58
    const nn::util::Float3* m_pScaleRandomness = nullptr;         // +0x60: in percent
    nn::vfx::Float3ChannelRef m_ScaleAnimation{};                 // +0x68
    const u8* m_pEnableWaterSurfaceInteraction = nullptr;         // +0x88
    const u8* m_pEnableWindInteraction = nullptr;                 // +0x90
    const f32* m_pWaterSurfaceVelocityIntensity = nullptr;        // +0x98
    const f32* m_pWaterSurfaceVorticity = nullptr;                // +0xa0
    const f32* m_pWaterSurfaceActorVelocityIntensity = nullptr;   // +0xa8
    const f32* m_pWindVelocityIntensity = nullptr;                // +0xb0
    const f32* m_pWindVorticity = nullptr;                        // +0xb8
    const f32* m_pWindActorVelocityIntensity = nullptr;           // +0xc0 (not read)
    const u8* m_pEnableConfettiRepulsion = nullptr;               // +0xc8
    const f32* m_pConfettiRepulsionRadius = nullptr;              // +0xd0
    nn::util::Float4 m_ConfettiPoint{};                           // +0xd8: the last particle's position and radius
};
static_assert(sizeof(InteractionModule) == 0xe8);

// vfx_water_fluid_push_callback (+0x368)
void InteractionModule::OnParticleCalc(f32, nn::vfx::ParticleAccessor& particle, nn::vfx::ParticleCalcInfo& info) {
    if (s_pVfxGsys == nullptr || s_pVfxGsys->areLightsOn != 1) return;
    const nn::vfx::Emitter& emitter = *info.pEmitter;
    const nn::vfx::EmitterSet& set = *info.pEmitterSet;

    const nn::util::Float3 world = nn::util::VectorTransform(ReadParticleFloat3(particle, emitter.GetPositionAttribute()),
                              emitter.CalcParticleEmitterMatrix(particle));

    // the scale: the base, less up to its randomness in percent, times its animation
    const nn::vfx::ChannelParticle channelParticle{&emitter, particle.index};
    const f32 random = ReadParticleFloat(particle, emitter.GetSlot18Attribute());
    const f32 randomness = m_pScaleRandomness != nullptr ? m_pScaleRandomness->x : 0.0f;
    const f32 animation = m_ScaleAnimation.pAnimation != nullptr ? m_ScaleAnimation.Evaluate(channelParticle).x : 1.0f;
    const f32 scale = (randomness * -0.01f * random + 1.0f) * m_pScaleBase->x * animation;   // g_83e6042c

    const nn::util::Float3 actorVelocity = ActorVelocity(set);
    const f32 alpha = Evaluate(m_GlobalAlpha, channelParticle) * Evaluate(m_ParticleAlpha, channelParticle) *
                      set.GetColor().w * emitter.GetFadeValue() * emitter.GetFadeScale();

    RmScene* pScene = CurrentScene();
    if (IsSet(m_pEnableWaterSurfaceInteraction) && pScene != nullptr && pScene->pWaterSurface != nullptr) {
        const f32 actor = alpha * *m_pWaterSurfaceActorVelocityIntensity;
        reinterpret_cast<WaterPushes*>(pScene->pWaterSurface)
            ->PushSplash(world, {actorVelocity.x * actor, actorVelocity.y * actor, actorVelocity.z * actor}, false,
                         *m_pWaterSurfaceVelocityIntensity, alpha * scale, *m_pWaterSurfaceVorticity * alpha);
    }
    if (IsSet(m_pEnableWindInteraction) && pScene != nullptr && pScene->pFluid != nullptr && pScene->pFluid->enabled == 1) {
        // near the focus's height (else the centre's)
        const f32 height = s_pVfxGsys->focusBits != VfxGsysState::NoFocus ? s_pVfxGsys->focusY : s_pVfxGsys->centre.y;
        if (nn::util::math::fabs(world.y - height) < kWindHeightRange) {
            const f32 velocity = *m_pWindVelocityIntensity;
            auto& queue = *reinterpret_cast<FluidPushQueue*>(reinterpret_cast<u8*>(&pScene->pFluid->forceBlocks[kWindQueue]) -
                                                             NN_OFFSETOF(FluidPushQueue, block));
            queue.Push({
                .next = kWindQueue,
                .x = world.x,
                .y = world.y,
                .z = world.z,
                .unk10 = *m_pWindVorticity,
                .unk14 = 0.0f,
                .unk18 = 0.0f,
                .velocityX = velocity,
                .velocityY = velocity,
                .velocityZ = velocity,
                .unk28 = 1.0f,
                .strength = scale,
                .frames = 1,
                .delay = 0,
                .decay = 1.0f,
                .unk3c = 0.0f,
            });
        }
    }
    if (IsSet(m_pEnableConfettiRepulsion)) {
        m_ConfettiPoint = {world.x, world.y, world.z,
                           m_pConfettiRepulsionRadius != nullptr ? *m_pConfettiRepulsionRadius : kDefaultConfettiRadius};
        s_pVfxGsys->points.Push(&m_ConfettiPoint);
    }
}

class InteractionResource final : public nn::vfx::ModuleResource {
public:
    nn::vfx::Module* CreateModule(nn::vfx::ModuleCreateInfo& info) override {
        void* pMemory = nullptr;
        if (info.pAllocator != nullptr) {
            pMemory = info.pAllocator->Allocate(sizeof(InteractionModule), alignof(InteractionModule));
        } else if (info.pContext != nullptr && info.pContext->GetHostSetHeap() != nullptr) {
            pMemory = info.pContext->GetHostSetHeap()->Allocate(sizeof(InteractionModule), 8);
        }
        if (pMemory == nullptr) return nullptr;
        std::memset(pMemory, 0, sizeof(InteractionModule));
        auto* pModule = std::construct_at(static_cast<InteractionModule*>(pMemory));
        return pModule->Init(*this, info) ? pModule : nullptr;
    }
    nn::vfx::AlignedSize GetModuleSize() override { return {sizeof(InteractionModule), alignof(InteractionModule)}; }
};

}  // namespace

nn::vfx::ModuleResource* CreateVfxInteractionResource(nn::vfx::InitContext* pContext) {
    if (pContext == nullptr || pContext->GetHostHeap() == nullptr) return nullptr;
    void* pMemory = pContext->GetHostHeap()->Allocate(sizeof(InteractionResource), alignof(InteractionResource));
    return pMemory != nullptr ? std::construct_at(static_cast<InteractionResource*>(pMemory)) : nullptr;
}

}  // namespace gsys
