#pragma once

#include "agl/agl_Parameter.h"
#include "engine/engine_Boundary.h"
#include "nn/os/os_Mutex.h"
#include "nn/types.h"
#include "nn/util/util_MathTypes.h"

namespace game {

struct ActorTransformBlock;

/// An actor model's parameter object (its class not known): the fade's mode and target, each inherited from the
/// `$parent` unless its own byte is set
struct ActorModelParam : agl::utl::ParameterObjHeader {
    enum class FadeMode : s32 { Visibility = 0, Delegated = 1, Target = 2 };

    u8 reserved28[0x88 - 0x28];
    f32 fadeTarget;           // +0x88
    FadeMode fadeMode;        // +0x8c
    u8 reserved90[8];
    u8 ownFadeMode;           // +0x98
    u8 ownFadeTarget;         // +0x99
};
static_assert(NN_OFFSETOF(ActorModelParam, fadeTarget) == 0x88);
static_assert(NN_OFFSETOF(ActorModelParam, fadeMode) == 0x8c);
static_assert(NN_OFFSETOF(ActorModelParam, ownFadeMode) == 0x98);
static_assert(NN_OFFSETOF(ActorModelParam, ownFadeTarget) == 0x99);

/// The counted resource of the parameter object (the engine's: as GameBancParamResource)
struct ActorModelParamResource {
    u8 reserved000[0x150];
    const ActorModelParam* pParam;   // +0x150
    u8 reserved158[0x164 - 0x158];
    u32 refCount;                    // +0x164
};
static_assert(NN_OFFSETOF(ActorModelParamResource, pParam) == 0x150);
static_assert(NN_OFFSETOF(ActorModelParamResource, refCount) == 0x164);

/// The model whose alpha the fade sets
struct ActorFadeModel {
    static constexpr u32 Flag_AlphaChanged = 1u << 8;

    u8 reserved000[0x7c];
    f32 alpha;                       // +0x7c
    u8 reserved080[0x120 - 0x80];
    u32 flags;                       // +0x120
};
static_assert(NN_OFFSETOF(ActorFadeModel, alpha) == 0x7c);
static_assert(NN_OFFSETOF(ActorFadeModel, flags) == 0x120);

struct ActorFadeModelHolder {
    u8 reserved000[0x260];
    ActorFadeModel* pModel;          // +0x260
};
static_assert(NN_OFFSETOF(ActorFadeModelHolder, pModel) == 0x260);

/// The actor of the fade
struct ActorFadeOwner {
    static constexpr s32 State_Active = 4;

    u8 reserved000[0x2c];
    s32 state;                                // +0x2c
    u8 reserved030[0x270 - 0x30];
    ActorFadeModelHolder* pModelHolder;       // +0x270
    u8 reserved278[0x31c - 0x278];
    nn::util::Float3 position;                // +0x31c
    nn::util::Float3 rotation[3];             // +0x328: the rows
    nn::util::Float3 scale;                   // +0x34c
};
static_assert(NN_OFFSETOF(ActorFadeOwner, state) == 0x2c);
static_assert(NN_OFFSETOF(ActorFadeOwner, pModelHolder) == 0x270);
static_assert(NN_OFFSETOF(ActorFadeOwner, position) == 0x31c);
static_assert(NN_OFFSETOF(ActorFadeOwner, rotation) == 0x328);
static_assert(NN_OFFSETOF(ActorFadeOwner, scale) == 0x34c);

/// An actor model's fade and its transform blocks (f_800cc4b0's object; its class not known)
struct ActorModelFade {
    static constexpr u8 Flag_Fades = 1u << 0;
    static constexpr u8 Counter_Off = 0xff;   // the frame counter that never counts

    u8 reserved00[0x10];
    ActorModelParamResource* pParamResource;  // +0x10
    ActorFadeOwner* pOwner;                   // +0x18
    s32 blockCount;                           // +0x20
    u8 pad24[4];
    ActorTransformBlock** ppBlocks;           // +0x28
    u8 reserved30[0x10];
    f32 fade;                                 // +0x40
    f32 targetScale;                          // +0x44: the target mode's scale of the target (cleared each frame)
    u8 flags;                                 // +0x48
    u8 frameCounter;                          // +0x49
};
static_assert(NN_OFFSETOF(ActorModelFade, pParamResource) == 0x10);
static_assert(NN_OFFSETOF(ActorModelFade, blockCount) == 0x20);
static_assert(NN_OFFSETOF(ActorModelFade, ppBlocks) == 0x28);
static_assert(NN_OFFSETOF(ActorModelFade, fade) == 0x40);
static_assert(NN_OFFSETOF(ActorModelFade, frameCounter) == 0x49);

/// A shape of the parameter object's list (the getters are the game's)
struct ActorModelShape;
struct ActorModelShapeList {
    u8 reserved00[0x10];
    ActorModelShape* const* ppShapes;         // +0x10
    const ActorModelShapeList* pParent;       // +0x18: its shapes come first
};
static_assert(NN_OFFSETOF(ActorModelShapeList, pParent) == 0x18);

/// The scene's list of the blocks given a copy this frame (the scene's +0xaf8)
struct BlockCopyList {
    struct Node {
        Node* pNext;
        Node* pPrev;
    };
    static constexpr s32 Capacity = 0x100;

    u8 reserved00[8];
    nn::os::MutexType mutex;                  // +0x08
    u8 reserved28[0x18];
    Node* pHead;                              // +0x40
    u8 reserved48[8];
    s32 count;                                // +0x50
    s32 nodeOffset;                           // +0x54: of a block's node in the block
    u8 reserved58[0x122 - 0x58];
    u8 copy;                                  // +0x122: the frame's copy
};
static_assert(NN_OFFSETOF(BlockCopyList, mutex) == 0x08);
static_assert(NN_OFFSETOF(BlockCopyList, pHead) == 0x40);
static_assert(NN_OFFSETOF(BlockCopyList, nodeOffset) == 0x54);
static_assert(NN_OFFSETOF(BlockCopyList, copy) == 0x122);

struct ActorFadeScene {
    u8 reserved000[0xaf8];
    BlockCopyList* pBlockCopies;              // +0xaf8
};
static_assert(NN_OFFSETOF(ActorFadeScene, pBlockCopies) == 0xaf8);

struct ActorFadeWorld {
    u8 reserved000[0x1e8];
    ActorFadeScene* pScene;                   // +0x1e8
};
static_assert(NN_OFFSETOF(ActorFadeWorld, pScene) == 0x1e8);

/// The game state whose flags keep the blocks written while nothing is shown
struct ActorFadeGameState {
    static constexpr u16 Flag_ForceA = 1u << 4;
    static constexpr u16 Flag_ForceB = 1u << 5;
    static constexpr u16 Flag_ForceC = 1u << 7;

    u8 reserved000[0x250];
    u16 flags;                                // +0x250
};
static_assert(NN_OFFSETOF(ActorFadeGameState, flags) == 0x250);

struct ActorFadeStageHolder {
    u8 reserved00[0x68];
    const void* pStage;                       // +0x68: null: none loaded
};
static_assert(NN_OFFSETOF(ActorFadeStageHolder, pStage) == 0x68);

__attribute__((weak)) extern const ActorFadeGameState* const s_pActorFadeGameState;
__attribute__((weak)) extern const ActorFadeStageHolder* const s_pActorFadeStageHolder;
__attribute__((weak)) extern const ActorFadeWorld* const s_pActorFadeWorld;

/// The fade's step of the frame: the target mode moves the fade toward the parameter's target, the visibility mode
/// toward the blocks' coverage (and writes the blocks' transforms every eighth frame while it fades), the delegated
/// mode is actor_model_fade_update_delegated's; then the model's alpha (actor_model_fade_update)
GUEST_REPLACE(actor_model_fade_update) void UpdateActorModelFade(ActorModelFade& fade, const f32& frameRate);

// The game's functions it calls
GUEST_CALL(actor_model_fade_update_delegated) void UpdateActorModelFadeDelegated(ActorModelFade& fade);
GUEST_CALL(actor_model_param_fade_frames) const f32* GetActorModelFadeFrames(const ActorModelParam* pParam);
GUEST_CALL(actor_model_param_shapes) const ActorModelShapeList* GetActorModelShapes(const ActorModelParam* pParam);
GUEST_CALL(actor_model_shapes_count) s32 GetActorModelShapeCount(const ActorModelShapeList* pList);
GUEST_CALL(actor_model_shape_kind) const s32* GetActorModelShapeKind(const ActorModelShape* pShape);
GUEST_CALL(actor_model_shape_position) const nn::util::Float3* GetActorModelShapePosition(const ActorModelShape* pShape);
GUEST_CALL(actor_model_shape_scale) const nn::util::Float3* GetActorModelShapeScale(const ActorModelShape* pShape);
GUEST_CALL(actor_model_shape_rotation) const nn::util::Float3* GetActorModelShapeRotation(const ActorModelShape* pShape);
GUEST_CALL(actor_model_shape_height) const f32* GetActorModelShapeHeight(const ActorModelShape* pShape);
GUEST_CALL(actor_model_shape_radius) const f32* GetActorModelShapeRadius(const ActorModelShape* pShape);

}  // namespace game
