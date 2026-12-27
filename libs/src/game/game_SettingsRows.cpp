// OunceRecomp's own settings as rows of the game's Options screen
#include "game/game_SettingsRows.h"

#include <cstdarg>
#include <cstdio>
#include <cstring>

#include "engine/engine_System.h"
#include "host/host_Log.h"
#include "host/host_Mutex.h"
#include "ounce/ounce_RenderScale.h"
#include "ounce/ounce_RendererOptions.h"
#include "ounce/ounce_Settings.h"
#include "ounce/ounce_Upscale.h"
#include "sead/sead_Delegate1.h"

namespace game {

namespace {

constexpr u32 TypeOurs = 18;
constexpr u32 ButtonChoice = 1;
constexpr u32 ButtonSeparator = 3;

// The rows: an enum or bool setting each (libs/include/ounce/ounce_Settings.h), its choices in the setting's order (a bool's: Off,
// On). A row offers the choices its setting allows now (Offer): the Upscaler row the game's network only while the
// chosen render scale is at most 100% (ounce::CanUpscale), so the settings never pair it with a frame larger than the
// output. The row's index is a place in that list; the entry's choice count (+0x10, which the row's step reads each
// time) follows it
constexpr int MaxChoices = 11;
enum { RowFrameRate = 0, RowRenderScale, RowUpscaler };
struct Setting {
    setting_id id;
    const char *title, *caption;
    int count;
    const char* choice[MaxChoices];
};
constexpr Setting settings[] = {
    {SET_FRAME_RATE, "Frame Rate", "Sets the frame rate cap.\nVSync matches the display's refresh rate.", 4, {"30", "60", "120", "VSync"}},
    {SET_RENDER_SCALE, "Render Resolution",
     "Sets the 3D resolution relative to the output.\nAbove the starting value, applies after a restart.",
     11, {"50%", "58%", "67%", "75%", "80%", "83%", "100%", "125%", "150%", "175%", "200%"}},
    {SET_UPSCALER, "Upscaler", "Sets how the 3D is scaled to the output.\nThe game's own works up to 100%.", 3,
     {"Game", "Bilinear", "Catmull-Rom"}},
    {SET_SHADOW_RESOLUTION, "Shadow Resolution",
     "Sets the resolution of the sun's and moon's shadows.\nAbove the starting value, applies after a restart.", 4,
     {"50%", "100%", "200%", "400%"}},
    {SET_LOCAL_SHADOW_RESOLUTION, "Light Shadow Resolution",
     "Sets the resolution of the shadows of lamps and torches.\nAbove the starting value, applies after a restart.", 4,
     {"50%", "100%", "200%", "400%"}},
    {SET_ANISOTROPIC_FILTERING, "Anisotropic Filtering", "Sharpens textures seen at an angle.\nGame keeps the game's filtering.", 5,
     {"Game", "2x", "4x", "8x", "16x"}},
    {SET_TEXTURE_LOD_BIAS, "Texture Sharpness",
     "Shifts the textures' detail level.\nBelow 0 is sharper but may shimmer; 0 is the game's.", 5, {"-1", "-0.5", "0", "+0.5", "+1"}},
    {SET_BLOOM, "Bloom", "Turns the glow around bright lights on or off.", 2, {"Off", "On"}},
    {SET_DEPTH_OF_FIELD, "Depth of Field", "Turns the blur of the distance on or off.", 2, {"Off", "On"}},
    {SET_FIELD_OF_VIEW, "Field of View", "Sets how wide the camera sees.\n100% is the game's.", 7,
     {"80%", "90%", "100%", "110%", "120%", "130%", "140%"}},
    {SET_LOADING_LOGO, "Loading Logo", "Shows the logo while an area loads.\nOff also saves the wait until it has faded.", 2, {"Off", "On"}},
    {SET_AREA_FADE, "Area Fade", "Fades to black before another area loads.\nOff goes black at once and loads sooner.", 2, {"Off", "On"}},
};

constexpr int N = sizeof settings / sizeof *settings;

OptionRow* s_pOurRows;              // (the table's entries while they are ours)
OptionRow* s_pEntryOf[N];           // (each row's table entry)
ChoiceRow* s_pRowOf[N];             // (its row object once set up)
engine::Original<void(ChoiceRow*, const OptionRow*, u32)> s_setUpRow{nullptr};   // (the game's, which SetUpSettingsRow wraps)
u32 s_choiceValues[N][MaxChoices];  // (zeros: the writer, refused at key 0, is all that reads them)
struct {
    int n, value[MaxChoices];
} s_offered[N];

[[noreturn]] __attribute__((format(printf, 1, 2))) void Fatal(const char* pFormat, ...) {
    char line[256];
    va_list args;
    va_start(args, pFormat);
    std::vsnprintf(line, sizeof line, pFormat, args);
    va_end(args);
    engine::Fatal(line);
    __builtin_trap();
}

// the choices row i offers now, into s_offered[i] and its entry's count
void Offer(int i) {
    int n = 0;
    for (int v = 0; v < settings[i].count; v++)
        if (i != RowUpscaler || ounce::CanUpscale(static_cast<ounce::Upscaler>(v), ounce::GetChosenRenderScale())) s_offered[i].value[n++] = v;
    s_offered[i].n = n;
    if (s_pEntryOf[i] != nullptr) s_pEntryOf[i]->choices = u32(n);
}
// the place of the setting's value in the row's list
int Place(int i) {
    const int v = int(setting_int(settings[i].id));
    for (int k = 0; k < s_offered[i].n; k++)
        if (s_offered[i].value[k] == v) return k;
    Fatal("settings: %s's value %d is not one the row offers", settings[i].title, v);
}

// the setting of a row's OptionType, -1 for the game's
int SettingOfType(u64 type) { return type >= TypeOurs && type < TypeOurs + N ? int(type - TypeOurs) : -1; }

// one bound text pane of a layout set to a text of ours (the pane keeps the pointer: the texts are the table's)
void SetText(UiLayout* pLayout, const char* pName, const char* pText) {
    const MessageRef ref{pText, std::strlen(pText)};
    SetBoundText(pLayout, pName, &ref, 1, 0);
}

}  // namespace

engine::PatchResult AddSettingsRows(OptionScreen*, OptionRowsArg*) {
    static constinit host::Mutex s_Mutex;
    const host::ScopedLock lock(s_Mutex);
    OptionTable& table = *s_pUiSingleton->pOptionTable;
    if (table.pRows != s_pOurRows) {
        const OptionRow* pGame = table.pRows;
        const OptionRow *pSeparator = nullptr, *pChoice = nullptr;
        for (int i = 0; i < table.count; i++) {
            if (pGame[i].button == ButtonSeparator && pSeparator == nullptr) pSeparator = &pGame[i];
            if (pGame[i].button == ButtonChoice && pChoice == nullptr) pChoice = &pGame[i];
            if (SettingOfType(pGame[i].type) >= 0) Fatal("settings: the game's option table has OptionType %u", pGame[i].type);
        }
        if (pSeparator == nullptr || pChoice == nullptr) Fatal("settings: the game's option table has no separator or no choice row");
        const int n = table.count + 1 + N;
        // (the game gives the rows back to their heap when its singleton goes; its own go with the heap)
        OptionRow* pRows = new (s_pUiSingleton->pHeap, alignof(OptionRow), std::nothrow) OptionRow[static_cast<usize>(n)];
        if (pRows == nullptr) Fatal("settings: the UI's heap has no room for %d option rows", n);
        std::memcpy(pRows, pGame, table.count * sizeof(OptionRow));
        pRows[table.count] = *pSeparator;
        pRows[table.count].check = 0;
        for (int i = 0; i < N; i++) {
            OptionRow& row = pRows[table.count + 1 + i];
            row = *pChoice;
            row.type = TypeOurs + i, row.key = 0, row.check = 0;
            row.pChoiceValues = s_choiceValues[i];
            s_pEntryOf[i] = &row;
            Offer(i);
        }
        host::Log("settings: %d rows of ours after the game's %d", N + 1, table.count);
        s_pOurRows = pRows;
        __atomic_store_n(&table.pRows, pRows, __ATOMIC_RELEASE);   // (the entries first: the game's own come first in ours)
        __atomic_store_n(&table.count, n, __ATOMIC_RELEASE);
    }
    return engine::PatchResult::Continue;
}

void SetUpSettingsRow(ChoiceRow* pRow, const OptionRow* pEntry, u32 flag,
                      engine::Original<void(ChoiceRow*, const OptionRow*, u32)> original) {
    const int i = SettingOfType(pEntry->type);
    if (i >= 0) Offer(i), pRow->index = Place(i), s_pRowOf[i] = pRow, s_setUpRow = original;
    original(pRow, pEntry, flag);
    if (i >= 0) SetText(pRow->pLayout, s_TitlePaneName, settings[i].title);
}

void SetSettingsRowText(ChoiceRow* pRow, engine::Original<void(ChoiceRow*)> original) {
    const int i = SettingOfType(pRow->type);
    if (i < 0) return original(pRow);
    const Setting& setting = settings[i];
    if (pRow->index < 0 || pRow->index >= s_offered[i].n) Fatal("settings: %s's row shows choice %d", setting.title, pRow->index);
    const int v = s_offered[i].value[pRow->index];
    if (setting_int(setting.id) != v) {
        setting_write_int(setting.id, v);
        ounce::UpdatePictureOptions();
        if (i == RowRenderScale) {   // (the Upscaler row's choices follow the scale: the game's network up to 100%)
            Offer(RowUpscaler);
            if (!ounce::CanUpscale(ounce::GetUpscaler(), ounce::GetChosenRenderScale())) ounce::SetUpscaler(ounce::Upscaler::Bilinear);
            if (s_pRowOf[RowUpscaler] != nullptr)   // (its setup again: its place, arrows and text)
                SetUpSettingsRow(s_pRowOf[RowUpscaler], s_pEntryOf[RowUpscaler], 0, s_setUpRow);
        }
    }
    SetText(pRow->pLayout, s_ChoicePaneName, setting.choice[v]);
}

void SetSettingsCaption(OptionScreen* pScreen, u64 type, engine::Original<void(OptionScreen*, u64)> original) {
    const int i = SettingOfType(type);
    if (i < 0) return original(pScreen, type);
    SetText(pScreen->pLayout, s_CaptionPaneName, settings[i].caption);
}

}  // namespace game
