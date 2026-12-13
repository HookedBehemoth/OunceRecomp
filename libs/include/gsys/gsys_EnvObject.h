#pragma once

#include "engine/engine_Boundary.h"
#include "nn/os/os_Mutex.h"
#include "nn/types.h"
#include "nn/util/util_MathTypes.h"
#include "sead/sead_Buffer.h"
#include "sead/sead_PtrArray.h"
#include "sead/sead_SafeString.h"

// The environment's objects (lights, projectors, ...) and their set. Offsets are the engine's; spans nobody reads are
// reserved.

namespace agl {
struct ViewFrustumCluster;
}  // namespace agl

namespace gsys {

struct EnvObjectSet;

/// A view the objects are updated for
struct EnvObjectView {
    nn::util::MatrixRowMajor4x3f view;          // +0x00
    nn::util::MatrixRowMajor4x3f inverseView;   // +0x30
    nn::util::MatrixRowMajor4x4f projection;    // +0x60
};
static_assert(sizeof(EnvObjectView) == 0xa0);

/// An object's element of the two storage blocks
struct EnvObjectElement {
    u8 data[0x60] = {};
};
struct EnvObjectBounds {
    s32 hasPosition = 0;         // +0x00
    s32 unk04 = -1;
    u8 reserved08[8] = {};
    nn::util::Float4 sphere = {};   // +0x10
    u8 reserved20[0x30] = {};
};
static_assert(sizeof(EnvObjectBounds) == 0x50);

struct EnvObjectBlockData {
    const EnvObjectElement* pElement = nullptr;
    const EnvObjectBounds* pBounds = nullptr;
};

/// The storage block of the objects' elements
struct EnvObjectElementBlock {
    u32 count = 0;
    u32 unk04 = 0;
    s32 capacity = 0;                  // +0x08
    u8 reserved0c[4] = {};
    EnvObjectElement elements[1];      // +0x10: capacity
};
static_assert(NN_OFFSETOF(EnvObjectElementBlock, elements) == 0x10);

/// An environment object (an engine class; its classes' tables not named)
struct GUEST_CLASS() EnvObject {
    /// The object as a class, its name (its virtual function) and the classes' type indices in an object set (the
    /// game's globals). The projector, the light with a local depth shadow and the name are not ported.
    EnvObject* AsDirectionalLight();
    EnvObject* AsAmbientLight();
    EnvObject* AsHemisphereLight();
    EnvObject* AsFog();
    EnvObject* AsProjector();
    EnvObject* AsLocalShadowLight();
    const char* GetName();
    static s16 GetDirectionalLightType();
    static s16 GetAmbientLightType();
    static s16 GetHemisphereLightType();
    static s16 GetFogType();
    static s16 GetProjectorType();
    static s16 GetLocalShadowLightType();

    /// The object's update, its update for a view, its data for the storage blocks (the data's count, 0: none; it may
    /// point the pointers at data of its own) and the cluster lists it belongs to (its virtual functions; not ported)
    void Update();
    void UpdateView(const EnvObjectView& view, s32 index);
    s32 GetBlockData(EnvObjectBlockData& data);
    u32 GetClusterMask();

    /// Puts the object into its set's active ones
    void Enable();
    /// The object as the class of the type object (sead's run-time cast), else null (+0x58)
    GUEST_VIRTUAL(0x58) void* Cast(const void* pType);

    u8 reserved00[0x40] = {};
    EnvObjectSet* pSet = nullptr;                          // +0x40
    u8 reserved48[0x18] = {};
    u8 isEnabled = 0;                                      // +0x60: 1 (bit 0 when it is set)
    u8 reserved61[0x9b] = {};
    u8 flagsFc = 0;                                        // +0xfc: FlagFc_*

    static constexpr u8 FlagFc_Unk5 = 1u << 5;             // cleared at the update
};
static_assert(NN_OFFSETOF(EnvObject, flagsFc) == 0xfc);
static_assert(NN_OFFSETOF(EnvObject, pSet) == 0x40);
static_assert(NN_OFFSETOF(EnvObject, isEnabled) == 0x60);

/// A name to find among a list of names: its index in the list, by the list it is asked of (an engine class)
struct EnvObjectNameRef {
    static constexpr s32 Index_None = -1;        // no name
    static constexpr s32 Index_NotFound = -2;

    /// Who is told that the name was looked up (an engine class; its virtual 0)
    struct Listener {
        void OnResolved(EnvObjectNameRef& ref);
    };

    /// Looks the name up and tells the listener. Nothing without a list.
    void Resolve();

    u8 reserved00[0x18] = {};
    sead::BufferedSafeString name;               // +0x18
    u8 reserved28[0x20] = {};
    s32 index = Index_None;                      // +0x48
    u8 reserved4c[0x14] = {};
    Listener* pListener = nullptr;               // +0x60
    const void* pList = nullptr;                 // +0x68: null: nothing is looked up

private:
    /// The list's names (virtual functions of the engine class; not ported)
    s32 GetNameCount() const;
    const sead::SafeString& GetName(s32 nameIndex) const;

    s32 FindIndex() const;
};
static_assert(sizeof(sead::BufferedSafeString) == 0x10);
static_assert(NN_OFFSETOF(EnvObjectNameRef, name) == 0x18);
static_assert(NN_OFFSETOF(EnvObjectNameRef, index) == 0x48);
static_assert(NN_OFFSETOF(EnvObjectNameRef, pListener) == 0x60);

/// A node of the list of names waiting to be looked up
struct EnvObjectNameNode {
    EnvObjectNameNode* pPrev = nullptr;
    EnvObjectNameNode* pNext = nullptr;          // +0x08
};

/// A set of environment objects, grouped by type (engine layout over the fields read)
struct EnvObjectSet {
    static constexpr s32 MaxViews = 32;
    struct ViewSlot {
        EnvObjectView view;          // given to the objects
        f32 nearZ;                   // +0xa0
        f32 farZ;                    // +0xa4
        u32 unkA8;                   // +0xa8
        u8 reservedAc[0x14];
    };
    static_assert(sizeof(ViewSlot) == 0xc0);
    struct Range {
        u16 first = 0;
        u16 count = 0;
    };
    static constexpr u32 State_ListChanged = 1u << 0;
    static constexpr u32 State_Requested = 1u << 5;        // a request of the frame before
    static constexpr u32 State_OneThread = 1u << 8;        // only the first thread updates
    static constexpr u32 State_KeepCount = 1u << 10;
    static constexpr u8 Request_Frame = 1u << 0;
    static constexpr u16 Names_Waiting = 1u << 0;

    u8 reserved000[0x18] = {};
    u32 typeCount = 0;                                     // +0x018
    u8 reserved01c[4] = {};
    const Range* pRanges = nullptr;                        // +0x020: per type; a type past the count: the first
    s32 objectCount = 0;                                   // +0x028
    u8 reserved02c[4] = {};
    EnvObject** ppObjects = nullptr;                       // +0x030
    u8 reserved038[0x38] = {};
    EnvObjectNameNode names;                               // +0x070: a circular list, this its end
    u8 reserved080[4] = {};
    s32 nameNodeOffset = 0;                                // +0x084: of the node in its EnvObjectNameRef
    nn::os::MutexType nameMutex;                           // +0x088
    u8 reserved0a8[4] = {};
    u16 nameFlags = 0;                                     // +0x0ac: Names_*
    u8 reserved0ae[0x1c2] = {};
    u32 state = 0;                                         // +0x270: State_*
    u8 requests = 0;                                       // +0x274: Request_*
    u8 reserved275[3] = {};
    u32 viewMask = 0;                                      // +0x278: the views in use
    u8 reserved27c[4] = {};
    s32 activeCount = 0;                                   // +0x280
    s32 activeCapacity = 0;                                // +0x284
    EnvObject** ppActive = nullptr;                        // +0x288: the enabled objects
    sead::Buffer<ViewSlot> views{};                        // +0x290
    u8 reserved2a0[0x10] = {};
    f32 lodScale = 0.0f;                                   // +0x2b0: given to the models' cull callbacks
    s32 updateCalls = 0;                                   // +0x2b4: the frame's counters: the update's threads,
    s32 updateClaims = 0;                                  // +0x2b8: the objects taken,
    s32 elementCount = 0;                                  // +0x2bc: the storage blocks' elements,
    s32 updatesDone = 0;                                   // +0x2c0: the objects done
    u8 reserved2c4[4] = {};
    EnvObjectElementBlock* pElements = nullptr;            // +0x2c8: the storage blocks' data; null: none
    EnvObjectBounds* pBounds = nullptr;                    // +0x2d0
    sead::PtrArray<agl::ViewFrustumCluster> clusters{};    // +0x2d8

    const Range& GetRange(s16 type) const {
        return pRanges[static_cast<u32>(static_cast<s32>(type)) < typeCount ? type : 0];
    }
    EnvObject* GetObject(s16 type, u32 index) const {
        const Range& range = GetRange(type);
        return index < range.count ? ppObjects[range.first + index] : nullptr;
    }

    /// One thread's share of the active objects' update: each object's own, its storage block element and cluster entries
    /// and its update for each view in use. Whether the thread was the last one.
    bool UpdateActive();
    /// The frame's start: the active objects listed again when the list changed, the counters, the waiting names.
    void BeginFrame();

private:
    void AddElement(EnvObject& object);
    void ListActiveObjects();
    void ResolveNames();
};
static_assert(NN_OFFSETOF(EnvObjectSet, pRanges) == 0x20);
static_assert(NN_OFFSETOF(EnvObjectSet, ppObjects) == 0x30);
static_assert(NN_OFFSETOF(EnvObjectSet, names) == 0x70);
static_assert(NN_OFFSETOF(EnvObjectSet, nameNodeOffset) == 0x84);
static_assert(NN_OFFSETOF(EnvObjectSet, nameMutex) == 0x88);
static_assert(NN_OFFSETOF(EnvObjectSet, nameFlags) == 0xac);
static_assert(NN_OFFSETOF(EnvObjectSet, state) == 0x270);
static_assert(NN_OFFSETOF(EnvObjectSet, ppActive) == 0x288);
static_assert(NN_OFFSETOF(EnvObjectSet, updateCalls) == 0x2b4);
static_assert(NN_OFFSETOF(EnvObjectSet, pElements) == 0x2c8);

}  // namespace gsys
