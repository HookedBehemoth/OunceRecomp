#pragma once

#include "engine/engine_Boundary.h"
#include "nn/types.h"
#include "nn/util/util_EnumFlags.h"

namespace ui2d {
struct Pane;
struct TextBox;
}  // namespace ui2d

namespace game {

/// TextAnimator::flags
enum class TextAnimatorFlag : u8 {
    None = 0,
    CountsPage = 1u << 0,   // pageTime runs down
    HasPause = 1u << 1,     // the text has a pause of its own
    Pauses = 1u << 2,
    IsDone = 1u << 3,
    UntilNextStep = 1u << 4,   // cleared by it
};
NN_UTIL_ENUM_FLAGS(TextAnimatorFlag)

enum class TextAnimatorMode : u8 {
    Paced = 0,
    NoPauses = 1,   // each letter whole, up to a pause
    Skip = 2,       // the whole page
};

/// How the letters of a message appear one after another: their clock runs over the letters' widths
struct GUEST_CLASS(vt_text_animator) TextAnimator {
    /// A step of the frame's time. The player's text speed goes into the letters' clock and the pauses, not the page's time
    GUEST_REPLACE() void Step(f32 time);

    GUEST_VIRTUAL(0x48) void Finish();

    const void* pVtable;
    u8 reserved08[0x20];
    const ui2d::Pane* pPane;   // +0x28: with the text box
    const char* pText;         // +0x30: UTF-8 with the messages' tags
    u8 reserved38[0x10];
    f32 shown;                 // +0x48: of the letters that appear now
    f32 speed;                 // +0x4c: of the clock
    f32 usualSpeed;            // +0x50
    f32 letterStart;           // +0x54: the clock's time at which the letter starts
    f32 pause;                 // +0x58: left before the next letter
    f32 pageTime;              // +0x5c
    f32 clock;                 // +0x60
    u16 letter;                // +0x64: the one that appears now
    u16 textPosition;          // +0x66: of what is not read yet
    u16 textEnd;               // +0x68
    u16 firstShown;            // +0x6a: the letters that appear now
    u16 lastShown;             // +0x6c
    u16 letterCount;           // +0x6e
    u8 isOn;                   // +0x70
    TextAnimatorFlag flags;    // +0x71
    TextAnimatorMode mode;     // +0x72
    u8 linePause;              // +0x73: after a line's end
};
static_assert(NN_OFFSETOF(TextAnimator, pPane) == 0x28);
static_assert(NN_OFFSETOF(TextAnimator, shown) == 0x48);
static_assert(NN_OFFSETOF(TextAnimator, letter) == 0x64);
static_assert(NN_OFFSETOF(TextAnimator, linePause) == 0x73);

/// What the animator reads of a letter of the text box
struct TextLetter {
    u32 code;              // +0x00: UTF-32
    u8 reserved04[0x94];
    f32 width;             // +0x98
    u8 reserved9c[0xc];
    s32 textPosition;      // +0xa8: of its first byte
    u8 reservedac[0xc];
};
static_assert(NN_OFFSETOF(TextLetter, width) == 0x98);
static_assert(NN_OFFSETOF(TextLetter, textPosition) == 0xa8);
static_assert(sizeof(TextLetter) == 0xb8);
GUEST_CALL() void GetTextLetter(const ui2d::TextBox& textBox, TextLetter* pLetter, s32 index, const ui2d::Pane* pPane);
/// What a tag of the text does: the speed, a pause, the page's time, or what the owner takes it for. start: of the letter after it
GUEST_CALL() void ApplyTextTag(f32 start, TextAnimator& animator, const char* pTag);
/// The letters from the first to the last appear, shown that far, and the text box is drawn again
GUEST_CALL() void ShowTextLetters(f32 shown, TextAnimator& animator, u16 first, u16 last);

/// The game's language when the player chose none, by the console's language: a column and a row of s_LanguageTable
GUEST_CALL() u32 GetConsoleRegionGroup();
GUEST_CALL() u32 GetConsoleLanguageGroup();
/// The console's language as the game was started with it
struct LanguageSetting {
    u32 language;
    u8 reserved04[0x3c];
    u8 isSet;             // +0x40
};
static_assert(NN_OFFSETOF(LanguageSetting, isSet) == 0x40);
extern const LanguageSetting* const s_pLanguageSetting;
/// The game's language of a language group (a row) and a region group, -1: none
constexpr u32 kRegionGroupCount = 7;
extern const s8 s_LanguageTable[];
/// Where the row of the language that stands in begins, for a region group from the second on
constexpr u32 kFallbackRowCount = 6;
extern const u32 s_FallbackLanguageRows[kFallbackRowCount];

}  // namespace game
