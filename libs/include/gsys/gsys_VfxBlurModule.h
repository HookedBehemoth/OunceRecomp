#pragma once

// gsys' blur module (the custom draw module 0, vtable g_84b3f900): a trail behind a model's bone, made from the
// model's animation, in place of its renderer's mesh.
#include "game/game_ProcLink.h"
#include "nn/vfx/vfx_DrawModule.h"

namespace gsys {

struct VfxBlurPrimitiveRecord;
struct VfxSetUserData;

class VfxBlurDrawModule final : public nn::vfx::DrawModule {
public:
    // f_80ba1070 (the resource's CreateModule): a link to nothing, no bone
    VfxBlurDrawModule() { m_Link.pVtable = game::s_ProcLinkVtable; }
    // f_82bed230: the link released. (The engine frees a draw module without it: see Renderer::Finalize)
    ~VfxBlurDrawModule() {
        m_SkeletonIndex = 0xffff;
        m_BoneIndex = 0xffff;
        m_AnimationId = 0xffffffff;
        m_Link.pVtable = game::s_ProcLinkBaseVtable;
        m_Link.Release();
    }

    // f_82bed190: its values, and nothing found yet
    bool OnStart(nn::vfx::RendererSecondStartInfo&) override {
        m_Frame = 0.0f;
        m_IsDisabled = 0;
        m_TrackIndex = -1;
        m_AnimationSlot = -1;
        FindFloat(&m_pWidth, "BlurWidth");
        FindFloat(&m_pDuration, "BlurDuration");
        FindFloat(&m_pStartTimeOffset, "BlurStartTimeOffset");
        return true;
    }
    /// f_80f95b30: the set's actor's model, its bone and the animation track that moves it
    void OnCalc(f32 step, nn::vfx::RendererCalcInfo& info) override;
    /// f_8122ce20: the trail of this frame (made once a frame, in the pool of gsys' state)
    nn::vfx::Primitive* FindPrimitive(nn::vfx::RenderInfo& info) override;
    bool HasStartEvent() const override { return true; }               // f_82bed2e0
    bool HasCalcEvent() const override { return true; }                // f_82bed2f0
    bool HasPrimitiveOverrideEvent() const override { return true; }   // f_82bed300

private:
    /// OnCalc without a live link: the set's owner's actor taken over, its model, its animation and the bone
    bool FindActorModel(const VfxSetUserData& userData);
    /// OnCalc with a live link: the track of the bone's animation, and its frame
    void UpdateTrack(const VfxSetUserData& userData);

    game::ProcLink m_Link;             // +0x30: the set's actor
    void* m_pAnimation = nullptr;      // +0x48
    void* m_pModel = nullptr;          // +0x50
    s32 m_TrackIndex = -1;             // +0x58: in the animation's data
    s32 m_AnimationSlot = -1;          // +0x5c: of the model's
    f32 m_Frame = 0.0f;                // +0x60: the slot's frame
    u16 m_SkeletonIndex = 0xffff;      // +0x64
    u16 m_BoneIndex = 0xffff;          // +0x66
    u32 m_AnimationId = 0xffffffff;    // +0x68: the slot's when the track was found
    u8 m_IsDisabled = 0;               // +0x6c
    u8 m_Reserved6d[3] = {};
    const f32* m_pWidth = nullptr;            // +0x70
    const f32* m_pDuration = nullptr;         // +0x78
    const f32* m_pStartTimeOffset = nullptr;  // +0x80
    VfxBlurPrimitiveRecord* m_pBuilt = nullptr;   // +0x88: the mesh made this frame
};
static_assert(sizeof(VfxBlurDrawModule) == 0x90);

}  // namespace gsys
