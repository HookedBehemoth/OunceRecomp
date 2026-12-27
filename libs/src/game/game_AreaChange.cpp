#include "game/game_AreaChange.h"

#include <string_view>

#include "engine/engine_Deviation.h"
#include "game/game_GameData.h"
#include "game/game_PrecomputedCulling.h"
#include "gsys/gsys_Env.h"
#include "nn/util/util_Hash.h"
#include "ounce/ounce_Settings.h"

namespace game {

namespace {

constexpr u32 LoadingFadeName = 0x12ea343;   // (MurmurHash3 of the screens' names)
constexpr u32 EventFadeName = 0xf7450aa2;
constexpr s32 Black = 0;
constexpr s32 White = 1;

/// The event of a door, a way out or a hole to another area plays, and its fade is not wanted
bool IsAreaFadeOff() {
    if (setting_bool(SET_AREA_FADE)) return false;
    const gsys::PlayingEvent* pEvent = gsys::s_pEventManager->pPlaying;
    if (pEvent == nullptr) return false;
    const std::string_view name = gsys::GetEventName(*pEvent);
    return name.starts_with("Dm_SY_BancChangeGo") || name.starts_with("Dm_SY_BancChange_EscapeDungeon");
}

}  // namespace

UiScreen* UiScreens::Get(u32 name) const {
    const u32 index = pIndex->Find(name);
    return ppScreens[index < count ? index : 0];
}

void OpenLoadingFadeNode::Start() {
    constexpr u32 FadePatternName = 0x9b2ba99b;    // (Sequence_BancChangeFadePattern)
    constexpr u32 WhiteFadePattern = 0xa5f668f3;
    LoadingFadeScreen* pLoading = s_pUiScreens->GetLoadingFade(LoadingFadeName);
    if (pLoading == nullptr) return;

    // At once where the event's fade already shows the same colour
    bool opensDirect = isDirect.Get();
    const EventFadeScreen* pEventFade = s_pUiScreens->GetEventFade(EventFadeName);
    if (pEventFade != nullptr && pEventFade->IsOpen()) {
        const s32 color = pEventFade->GetColor();
        u32 pattern = 0;
        const bool isWhite = GetGameData().GetEnum(&pattern, FadePatternName) && pattern == WhiteFadePattern;
        opensDirect |= (color == Black && !isWhite) || (color == White && isWhite);
    }
    if (!pLoading->IsClosed()) return;

    bool hidesLogo = isNoLogo.Get();
    // DEVIATION(loading-logo-off)
    if (!setting_bool(SET_LOADING_LOGO)) {
        OUNCE_DEVIATION(loading-logo-off);
        hidesLogo = true;
    }
    pLoading->OpenFade(opensDirect, fadeType.Get(), hidesLogo);
}

void OpenScreenNode::Start() {
    name = nn::util::CalculateMurmur3Hash32(screenName.Get(), 0);
    UiScreen* pScreen = s_pUiScreens->Get(name);
    if (pScreen == nullptr) {
        Finish(Result::Failure);
        return;
    }
    UiScreen::OpenMode mode = UiScreen::OpenMode::Animated;
    // DEVIATION(area-fade-off)
    if (name == EventFadeName && IsAreaFadeOff()) {
        OUNCE_DEVIATION(area-fade-off);
        mode = UiScreen::OpenMode::Direct;
    }
    pScreen->Open(mode);
}

void WaitFramesNode::Calc() {
    counter.Step();
    bool isOver = !(counter.frames < static_cast<f32>(frames.Get()));
    // DEVIATION(area-fade-off): the event waits no longer than until the picture is black
    if (!isOver && IsAreaFadeOff()) {
        const EventFadeScreen* pEventFade = s_pUiScreens->GetEventFade(EventFadeName);
        isOver = pEventFade != nullptr && pEventFade->IsOpen();
    }
    if (isOver) Finish(Result::Success);
}

}  // namespace game
