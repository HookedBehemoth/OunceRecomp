#include "game/game_TextAnimator.h"

#include <cstring>

#include "nn/util/util_Math.h"
#include "ounce/ounce_SettingKeys.h"
#include "ui2d/ui2d_Pane.h"
#include "ui2d/ui2d_TextBox.h"

namespace game {

namespace {

/// The start of a tag in a text: with arguments, or the end of one
constexpr u8 kTag = 0xe;
constexpr u8 kEndTag = 0xf;
constexpr u32 kTagSize = 7, kEndTagSize = 5;   // (without the arguments)

u16 ReadHalf(const char* p) {
    u16 value;
    std::memcpy(&value, p, sizeof(value));
    return value;
}
struct Tag {
    const char* p;

    static bool IsAt(const char* p) { return (*p & 0xfe) == kTag; }
    u16 GetGroup() const { return ReadHalf(p + 1); }
    u16 GetKind() const { return ReadHalf(p + 3); }
    const char* GetEnd() const { return static_cast<u8>(*p) == kEndTag ? p + kEndTagSize : p + ReadHalf(p + 5) + kTagSize; }
    bool IsRuby() const { return GetGroup() == 0 && GetKind() == 0 && ReadHalf(p + 9) != 0; }
    /// The letters of its reading: up to the first that is no UTF-8 of three bytes at most
    u32 CountRuby() const;
};

/// The bytes of the character that starts with the byte; 0: not of three at most
u32 GetSize(char first) {
    const auto byte = static_cast<u8>(first);
    if (byte < 0x80) return 1;
    if ((byte & 0xe0) == 0xc0) return 2;
    return (byte & 0xf0) == 0xe0 ? 3 : 0;
}
u32 Tag::CountRuby() const {
    const char* const pLetters = p + 11;
    const u32 size = ReadHalf(p + 9);
    u32 count = 0;
    for (u32 i = 0; i < size; ++count) {
        const u32 letterSize = GetSize(pLetters[i]);
        if (letterSize == 0) break;
        i += letterSize;
    }
    return count;
}

/// The language that the game shows
u32 GetLanguage() {
    if (s_pLanguageSetting != nullptr && s_pLanguageSetting->isSet == 1) return s_pLanguageSetting->language;
    const u32 region = GetConsoleRegionGroup();
    const s8 own = s_LanguageTable[GetConsoleLanguageGroup() * kRegionGroupCount + region];
    if (own >= 0) return static_cast<u32>(own);
    const s8 fallback = s_LanguageTable[(region - 1 < kFallbackRowCount ? s_FallbackLanguageRows[region - 1] : 0) + region];
    return fallback >= 0 ? static_cast<u32>(fallback) : 0;
}
constexpr u32 kThai = 0x11;

namespace thai {

bool IsLetter(u32 code) { return code >> 16 == 0 && (code & 0xff80) == 0xe00; }
bool IsConsonant(u32 code) { return code - 0xe01 <= 0x2d; }
bool IsVowelBefore(u32 code) { return code - 0xe40 < 5; }
bool IsVowelAfter(u32 code) { return code == 0xe30 || code == 0xe32 || code == 0xe33; }
/// Above or below the consonant
bool IsMark(u32 code) {
    return code == 0xe31 || (code >= 0xe34 && code <= 0xe3a) || (code >= 0xe47 && code <= 0xe4e);
}

}  // namespace thai

f32 TakeTime(f32 left, f32 time) {
    const f32 rest = left - time;
    return rest < 0.0f ? 0.0f : rest;
}

}  // namespace

void TextAnimator::Step(f32 time) {
    if (NN_UTIL_HAS_ANY(flags, TextAnimatorFlag::CountsPage) && pageTime > 0.0f) pageTime = TakeTime(pageTime, time);
    if (NN_UTIL_HAS_ANY(flags, TextAnimatorFlag::IsDone) || pPane == nullptr || (isOn & 1) == 0 || letterCount == 0) return;
    constexpr f32 kSpeeds[] = {1, 2, 4, 1e6f};   // (text_speed's choices; the last: the page at once, as the game's own skip does)
    time *= kSpeeds[host::GetSettings().Get(ounce::setting::TEXT_SPEED)];

    flags = flags & ~TextAnimatorFlag::UntilNextStep;
    if (pause > 0.0f) {
        if (mode != TextAnimatorMode::Skip) {
            pause = TakeTime(pause, time);
            return;
        }
        pause = 0.0f;
    }
    u32 index = letter;
    if (letterCount <= index) return Finish();
    clock = nn::util::math::fma(speed, time, clock);

    const auto getLetter = [&](u32 of) {
        TextLetter result;
        GetTextLetter(*pPane->pContent->pTextBox, &result, static_cast<s32>(of), pPane);
        return result;
    };
    const auto takeWidth = [&](const TextLetter& of) {
        const f32 width = of.width + pPane->pContent->pTextBox->letterSpacing;
        if (pause == 0.0f) flags = flags & ~TextAnimatorFlag::Pauses;
        return width;
    };
    f32 start = letterStart;
    for (;;) {
        const TextLetter shownLetter = getLetter(index);
        // The text before the letter: its tags, and the pause after a line
        while (textPosition < shownLetter.textPosition && pause <= 0.0f) {
            const char* const p = pText + textPosition;
            if (Tag::IsAt(p)) {
                const char* const pEnd = Tag{p}.GetEnd();
                ApplyTextTag(start, *this, p);
                textPosition = static_cast<u16>(pEnd - pText);
                continue;
            }
            const u32 size = GetSize(*p);
            textPosition = static_cast<u16>(textPosition + (size != 0 ? size : 1));
            if (linePause != 0 && *p == '\n' && !NN_UTIL_HAS_ANY(flags, TextAnimatorFlag::Pauses) && mode == TextAnimatorMode::Paced) pause = linePause;
        }

        u32 next = index + 1;
        f32 end = start;
        const Tag tag{pText + shownLetter.textPosition};
        const u32 code = shownLetter.code;
        const u32 rubyCount = Tag::IsAt(tag.p) && tag.IsRuby() ? tag.CountRuby() : 0;
        if (rubyCount != 0) {
            next = index + rubyCount;
        } else if (GetLanguage() == kThai && thai::IsLetter(code) && thai::IsConsonant(code)) {
            const f32 width = takeWidth(shownLetter);
            while (next < letterCount && thai::IsMark(getLetter(next).code)) ++next;
            end = start + width;
        } else if (GetLanguage() != kThai || !thai::IsLetter(code) || thai::IsVowelBefore(code) || thai::IsVowelAfter(code)) {
            end = start + takeWidth(shownLetter);
        }

        if (pause > 0.0f) {
            ShowTextLetters(0.0f, *this, static_cast<u16>(index), static_cast<u16>(index));
            letter = static_cast<u16>(index);
            letterStart = start;
            return;
        }
        if (clock <= end && mode == TextAnimatorMode::Paced) {
            const f32 share = 1.0f - (end - clock) / (end - start);
            const f32 atMostOne = share > 1.0f ? 1.0f : share;
            const u32 last = GetLanguage() == kThai ? next - 1 : index;
            // (the class's virtual +0x50 maps the share: the only one gives it back as it is)
            ShowTextLetters(share < 0.0f ? 0.0f : atMostOne, *this, static_cast<u16>(index), static_cast<u16>(last));
            if (index > letter) {
                letterStart = start;
                letter = static_cast<u16>(index);
            }
            return;
        }
        if (next >= letterCount) break;
        index = next;
        start = end;
    }

    // The tags after the last letter, up to the page's end
    constexpr u16 kPageEndKind = 4;
    for (u16 position = textPosition; position < textEnd;) {
        const char* const p = pText + position;
        if (Tag::IsAt(p)) {
            const Tag tag{p};
            if (tag.GetGroup() == 0 && tag.GetKind() == kPageEndKind) break;
            const char* const pEnd = tag.GetEnd();
            ApplyTextTag(start, *this, p);
            position = static_cast<u16>(pEnd - pText);
        } else {
            const u32 size = GetSize(*p);
            position = static_cast<u16>(position + (size != 0 ? size : 1));
        }
    }
    Finish();
}

}  // namespace game
