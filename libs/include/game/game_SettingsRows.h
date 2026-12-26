#pragma once
// OunceRecomp's own settings as rows of the game's Options screen, with no game file changed (game_SettingsRows.cpp).
//
// The screen (UISystemOptionScreen, the pause menu's and the title's Options) makes one row per entry of the option
// table, the parsed UI/OptionSetTable bgyml that hangs off the game's UI singleton (+0x500: a count and an array of
// 0x28-byte entries), cloning a template part of its layout by the entry's ButtonType. Before it builds its rows
// (AddSettingsRows), the table here is the game's entries followed by a separator and one left/right choice
// row per setting, in the singleton's heap; the game then makes, places, focuses and scrolls them itself.
//
// Our rows have OptionType 18 and up (one per setting; the game's run 0..17). The game's lookups by OptionType are
// bounds-checked (an empty name above 17), its sequence takes the selected type as a number that none of its branches
// asks for, and an entry's value key is 0, which the game data reader and writer refuse: nothing of ours enters
// OptionData or the game's option save. What the game reads from its message file for a row, the title, the choice's
// text and the help line, is set here instead from our texts (a text pane keeps the pointer it is given). The choice's
// index (+0x5c) is ours: put in before the row's setup, which then sets its arrows by it, and taken whenever the row
// shows a new one (each step and decide ends in SetSettingsRowText).
//
// "Default Settings" (Y) resets the game's own options and leaves ours: they are the host's settings, kept in the
// options file, not part of the game's option save.
//
// Check that it applies: the line "settings: <n> rows of ours after the game's <m>" when the screen first opens, and
// "settings: <key> = <choice>, kept in <file>" at each change.

#include "engine/engine_Boundary.h"
#include "nn/types.h"
#include "sead/sead_Heap.h"

namespace game {

/// An entry of the option table
struct OptionRow {
    u32 type;              // OptionType
    u32 button;            // ButtonType: 0 toggle, 1 choice, 2 button, 3 separator
    u32 unk8, unkC;
    u32 choices;           // +0x10: the choices' count (the arrows' ends)
    u32 unk14;
    u32* pChoiceValues;    // +0x18: their enum values (only the game data writer reads them)
    u32 key;               // +0x20: the value's game data key (0: none)
    u32 check;             // +0x24: the game data bool that shows the row (0: always)
};
static_assert(sizeof(OptionRow) == 0x28 && NN_OFFSETOF(OptionRow, pChoiceValues) == 0x18 && NN_OFFSETOF(OptionRow, check) == 0x24);

/// The option table (the UI singleton's +0x500)
struct OptionTable {
    s32 count;
    u32 unk4;
    OptionRow* pRows;
    u32 focusedType;   // +0x10: the OptionType focused last
};
static_assert(NN_OFFSETOF(OptionTable, pRows) == 0x8 && NN_OFFSETOF(OptionTable, focusedType) == 0x10);

/// A part layout of the game's UI (SetBoundText's object)
struct UiLayout;

/// A choice row object (SetUpSettingsRow's): its part layout, its OptionType, the index shown
struct ChoiceRow {
    u8 unk0[0x20];
    UiLayout* pLayout;   // +0x20
    u8 unk28[0x30];
    u32 type;            // +0x58
    s32 index;           // +0x5c
};
static_assert(NN_OFFSETOF(ChoiceRow, pLayout) == 0x20 && NN_OFFSETOF(ChoiceRow, type) == 0x58 && NN_OFFSETOF(ChoiceRow, index) == 0x5c);

/// The Options screen (UISystemOptionScreen): its layout at +0x28 (the help line's)
struct OptionScreen {
    u8 unk0[0x28];
    UiLayout* pLayout;   // +0x28
};

/// What AddSettingsRows takes after the screen (x1): kept and passed on, not read here
struct OptionRowsArg;

/// A message reference as a bound text takes it: the text, its bytes, the attribute (-1: none)
struct alignas(16) MessageRef {
    const char* pText;
    u64 bytes;
    u64 attribute = ~0ull;
};

/// SetBoundText(layout, name, ref, 1, 0): the text pane of the name bound to the reference (the third word is
/// not read; the game's own calls give 1 and 0)
GUEST_CALL() void SetBoundText(UiLayout* pLayout, const char* pName, const MessageRef* pRef, u64 unread,
                    u64 flags);

/// AddSettingsRows(screen, arg), first: the table made the game's entries, a separator, then ours
GUEST_HOOK() engine::PatchResult AddSettingsRows(OptionScreen* pScreen, OptionRowsArg* pArg);
/// SetUpSettingsRow(row, entry, flag): ours gets its index before the setup and its title after
GUEST_WRAP() void SetUpSettingsRow(ChoiceRow* pRow, const OptionRow* pEntry, u32 flag,
                    engine::Original<void(ChoiceRow*, const OptionRow*, u32)> original);
/// SetSettingsRowText(row): ours shows its choice, and a new index is the setting's new value (written to the
/// options file: libs/src/host/host_Settings.cpp)
GUEST_WRAP() void SetSettingsRowText(ChoiceRow* pRow, engine::Original<void(ChoiceRow*)> original);
/// SetSettingsCaption(screen, type): the help line of ours
GUEST_WRAP() void SetSettingsCaption(OptionScreen* pScreen, u64 type,
                    engine::Original<void(OptionScreen*, u64)> original);

/// The game's UI
struct UiSingleton {
    u8 reserved000[0x500];
    OptionTable* pOptionTable;   // +0x500: deleted with the singleton, its rows too
    u8 reserved508[0x588 - 0x508];
    u8 giantSwordFlags;          // +0x588: set while the player's giant sword touches something (game::CalcEquipment)
    u8 reserved589[0x7d8 - 0x589];
    sead::Heap* pHeap;           // +0x7d8: the one it lies in (its disposer's)
};
static_assert(NN_OFFSETOF(UiSingleton, pHeap) == 0x7d8);
static_assert(NN_OFFSETOF(UiSingleton, pOptionTable) == 0x500);
static_assert(NN_OFFSETOF(UiSingleton, giantSwordFlags) == 0x588);
extern UiSingleton* const s_pUiSingleton;
/// The names of a row's panes, and of the screen's with the help line
extern const char s_TitlePaneName[], s_ChoicePaneName[], s_CaptionPaneName[];

}  // namespace game
