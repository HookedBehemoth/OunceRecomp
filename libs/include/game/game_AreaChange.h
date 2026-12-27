#pragma once
// The black picture between two areas: the event of the door that Link takes fades to it (the screen EventFade_00) and waits, then
// opens the loading screen (LoadingFade_00) with its logo, and the sequence loads the area behind it. The steps of the event and of
// the sequence are nodes. With the settings loading_logo and area_fade off the logo is not shown and black comes at once
// (DEVIATION(loading-logo-off), DEVIATION(area-fade-off)).

#include "engine/engine_Boundary.h"
#include "nn/types.h"

namespace game {

/// A screen of the UI: closed, opening, open or closing
struct GUEST_CLASS() UiScreen {
    enum class OpenMode : s32 { Animated = 1, Direct = 3 };

    const void* pVirtuals;

    GUEST_VIRTUAL(0x28) void Open(OpenMode mode);
    /// Open, and neither opening nor closing any more
    GUEST_CALL() bool IsOpen() const;
    GUEST_CALL() bool IsClosed() const;
};

/// The picture that an event fades to
struct EventFadeScreen : UiScreen {
    /// 0 black, 1 white
    GUEST_CALL() s32 GetColor() const;
};

struct LoadingFadeScreen : UiScreen {
    GUEST_CALL() void OpenFade(bool isDirect, u32 fadeType, bool isNoLogo);
};

/// The index of the screens by the hash of their names
struct GUEST_CLASS() UiScreenIndex {
    const void* pVirtuals;

    GUEST_VIRTUAL(0x50) u32 Find(u32 name) const;
};

struct UiScreens {
    u8 reserved00[0x08];
    u32 count;                      // +0x08
    u8 reserved0c[0x10 - 0x0c];
    UiScreen* const* ppScreens;     // +0x10
    u8 reserved18[0x48 - 0x18];
    const UiScreenIndex* pIndex;    // +0x48

    /// The screen of the name's hash; the first for one that is not known, null while it is not loaded
    UiScreen* Get(u32 name) const;
    /// The same, null for a screen of another class
    GUEST_CALL() LoadingFadeScreen* GetLoadingFade(u32 name) const;
    GUEST_CALL() EventFadeScreen* GetEventFade(u32 name) const;
};
static_assert(NN_OFFSETOF(UiScreens, count) == 0x08);
static_assert(NN_OFFSETOF(UiScreens, ppScreens) == 0x10);
static_assert(NN_OFFSETOF(UiScreens, pIndex) == 0x48);
extern const UiScreens* const s_pUiScreens;

/// A value that a node is given: a pointer, with two bits for its kind where the value's alignment leaves them free
template <typename T>
struct NodeInput {
    static constexpr u64 KindBits = alignof(T) >= 4 ? 3 : 0;

    u64 word;

    const T& Get() const { return *reinterpret_cast<const T*>(word & ~KindBits); }
};

/// A node of an event or a sequence that runs for some frames (vtable +0x68 its start, +0x70 each frame)
struct ExecuteNode {
    enum class Result : u32 { Success = 2, Failure = 3 };
    static constexpr u32 ResultShift = 30;

    u8 reserved00[0x18];
    u32 state;                      // +0x18: the result in its two highest bits
    u8 reserved1c[4];

    void Finish(Result result) { state = (state & ((1u << ResultShift) - 1)) | static_cast<u32>(result) << ResultShift; }
};

/// ExecuteOpenLoadingFade: the loading screen before an event asks for another area
struct OpenLoadingFadeNode : ExecuteNode {
    NodeInput<bool> isDirect;       // +0x20
    NodeInput<u32> fadeType;        // +0x28
    NodeInput<bool> isNoLogo;       // +0x30

    GUEST_REPLACE() void Start();
};
static_assert(NN_OFFSETOF(OpenLoadingFadeNode, isDirect) == 0x20);

/// ExecuteOpenScreen
struct OpenScreenNode : ExecuteNode {
    u32 name;                       // +0x20: the hash of screenName
    u8 reserved24[4];
    NodeInput<const char*> screenName;   // +0x28

    GUEST_REPLACE() void Start();
};
static_assert(NN_OFFSETOF(OpenScreenNode, name) == 0x20 && NN_OFFSETOF(OpenScreenNode, screenName) == 0x28);

/// Frames of 1/60 s counted by the engine's frame step
struct NodeFrameCounter {
    f32 frames;
    f32 lastFrames;
    f32 scale;

    GUEST_CALL() void Step();
};

/// ExecuteGenericWaitFramByPlug: an event's wait
struct WaitFramesNode : ExecuteNode {
    NodeFrameCounter counter;       // +0x20
    u8 reserved30[8];
    NodeInput<s32> frames;          // +0x38

    GUEST_REPLACE() void Calc();
};
static_assert(NN_OFFSETOF(WaitFramesNode, counter) == 0x20);
static_assert(NN_OFFSETOF(WaitFramesNode, frames) == 0x38);

}  // namespace game
