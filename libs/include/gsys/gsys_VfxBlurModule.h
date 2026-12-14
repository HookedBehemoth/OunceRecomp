#pragma once

// gsys' blur module (the custom draw module 0, vtable g_84b3f900): a trail behind a model's bone, made from the
// model's animation, in place of its renderer's mesh.
#include "engine/engine_Boundary.h"
#include "game/game_ProcLink.h"
#include "nn/util/util_MathTypes.h"
#include "nn/vfx/vfx_DrawModule.h"

namespace gsys {

struct VfxBlurPrimitiveRecord;
struct VfxSetUserData;
struct VfxBlurGameModel;

/// An actor's model owner (its model unit's +0x8), as far as the blur asks it
struct GUEST_CLASS(vt_model_owner) VfxModelOwner {
    GUEST_VIRTUAL(0x100) const VfxBlurGameModel* GetModel() const;
};

/// math_matrix34_slerp (sead's): out's rotation between a's and b's at t, its translation zero
/// (MatrixRowMajor4x3f::SlerpRotation)
GUEST_REPLACE(math_matrix34_slerp) void SlerpMatrixRotation(f32 t, nn::util::MatrixRowMajor4x3f* pOut,
                                                         const nn::util::MatrixRowMajor4x3f* pA,
                                                         const nn::util::MatrixRowMajor4x3f* pB);
/// vfx_blur_animation_name: the name of an animation resource (or of the parent it finds)
GUEST_CALL(vfx_blur_animation_name) const char* const* GetAnimationResourceName(const void* pResource);

/// The set's actor's bone and the animation track that moves it: what the blur draw module and the event link module
/// (custom module 3) keep at their +0x30, with the same code in the engine for both
class VfxActorBone {
public:
    // f_80ba1070, f_80876170 (the resources' CreateModule): a link to nothing, no bone
    VfxActorBone() { m_Link.pVtable = game::s_ProcLinkVtable; }
    // f_82bed230, f_82be9600: the link released. (The engine frees a draw module without it: see Renderer::Finalize)
    ~VfxActorBone() {
        m_SkeletonIndex = 0xffff;
        m_BoneIndex = 0xffff;
        m_AnimationId = 0xffffffff;
        m_Link.pVtable = game::s_ProcLinkBaseVtable;
        m_Link.Release();
    }

    /// Nothing found yet (the modules' OnStart)
    void Restart() {
        m_Frame = 0.0f;
        m_IsDisabled = 0;
        m_TrackIndex = -1;
        m_AnimationSlot = -1;
    }
    /// Without a live link: the set's owner's actor taken over, its model, its animation and the bone
    bool FindActorModel(const VfxSetUserData& userData);
    /// With a live link (false without): the track of the bone's animation and its frame. pBoneMatrix: the bone's
    /// matrix as well, when the model has the bone (*pIsBoneFound)
    bool UpdateTrack(const VfxSetUserData& userData, nn::util::MatrixRowMajor4x3f* pBoneMatrix = nullptr,
                     bool* pIsBoneFound = nullptr);

    game::ProcLink m_Link;             // +0x00: the set's actor
    void* m_pAnimation = nullptr;      // +0x18
    void* m_pModel = nullptr;          // +0x20
    s32 m_TrackIndex = -1;             // +0x28: in the animation's data
    s32 m_AnimationSlot = -1;          // +0x2c: of the model's
    f32 m_Frame = 0.0f;                // +0x30: the slot's frame
    u16 m_SkeletonIndex = 0xffff;      // +0x34
    u16 m_BoneIndex = 0xffff;          // +0x36
    u32 m_AnimationId = 0xffffffff;    // +0x38: the slot's when the track was found
    u8 m_IsDisabled = 0;               // +0x3c: (the blur's)
    u8 m_Reserved3d[3] = {};
};
static_assert(sizeof(VfxActorBone) == 0x40);

class VfxBlurDrawModule final : public nn::vfx::DrawModule {
public:
    // f_82bed190: its values, and nothing found yet
    bool OnStart(nn::vfx::RendererSecondStartInfo&) override {
        m_Bone.Restart();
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
    VfxActorBone m_Bone;               // +0x30
    const f32* m_pWidth = nullptr;            // +0x70
    const f32* m_pDuration = nullptr;         // +0x78
    const f32* m_pStartTimeOffset = nullptr;  // +0x80
    VfxBlurPrimitiveRecord* m_pBuilt = nullptr;   // +0x88: the mesh made this frame
};
static_assert(sizeof(VfxBlurDrawModule) == 0x90);

}  // namespace gsys
