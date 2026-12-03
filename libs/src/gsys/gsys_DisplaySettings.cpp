// The display's size and the 3D's scale
#include "gsys/gsys_DisplaySettings.h"

#include <algorithm>
#include <iterator>

#include "agl/agl_Layer.h"
#include "agl/agl_TextureSampling.h"
#include "engine/engine_Calls.h"

namespace gsys {

namespace {

template <typename T>
T& GetObject(void* pAddress) {
    return **static_cast<T**>(pAddress);
}

/// The window of the graphics device, and the part of its picture that is shown
struct Window {
    u8 reserved00[0xab] = {};
    u8 isCropChanged = 0;      // +0xab
    s32 cropX = 0;             // +0xac
    s32 cropY = 0;             // +0xb0
    DisplaySize cropSize;      // +0xb4
};
static_assert(NN_OFFSETOF(Window, cropX) == 0xac);
static_assert(NN_OFFSETOF(Window, cropSize) == 0xb4);

struct GraphicsDevice {
    u8 reserved00[0x80] = {};
    Window* pWindow = nullptr;   // +0x80
};
static_assert(NN_OFFSETOF(GraphicsDevice, pWindow) == 0x80);

/// What a display's output is told (fields of agl::lyr::LayerDisplay)
struct DisplayOutput {
    static constexpr u8 Flag_Unk0 = 1u << 0;
    static constexpr u8 Flag_Unk1 = 1u << 1;
    static constexpr u8 Flag_Unk2 = 1u << 2;
    static constexpr u32 Change_Size = 1u << 8;

    u8 reserved000[0x590] = {};
    u8 flags = 0;                // +0x590
    u8 reserved591 = 0;
    u16 value = 0;               // +0x592
    u8 unk594 = 0;               // +0x594
    u8 reserved595[0x780 - 0x595] = {};
    DisplaySize size;            // +0x780
    u8 reserved788[0x7d0 - 0x788] = {};
    u32 changes = 0;             // +0x7d0
};
static_assert(NN_OFFSETOF(DisplayOutput, value) == 0x592);
static_assert(NN_OFFSETOF(DisplayOutput, size) == 0x780);
static_assert(NN_OFFSETOF(DisplayOutput, changes) == 0x7d0);

DisplayOutput& GetOutput() {
    const auto& layers = GetObject<const agl::lyr::LayerRenderer>(engine::GetAddresses().pDisplayRenderer);
    return *reinterpret_cast<DisplayOutput*>(layers.ppDisplays[0]);
}

/// The owner of the window (its fields that the display sets)
struct DisplayTarget {
    u8 reserved000[0xa5] = {};
    u8 isOption2Set = 0;         // +0x0a5: 1
    u8 isOption3Set = 0;         // +0x0a6: 1
    u8 reserved0A7[0x233 - 0xa7] = {};
    u8 option = 0;               // +0x233: bit 0
    u8 option2 = 0;              // +0x234
    u8 option3 = 0;              // +0x235
    u16 unk236 = 0;              // +0x236
    u16 limitedValue = 0;        // +0x238
    u16 unk23a = 0;              // +0x23a
    u16 valueA = 0;              // +0x23c
    u16 valueB = 0;              // +0x23e
    f32 unk240 = 0.0f;           // +0x240
    u32 unk244 = 0;              // +0x244
};
static_assert(NN_OFFSETOF(DisplayTarget, option) == 0x233);
static_assert(NN_OFFSETOF(DisplayTarget, unk244) == 0x244);

void Notify(DisplayListener& listener, DisplaySettings* pSettings) {
    constexpr usize kVirtual_Invoke = 0;
    constexpr usize kVirtual_IsBound = 2;
    const engine::Calls& calls = engine::GetCalls();
    if ((calls.delegate_is_bound(engine::GetVirtual(&listener, kVirtual_IsBound), &listener) & 1) == 0) return;
    calls.delegate_invoke(engine::GetVirtual(&listener, kVirtual_Invoke), &listener, &pSettings);
}

u8 GetSizeKind(const DisplaySize& size) {
    constexpr DisplaySize kSizes[] = {{640, 480}, {720, 480}, {1280, 720}, {1600, 900}, {1920, 1080}, {2560, 1440}, {3840, 2160}};
    return static_cast<u8>(std::find(std::begin(kSizes), std::end(kSizes), size) - std::begin(kSizes));
}

DisplaySize Unpack(u64 size) { return {static_cast<s32>(static_cast<u32>(size)), static_cast<s32>(size >> 32)}; }

}  // namespace

DisplaySize DisplaySettings::GetLargestFrame() const {
    constexpr DisplaySize kLargest[] = {{640, 480}, {720, 480}, {1280, 720}, {1600, 900}, {1920, 1080}, {2560, 1440}, {3840, 2160}};
    s32 index = 6 - mode;
    if (profile == 1) index = 4 - (mode < 2 ? 0 : static_cast<s32>(profiles[1].outputs[0].flags & Output::Flag_Unk1));
    const DisplaySize size = kLargest[index];
    // (of 16:9: as wide as the settings' picture is at that height)
    const DisplaySize picture = Unpack(engine::GetCalls().picture_size());
    if (picture.height == 0) return size;
    const u64 wide = static_cast<u64>(picture.width) * static_cast<u64>(size.height);
    if (wide <= static_cast<u64>(size.width) * static_cast<u64>(picture.height)) return size;
    return {static_cast<s32>(static_cast<u32>(size.height) * static_cast<u32>(picture.width) / static_cast<u32>(picture.height)), size.height};
}

void DisplaySettings::SetMode(s8 newMode) {
    mode = newMode;
    state = (state & ~State_NotifyMode) | State_ModeChanged;
    Notify(modeListener, this);
    state |= State_ModeNotified;
}

void DisplaySettings::SetFrameSize() {
    const Profile& current = profiles[profile];
    const DisplaySize& wanted = current.outputs[output + 1].size;
    const Scale& modeScale = current.scales[mode];
    const DisplaySize largest = GetLargestFrame();
    DisplaySize size = {std::min(static_cast<s32>(modeScale.x * static_cast<f32>(wanted.width)), largest.width),
                        std::min(static_cast<s32>(modeScale.y * static_cast<f32>(wanted.height)), largest.height)};
    const u64 windowSize = engine::GetCalls().window_frame_size();
    if (windowSize != 0) size = Unpack(windowSize);
    if (!(frameSize == size)) {
        state |= State_FrameSized;
        frameSize = size;
        frameSizeKind = GetSizeKind(size);
    }
    state &= ~State_SizesFrame;
    Notify(frameSizeListener, this);
}

void DisplaySettings::UpdateTarget(void* pTarget) {
    constexpr u16 kDefaultValueA = 1400;
    constexpr u16 kDefaultValueB = 400;
    constexpr usize kVirtual_Cast = 0;
    const engine::Addresses& addresses = engine::GetAddresses();
    // (a type object is made at its first use; it is only its table of virtual functions)
    *static_cast<void**>(addresses.pWindowOwnerType) = static_cast<u8*>(addresses.pWindowOwnerTypeVtable) + agl::kVirtualTableHeader;
    DisplayTarget& target = *static_cast<DisplayTarget*>(
        engine::GetCalls().settings_cast(engine::GetVirtual(pTarget, kVirtual_Cast), pTarget, addresses.pWindowOwnerType));
    const Profile& current = profiles[profile];
    const u32 outputFlags = current.outputs[0].flags;
    const u32 isUnk0 = outputFlags & Output::Flag_Unk0;

    unk538 = target.unk236;
    unk53a = target.unk23a;
    valueA = target.valueA;
    valueB = target.valueB;
    const u8 option2 = static_cast<u8>(state >> StateBit_TargetOption2 & 1);
    state = (state & ~(1u << StateBit_TargetOption)) | static_cast<u32>(target.option & 1) << StateBit_TargetOption;
    const s32 scaled = static_cast<s32>(current.valueScale * static_cast<f32>(valueB));
    limitedValue = static_cast<u16>(static_cast<u32>(scaled) > current.valueMax ? current.valueMax : scaled);
    if (target.isOption2Set == 1 && target.option2 != option2) target.option2 = option2;
    target.limitedValue = limitedValue;
    if (target.isOption3Set == 1) target.option3 = static_cast<u8>(outputFlags >> 1 & 1);
    target.unk244 = isUnk0 ^ 1;
    target.unk240 = current.unk1fc;

    if ((state & State_OwnValues) != 0) {
        valueA = ownValueA;
        valueB = ownValueB;
    } else if ((state & (State_Unk22 | 1u << StateBit_TargetOption)) != 1u << StateBit_TargetOption && (state & State_KeepsValues) == 0) {
        valueA = kDefaultValueA;
        valueB = kDefaultValueB;
    }

    DisplayOutput& displayOutput = GetOutput();
    displayOutput.flags = static_cast<u8>((displayOutput.flags & ~7u) | (state & 1) | (state >> 2 & 1) << 1 | isUnk0 << 2);
    displayOutput.unk594 = unk5a4;
    displayOutput.value = valueB;
}

void DisplaySettings::Update(void* pTarget) {
    const bool isRefreshed = engine::GetCalls().display_refresh_wanted(this) != 0;   // (a resized window: all is sized again)
    const s8 newProfile = (flags & Select_SecondProfile) != 0 ? secondProfile : firstProfile;
    const s8 newOutput = (flags & Select_SecondOutput) != 0 ? secondOutput : firstOutput;
    const s8 newMode = (flags & Select_SecondMode) != 0 ? secondMode : firstMode;
    const bool isNotifying = (state & State_NotifyMode) != 0;
    state &= ~(State_ProfileChanged | State_OutputChanged | State_ModeChanged);
    if (isRefreshed || newMode != mode || isNotifying) SetMode(newMode);
    if (newProfile != profile || newOutput != output || (state & State_SizesFrame) != 0) {
        if (newProfile != profile) state |= State_ProfileChanged;
        if (newOutput != output) state |= State_OutputChanged;
        output = newOutput;
        profile = newProfile;
        SetFrameSize();
    }

    const bool isFrameSized = (state & State_FrameSized) != 0;
    DisplaySize crop = frameSize;
    if (isFrameSized) {
        if ((state & State_CropsToLast) != 0) crop = profiles[profile].outputs[4].size;
        state &= ~State_FrameSized;
    }
    scale = (flags & Select_SecondScale) != 0 ? secondScale : firstScale;
    const bool isRequested = (state & State_RequestedSize) != 0;
    if (isRequested) {
        crop = requestedSize;
        firstScale = {static_cast<f32>(crop.width) / static_cast<f32>(frameSize.width),
                      static_cast<f32>(crop.height) / static_cast<f32>(frameSize.height)};
        scale = firstScale;
        DisplayOutput& displayOutput = GetOutput();
        if ((state & State_ExactSize) != 0) {
            baseSize = crop;
            displayOutput.size = crop;
        } else if (scale.x < scale.y) {
            displayOutput.size = {baseSize.width, static_cast<s32>(scale.y / scale.x * static_cast<f32>(baseSize.height))};
        } else {
            displayOutput.size = {static_cast<s32>(scale.x / scale.y * static_cast<f32>(baseSize.width)), baseSize.height};
        }
        displayOutput.changes |= DisplayOutput::Change_Size;
        state &= ~State_RequestedSize;
    }
    if (isRequested || isFrameSized) {
        cropSize = crop;
        Window& window = *GetObject<const GraphicsDevice>(engine::GetAddresses().pGraphicsDevice).pWindow;
        window.cropX = 0;
        window.cropY = 0;
        window.cropSize = crop;
        window.isCropChanged = 1;
    }
    UpdateTarget(pTarget);
}

}  // namespace gsys
