// gsys' event link module (custom module 3): the set follows the bone of its actor (the one its animation names, else
// "Spine_1", else "Root"; VfxActorBone as the blur module finds it), and an emitter that ran and has no particles left
// stops (docs/graphics/vfx-sim.md "Event link")
#include "gsys/gsys_VfxEventLink.h"

#include <cstring>
#include <memory>

#include "gsys/gsys_VfxBlurModule.h"
#include "gsys/gsys_VfxCallback.h"
#include "nn/vfx/vfx_EmitterCalc.h"
#include "nn/vfx/vfx_EmitterInit.h"
#include "nn/vfx/vfx_Renderer.h"
#include "nn/vfx/vfx_Resource.h"
#include "nn/vfx/vfx_System.h"

namespace gsys {
namespace {

// The event link module (vtable g_84b3bf68, 0x70 bytes; the engine's slots +0x318 / +0x340)
class EventLinkModule final : public nn::vfx::Module {
public:
    // f_82be87e0: nothing found yet
    bool OnStart(nn::vfx::ModuleStartInfo&) override {
        m_Bone.Restart();
        return true;
    }
    void OnPostCalc(f32 step, nn::vfx::ModulePostCalcInfo& info) override;

    bool HasStartEvent() const override { return true; }      // f_82be9660
    bool HasPostCalcEvent() const override { return true; }   // f_82be9670

private:
    VfxActorBone m_Bone;   // +0x30
};
static_assert(sizeof(EventLinkModule) == 0x70);

// f_82be8800 (+0x340)
void EventLinkModule::OnPostCalc(f32, nn::vfx::ModulePostCalcInfo& info) {
    nn::vfx::EmitterSet& set = *info.pEmitterSet;
    const auto* pUserData = static_cast<const VfxSetUserData*>(set.GetUserData());
    if (pUserData == nullptr || pUserData->pOwner == nullptr || pUserData->pOwner->pInfo == nullptr) return;
    if (!m_Bone.m_Link.IsAlive() && !m_Bone.FindActorModel(*pUserData)) return;
    nn::util::MatrixRowMajor4x3f bone;
    bool isBoneFound = false;
    if (!m_Bone.UpdateTrack(*pUserData, &bone, &isBoneFound)) return;
    if (isBoneFound) {
        // the bone's rows as the set's columns (vfx_eset_set_matrix)
        nn::util::MatrixColumnMajor4x3f matrix;
        for (s32 i = 0; i < 4; ++i) matrix.c[i] = {bone.m[0][i], bone.m[1][i], bone.m[2][i], 0.0f};
        set.SetMatrix(matrix);
    }
    // an emitter that ran and has no particles left stops (f_812616b0)
    nn::vfx::Emitter& emitter = *info.pEmitter;
    if (emitter.GetTime() != 0.0f && emitter.GetLiveCount() == 0) emitter.Stop();
}

class EventLinkResource final : public nn::vfx::ModuleResource {
public:
    nn::vfx::Module* CreateModule(nn::vfx::ModuleCreateInfo& info) override {
        void* pMemory = nullptr;
        if (info.pAllocator != nullptr) {
            pMemory = info.pAllocator->Allocate(sizeof(EventLinkModule), alignof(EventLinkModule));
        } else if (info.pContext != nullptr && info.pContext->GetHostSetHeap() != nullptr) {
            pMemory = info.pContext->GetHostSetHeap()->Allocate(sizeof(EventLinkModule), 8);
        }
        if (pMemory == nullptr) return nullptr;
        std::memset(pMemory, 0, sizeof(EventLinkModule));
        auto* pModule = std::construct_at(static_cast<EventLinkModule*>(pMemory));
        return pModule->Init(*this, info) ? pModule : nullptr;
    }
    nn::vfx::AlignedSize GetModuleSize() override { return {sizeof(EventLinkModule), alignof(EventLinkModule)}; }
};

}  // namespace

nn::vfx::ModuleResource* CreateVfxEventLinkResource(nn::vfx::InitContext* pContext) {
    if (pContext == nullptr || pContext->GetHostHeap() == nullptr) return nullptr;
    void* pMemory = pContext->GetHostHeap()->Allocate(sizeof(EventLinkResource), alignof(EventLinkResource));
    return pMemory != nullptr ? std::construct_at(static_cast<EventLinkResource*>(pMemory)) : nullptr;
}

}  // namespace gsys
