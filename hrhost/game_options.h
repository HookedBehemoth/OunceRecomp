#pragma once
// OunceRecomp's own settings as rows of the game's Options screen, with no game file changed (game_options.cpp).
//
// The screen (UISystemOptionScreen, the pause menu's and the title's Options) makes one row per entry of the option
// table, the parsed UI/OptionSetTable bgyml that hangs off the game's UI singleton (+0x500: a count and an array of
// 0x28-byte entries), cloning a template part of its layout by the entry's ButtonType. Before it builds its rows
// (ui_option_screen_build_rows), the table here is the game's entries followed by a separator and one left/right choice
// row per setting, in memory of ours; the game then makes, places, focuses and scrolls them itself.
//
// Our rows have OptionType 18 and up (one per setting; the game's run 0..17). The game's lookups by OptionType are
// bounds-checked (an empty name above 17), its sequence takes the selected type as a number that none of its branches
// asks for, and an entry's value key is 0, which the game data reader and writer refuse: nothing of ours enters
// OptionData or the game's option save. What the game reads from its message file for a row, the title, the choice's
// text and the help line, is set here instead from our texts (a text pane keeps the pointer it is given). The choice's
// index (+0x5c) is ours: put in before the row's setup, which then sets its arrows by it, and taken whenever the row
// shows a new one (each step and decide ends in ui_option_choice_row_set_text).
//
// "Default Settings" (Y) resets the game's own options and leaves ours: they are the host's settings, kept in the
// options file, not part of the game's option save.
//
// Check that it applies: the line "settings: <n> rows of ours after the game's <m>" when the screen first opens, and
// "settings: <key> = <choice>, kept in <file>" at each change.

#include "engine/engine_Boundary.h"
#include "nn/types.h"

namespace hrhost {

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

/// A part layout of the game's UI (ui_layout_set_bound_text's object)
struct UiLayout;

/// A choice row object (ui_option_choice_row_setup's): its part layout, its OptionType, the index shown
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

/// What ui_option_screen_build_rows takes after the screen (x1): kept and passed on, not read here
struct OptionRowsArg;

/// A message reference as a bound text takes it: the text, its bytes, the attribute (-1: none)
struct alignas(16) MessageRef {
    const char* pText;
    u64 bytes;
    u64 attribute = ~0ull;
};

/// ui_layout_set_bound_text(layout, name, ref, 1, 0): the text pane of the name bound to the reference (the third word is
/// not read; the game's own calls give 1 and 0)
GUEST_CALL(ui_layout_set_bound_text) void SetBoundText(UiLayout* pLayout, const char* pName, const MessageRef* pRef, u64 unread,
                                                       u64 flags);
/// ui_option_choice_row_setup(row, entry, flag) as the game calls it (which runs the wrap below): the Upscaler row set up
/// again when the render scale changes
GUEST_CALL(ui_option_choice_row_setup) void CallChoiceRowSetup(ChoiceRow* pRow, const OptionRow* pEntry, u32 flag);

/// ui_option_screen_build_rows(screen, arg), first: the table made the game's entries, a separator, then ours
GUEST_HOOK(ui_option_screen_build_rows) engine::PatchResult AddSettingsRows(OptionScreen* pScreen, OptionRowsArg* pArg);
/// ui_option_choice_row_setup(row, entry, flag): ours gets its index before the setup and its title after
GUEST_WRAP(ui_option_choice_row_setup) void SetUpSettingsRow(ChoiceRow* pRow, const OptionRow* pEntry, u32 flag,
                                                             engine::Original<void(ChoiceRow*, const OptionRow*, u32)> original);
/// ui_option_choice_row_set_text(row): ours shows its choice, and a new index is the setting's new value (written to the
/// options file: libs/src/host/host_Settings.cpp)
GUEST_WRAP(ui_option_choice_row_set_text) void SetSettingsRowText(ChoiceRow* pRow, engine::Original<void(ChoiceRow*)> original);
/// ui_option_screen_set_caption(screen, type): the help line of ours
GUEST_WRAP(ui_option_screen_set_caption) void SetSettingsCaption(OptionScreen* pScreen, u64 type,
                                                                 engine::Original<void(OptionScreen*, u64)> original);

}  // namespace hrhost

/// The game's UI singleton (g_ui_singleton's object): the option table at +0x500
struct GameUiSingleton {
    u8 unk0[0x500];
    hrhost::OptionTable* pOptionTable;
};
