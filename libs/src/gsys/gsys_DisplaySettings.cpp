// The display's size and the 3D's scale
#include "gsys/gsys_DisplaySettings.h"
#include "gsys/gsys_SystemTask.h"
#include "nn/util/util_MinMax.h"

#include <algorithm>
#include <iterator>

#include "agl/agl_DisplayFrame.h"
#include "agl/agl_DrawHolder.h"
#include "agl/agl_Layer.h"
#include "agl/agl_WindowBlit.h"
#include "agl/agl_TextureSampling.h"
#include "engine/engine_Calls.h"
#include "engine/engine_System.h"
#include "engine/engine_FunctionObject.h"
#include "sead/sead_Framework.h"

namespace gsys {

__attribute__((weak)) extern const unsigned char s_DisplaySettingsVirtuals[];
// Its listeners' delegates' tables
__attribute__((weak)) extern const unsigned char s_FrameSizeListenerVirtuals[];
__attribute__((weak)) extern const unsigned char s_ModeListenerVirtuals[];

namespace {

/// The window of the graphics device, and the part of its picture that is shown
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
    const agl::lyr::LayerRenderer& layers = *agl::lyr::s_pLayerRenderer;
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
    u16 maxNits = 0;              // +0x236
    u16 limitedValue = 0;        // +0x238
    u16 paperWhite = 0;              // +0x23a
    u16 valueA = 0;              // +0x23c
    u16 valueB = 0;              // +0x23e
    f32 paperWhiteScale = 0.0f;           // +0x240
    u32 unk244 = 0;              // +0x244
};
static_assert(NN_OFFSETOF(DisplayTarget, option) == 0x233);
static_assert(NN_OFFSETOF(DisplayTarget, unk244) == 0x244);

void Notify(DisplayListener& listener, DisplaySettings* pSettings) {
    engine::Invoke(&listener, &pSettings);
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
    if (profile == 1) index = 4 - (mode < 2 ? 0 : static_cast<s32>(nn::util::ToUnderlying(profiles[1].outputs[0].flags & DisplayOutputFlag::Scrgb)));
    const DisplaySize size = kLargest[index];
    // (of 16:9: as wide as the settings' picture is at that height)
    const DisplaySize picture = Unpack(engine::PictureSize());
    if (picture.height == 0) return size;
    const u64 wide = static_cast<u64>(picture.width) * static_cast<u64>(size.height);
    if (wide <= static_cast<u64>(size.width) * static_cast<u64>(picture.height)) return size;
    return {static_cast<s32>(static_cast<u32>(size.height) * static_cast<u32>(picture.width) / static_cast<u32>(picture.height)), size.height};
}

void DisplaySettings::SetMode(s8 newMode) {
    mode = newMode;
    state = (state & ~DisplaySettingsState::NotifyMode) | DisplaySettingsState::ModeChanged;
    Notify(modeListener, this);
    state = state | DisplaySettingsState::ModeNotified;
}

void DisplaySettings::SetFrameSize() {
    const Profile& current = profiles[profile];
    const DisplaySize& wanted = current.outputs[output + 1].size;
    const Scale& modeScale = current.scales[mode];
    const DisplaySize largest = GetLargestFrame();
    DisplaySize size = {nn::util::Min(static_cast<s32>(modeScale.x * static_cast<f32>(wanted.width)), largest.width),
                        nn::util::Min(static_cast<s32>(modeScale.y * static_cast<f32>(wanted.height)), largest.height)};
    const u64 followed = engine::WindowFrameSize();
    if (followed != 0) size = Unpack(followed);
    ApplyFrameSize(size);
    state = state & ~DisplaySettingsState::SizesFrame;
    Notify(frameSizeListener, this);
}

// display_frame_size_set
void DisplaySettings::ApplyFrameSize(const DisplaySize& size) {
    if (frameSize == size) return;
    state = state | DisplaySettingsState::FrameSized;
    frameSize = size;
    frameSizeKind = GetSizeKind(size);
}

// f_810a7af0
void DisplaySettings::UpdateColorFormat() {
    using enum DisplaySettingsState;
    using agl::TextureFormat;
    const bool isFloat = NN_UTIL_HAS_ANY(state, Float | KeepsValues) || (state & (TargetOption | IgnoresTargetOption)) == TargetOption;
    const TextureFormat format =
        isFloat ? (NN_UTIL_HAS_ANY(state, Float16) ? TextureFormat::R16_G16_B16_A16_Float : TextureFormat::R11_G11_B10_Float)
                : (NN_UTIL_HAS_ANY(state, TenBit) ? TextureFormat::R10_G10_B10_A2_Unorm : TextureFormat::R8_G8_B8_A8_Unorm);
    agl::lyr::LayerRenderer& renderer = *agl::lyr::s_pLayerRenderer;
    if (renderer.colorFormat == format) return;
    renderer.colorFormat = format;
    renderer.flags = renderer.flags | agl::lyr::LayerRendererFlag::Bit4;
}

void DisplaySettings::Initialize(DisplayConfig& config, sead::Framework& framework) {
    using enum DisplaySettingsState;
    const auto set = [this](DisplaySettingsState flag, bool on) { state = (state & ~flag) | (on ? flag : None); };

    // DEVIATION(docked-picture-size): the docked picture is the host's, in place of the console's 2560 x 1440
    constexpr s32 kDockedWidth = 2560;
    const DisplaySize picture = Unpack(engine::BootPictureSize());
    DisplaySize& docked = config.displaySizes[0][0];
    if (picture.width != kDockedWidth && docked.width == kDockedWidth) docked = picture;

    set(FrameSized, true);
    set(CropsToLast, config.cropsToLast != 0);
    const auto& frame = *static_cast<agl::DisplayFrame*>(
        framework.Cast(engine::MakeTypeObject(engine::pWindowOwnerType, engine::pWindowOwnerTypeVtable)));
    windowSize = {static_cast<s32>(frame.pWindow->width), static_cast<s32>(frame.pWindow->height)};
    set(WindowHdr, frame.hdrEnabled != 0);
    set(WindowScrgb, frame.hdrScrgb != 0);
    ownValueA = frame.hdrNits;
    ownValueB = frame.hdrPaperWhiteScaled;
    set(TenBit, config.isTenBit != 0);
    set(Float, config.isFloat != 0);
    set(Unread5, config.option28a != 0);
    set(ExactSize, config.isExactSize != 0);
    set(TargetOption2, frame.hdrEnabled != 0);
    ApplyFrameSize(docked);
    baseSize = config.virtualSizes[0];
    for (DisplaySize& size : otherBaseSizes) size = config.virtualSizes[0];

    for (s32 i = 0; i < DisplayConfig::ProfileCount; ++i) {
        const DisplaySize* const ppSizes[] = {config.displaySizes[i], config.outputSizes[0][i], config.outputSizes[1][i],
                                              config.outputSizes[2][i], config.lastSizes[i]};
        for (s32 k = 0; k < static_cast<s32>(std::size(ppSizes)); ++k) {
            for (s32 j = 0; j < DisplayCount; ++j) GetSizes(i, k)[j].Set(ppSizes[k][j]);
        }
        Profile& made = profiles[i];
        for (s32 k = 0; k < static_cast<s32>(std::size(made.scales)); ++k) made.scales[k] = config.scales[i][k];
        DisplayOutputFlag& outputFlags = made.outputs[0].flags;
        outputFlags = (outputFlags & ~(DisplayOutputFlag::OwnGamut | DisplayOutputFlag::Scrgb)) |
                      static_cast<DisplayOutputFlag>(config.values[i].outputFlags) |
                      (NN_UTIL_HAS_ANY(state, WindowScrgb) ? DisplayOutputFlag::Scrgb : DisplayOutputFlag::None);
        made.valueMax = config.values[i].valueMax;
        made.valueScale = config.values[i].valueScale;
    }
    firstOutput = -1;
    output = -1;
    secondOutput = -1;
    UpdateColorFormat();
}

void KindedDisplaySize::Set(const DisplaySize& size) {
    width = size.width;
    height = size.height;
    kind = GetSizeKind(size);
}

// gsys_display_settings_construct
void DisplaySettings::Construct() {
    constexpr DisplaySize kDefault = {1920, 1080};
    constexpr u16 kValueMax = 1400;
    pVirtuals = s_DisplaySettingsVirtuals;
    state = DisplaySettingsState::None;
    flags = DisplaySettingsSelect::None;
    auto* const pFrameSizes = reinterpret_cast<KindedDisplaySize*>(&frameSize);
    for (s32 i = 0; i < DisplaySettings::DisplayCount; ++i) pFrameSizes[i].Set(kDefault);
    for (s32 profileIndex = 0; profileIndex < static_cast<s32>(std::size(profiles)); ++profileIndex) {
        Profile& made = profiles[profileIndex];
        made.outputs[0].flags = DisplayOutputFlag::None;
        for (s32 i = 0; i < static_cast<s32>(std::size(made.outputs)); ++i) {
            for (s32 j = 0; j < DisplaySettings::DisplayCount; ++j) GetSizes(profileIndex, i)[j].Set(kDefault);
        }
        for (Scale& modeScale : made.scales) modeScale = {1.0f, 1.0f};
        made.paperWhiteScale = 1.0f;
        made.valueScale = 1.0f;
        made.valueMax = kValueMax;
    }
    windowSize = {};
    cropSize = {};
    for (u8& byte : reserved510) byte = 0;
    requestedSize = {};
    firstScale = {1.0f, 1.0f};
    scale = {1.0f, 1.0f};
    secondScale = {1.0f, 1.0f};
    maxNits = 0;
    paperWhite = 0;
    valueA = 0;
    valueB = 0;
    ownValueA = 0;
    ownValueB = 0;
    limitedValue = 0;
    firstProfile = 0;
    profile = 0;
    secondProfile = 0;
    firstMode = 0;
    mode = 0;
    secondMode = 0;
    firstOutput = 0;
    output = 0;
    secondOutput = 0;
    frameSizeListener = {s_FrameSizeListenerVirtuals, this, engine::addresses.pVfxNothingB, 0};
    modeListener = {s_ModeListenerVirtuals, this, engine::addresses.pVfxNothingA, 0};
    reserved590 = 0;
    reserved598 = 1.0f;
    reserved59c = 0x15;
    reserved5a0 = 1.0f;
    unk5a4 = 0;
}

void DisplaySettings::UpdateTarget(void* pTarget) {
    constexpr u16 kDefaultValueA = 1400;
    constexpr u16 kDefaultValueB = 400;
    // (the target is the game's framework: as the window's)
    DisplayTarget& target = *static_cast<DisplayTarget*>(
        static_cast<sead::Framework*>(pTarget)->Cast(engine::MakeTypeObject(engine::pWindowOwnerType, engine::pWindowOwnerTypeVtable)));
    const Profile& current = profiles[profile];
    const DisplayOutputFlag outputFlags = current.outputs[0].flags;
    const u32 isOwnGamut = nn::util::ToUnderlying(outputFlags & DisplayOutputFlag::OwnGamut);

    maxNits = target.maxNits;
    paperWhite = target.paperWhite;
    valueA = target.valueA;
    valueB = target.valueB;
    const u8 option2 = static_cast<u8>(nn::util::ToUnderlying(state) >> StateBit_TargetOption2 & 1);
    state = (state & ~DisplaySettingsState::TargetOption) |
            static_cast<DisplaySettingsState>(static_cast<u32>(target.option & 1) << StateBit_TargetOption);
    const s32 scaled = static_cast<s32>(current.valueScale * static_cast<f32>(valueB));
    limitedValue = static_cast<u16>(static_cast<u32>(scaled) > current.valueMax ? current.valueMax : scaled);
    if (target.isOption2Set == 1 && target.option2 != option2) target.option2 = option2;
    target.limitedValue = limitedValue;
    if (target.isOption3Set == 1) target.option3 = static_cast<u8>(nn::util::ToUnderlying(outputFlags) >> 1 & 1);
    target.unk244 = isOwnGamut ^ 1;
    target.paperWhiteScale = current.paperWhiteScale;

    if (NN_UTIL_HAS_ANY(state, DisplaySettingsState::OwnValues)) {
        valueA = ownValueA;
        valueB = ownValueB;
    } else if ((state & (DisplaySettingsState::IgnoresTargetOption | DisplaySettingsState::TargetOption)) != DisplaySettingsState::TargetOption &&
               !NN_UTIL_HAS_ANY(state, DisplaySettingsState::KeepsValues)) {
        valueA = kDefaultValueA;
        valueB = kDefaultValueB;
    }

    DisplayOutput& displayOutput = GetOutput();
    const u32 bits = nn::util::ToUnderlying(state);
    displayOutput.flags = static_cast<u8>((displayOutput.flags & ~7u) | (bits & 1) | (bits >> 2 & 1) << 1 | isOwnGamut << 2);
    displayOutput.unk594 = unk5a4;
    displayOutput.value = valueB;
}

void DisplaySettings::Update(void* pTarget) {
    const bool isRefreshed = engine::DisplayRefreshWanted(this) != 0;   // (a resized window: all is sized again)
    const s8 newProfile = NN_UTIL_HAS_ANY(flags, DisplaySettingsSelect::SecondProfile) ? secondProfile : firstProfile;
    const s8 newOutput = NN_UTIL_HAS_ANY(flags, DisplaySettingsSelect::SecondOutput) ? secondOutput : firstOutput;
    const s8 newMode = NN_UTIL_HAS_ANY(flags, DisplaySettingsSelect::SecondMode) ? secondMode : firstMode;
    const bool isNotifying = NN_UTIL_HAS_ANY(state, DisplaySettingsState::NotifyMode);
    state = state & ~(DisplaySettingsState::ProfileChanged | DisplaySettingsState::OutputChanged | DisplaySettingsState::ModeChanged);
    if (isRefreshed || newMode != mode || isNotifying) SetMode(newMode);
    if (newProfile != profile || newOutput != output || NN_UTIL_HAS_ANY(state, DisplaySettingsState::SizesFrame)) {
        if (newProfile != profile) state = state | DisplaySettingsState::ProfileChanged;
        if (newOutput != output) state = state | DisplaySettingsState::OutputChanged;
        output = newOutput;
        profile = newProfile;
        SetFrameSize();
    }

    const bool isFrameSized = NN_UTIL_HAS_ANY(state, DisplaySettingsState::FrameSized);
    DisplaySize crop = frameSize;
    if (isFrameSized) {
        if (NN_UTIL_HAS_ANY(state, DisplaySettingsState::CropsToLast)) crop = profiles[profile].outputs[4].size;
        state = state & ~DisplaySettingsState::FrameSized;
    }
    scale = NN_UTIL_HAS_ANY(flags, DisplaySettingsSelect::SecondScale) ? secondScale : firstScale;
    const bool isRequested = NN_UTIL_HAS_ANY(state, DisplaySettingsState::RequestedSize);
    if (isRequested) {
        crop = requestedSize;
        firstScale = {static_cast<f32>(crop.width) / static_cast<f32>(frameSize.width),
                      static_cast<f32>(crop.height) / static_cast<f32>(frameSize.height)};
        scale = firstScale;
        DisplayOutput& displayOutput = GetOutput();
        if (NN_UTIL_HAS_ANY(state, DisplaySettingsState::ExactSize)) {
            baseSize = crop;
            displayOutput.size = crop;
        } else if (scale.x < scale.y) {
            displayOutput.size = {baseSize.width, static_cast<s32>(scale.y / scale.x * static_cast<f32>(baseSize.height))};
        } else {
            displayOutput.size = {static_cast<s32>(scale.x / scale.y * static_cast<f32>(baseSize.width)), baseSize.height};
        }
        displayOutput.changes |= DisplayOutput::Change_Size;
        state = state & ~DisplaySettingsState::RequestedSize;
    }
    if (isRequested || isFrameSized) {
        cropSize = crop;
        agl::BlitWindow& window = *agl::s_pGraphicsDevice->pWindow;
        window.x0 = 0;
        window.y0 = 0;
        window.x1 = crop.width;
        window.y1 = crop.height;
        window.cropDirty = 1;
    }
    UpdateTarget(pTarget);
}

}  // namespace gsys
