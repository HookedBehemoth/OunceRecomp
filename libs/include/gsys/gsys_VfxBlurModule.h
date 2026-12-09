#pragma once

// gsys' blur module (the custom draw module 0, vtable g_84b3f900): a trail behind a model's bone, made from the
// model's animation, in place of its renderer's mesh.
#include "nn/vfx/vfx_DrawModule.h"

namespace gsys {

class VfxBlurDrawModule final : public nn::vfx::DrawModule {
public:
    // f_82bed190: its values, and nothing found yet
    bool OnStart(nn::vfx::RendererSecondStartInfo&) override {
        m_Frame = 0.0f;
        m_IsDisabled = 0;
        m_AnimationIndex = -1;
        m_TrackIndex = -1;
        FindFloat(&m_pWidth, "BlurWidth");
        FindFloat(&m_pDuration, "BlurDuration");
        FindFloat(&m_pStartTimeOffset, "BlurStartTimeOffset");
        return true;
    }
    bool HasStartEvent() const override { return true; }               // f_82bed2e0
    bool HasCalcEvent() const override { return true; }                // f_82bed2f0
    bool HasPrimitiveOverrideEvent() const override { return true; }   // f_82bed300

private:
    // +0x30: the game's handle on the set's actor's model (vtable g_84c9db48)
    const void* m_pHandleVtable = nullptr;
    void* m_pHandleTarget = nullptr;   // +0x38
    u32 m_HandleId = 0xffffffff;       // +0x40
    u32 m_Unk44 = 1;
    void* m_pAnimation = nullptr;      // +0x48
    void* m_pModel = nullptr;          // +0x50
    s32 m_AnimationIndex = -1;         // +0x58
    s32 m_TrackIndex = -1;             // +0x5c
    f32 m_Frame = 0.0f;                // +0x60
    u16 m_BoneA = 0xffff;              // +0x64
    u16 m_BoneB = 0xffff;
    u32 m_Unk68 = 0xffffffff;
    u8 m_IsDisabled = 0;               // +0x6c
    u8 m_Reserved6d[3] = {};
    const f32* m_pWidth = nullptr;            // +0x70
    const f32* m_pDuration = nullptr;         // +0x78
    const f32* m_pStartTimeOffset = nullptr;  // +0x80
    void* m_pPrimitive = nullptr;             // +0x88: the mesh made this frame
};
static_assert(sizeof(VfxBlurDrawModule) == 0x90);

}  // namespace gsys
