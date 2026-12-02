#pragma once

#include "nn/os/os_Mutex.h"
#include "nn/types.h"
#include "sead/sead_SafeString.h"

// The environment's objects (lights, projectors, ...) and their set. Offsets are the engine's; spans nobody reads are
// reserved.

namespace gsys {

struct EnvObjectSet;

/// An environment object (an engine class)
struct EnvObject {
    /// The object as a directional light, a projector or a light with a local depth shadow (its virtual cast), its name
    /// (its virtual function) and the classes' type indices in an object set (engine globals). None is ported.
    EnvObject* AsDirectionalLight();
    EnvObject* AsProjector();
    EnvObject* AsLocalShadowLight();
    const char* GetName();
    static s16 GetDirectionalLightType();
    static s16 GetProjectorType();
    static s16 GetLocalShadowLightType();

    /// Puts the object into its set's active ones
    void Enable();

    u8 reserved00[0x40] = {};
    EnvObjectSet* pSet = nullptr;                          // +0x40
    u8 reserved48[0x18] = {};
    u8 isEnabled = 0;                                      // +0x60: 1 (bit 0 when it is set)
};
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
    struct Range {
        u16 first = 0;
        u16 count = 0;
    };
    static constexpr u32 State_ListChanged = 1u << 0;
    static constexpr u32 State_Requested = 1u << 5;        // a request of the frame before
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
    u8 reserved275[0xb] = {};
    s32 activeCount = 0;                                   // +0x280
    s32 activeCapacity = 0;                                // +0x284
    EnvObject** ppActive = nullptr;                        // +0x288: the enabled objects
    u8 reserved290[0x24] = {};
    s32 unk2b4 = 0;                                        // +0x2b4: the frame's counters
    s32 unk2b8 = 0;                                        // +0x2b8
    s32 unk2bc = 0;                                        // +0x2bc
    s32 unk2c0 = 0;                                        // +0x2c0
    u8 reserved2c4[4] = {};
    u32* pBlockCount = nullptr;                            // +0x2c8: a storage block's data (its count first); null: none
    u8* pBlockData = nullptr;                              // +0x2d0: another's

    const Range& GetRange(s16 type) const {
        return pRanges[static_cast<u32>(static_cast<s32>(type)) < typeCount ? type : 0];
    }
    EnvObject* GetObject(s16 type, u32 index) const {
        const Range& range = GetRange(type);
        return index < range.count ? ppObjects[range.first + index] : nullptr;
    }

    /// The frame's start: the active objects listed again when the list changed, the counters, the waiting names.
    void BeginFrame();

private:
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
static_assert(NN_OFFSETOF(EnvObjectSet, unk2b4) == 0x2b4);
static_assert(NN_OFFSETOF(EnvObjectSet, pBlockCount) == 0x2c8);

}  // namespace gsys
