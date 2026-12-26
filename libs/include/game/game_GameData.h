#pragma once

#include "engine/engine_Boundary.h"
#include "nn/types.h"

namespace game {

struct ActorSaveEntry {
    u64 hash = 0;
    u32 reserved08 = 0;
    u8 isHidden = 0;   // +0x0c
};
static_assert(sizeof(ActorSaveEntry) == 0x10);

/// A named flag
struct GameDataBool {
    u8 reserved00[0x16] = {};
    u8 value = 0;   // +0x16
    u8 reserved17 = 0;
};
static_assert(sizeof(GameDataBool) == 0x18);

/// A named array of values (flags: 32 to a word)
struct GUEST_CLASS() GameDataArray {
    GUEST_VIRTUAL(0x20) s32 GetCount() const;

    u8 reserved00[0x20] = {};       // +0x00: the game's table
    u32 size = 0;                   // +0x20: an index at or past it is 0
    u8 reserved24[4] = {};
    const u32* pValues = nullptr;   // +0x28
    u8 reserved30[0x10] = {};
};
static_assert(sizeof(GameDataArray) == 0x40);

/// A named number
struct GameDataNumber {
    u8 reserved00[0x1c] = {};
    u32 value = 0;   // +0x1c
    u8 reserved20[8] = {};
};
static_assert(sizeof(GameDataNumber) == 0x28);

/// A list of an enum's values (their hashes), in the enum's order
struct GameDataEnumOrder {
    s32 count = 0;
    u8 reserved04[4] = {};
    const u32* pValues = nullptr;

    /// How a value stands to another in the order: 0 the same, 1 before it (or neither is listed), -1 after it
    s32 Compare(u32 value, u32 other) const;
};
static_assert(sizeof(GameDataEnumOrder) == 0x10);

/// A named enum value
struct GameDataEnum {
    u8 reserved00[0x1c] = {};
    u32 value = 0;             // +0x1c
    u8 reserved20[8] = {};
    GameDataEnumOrder order;   // +0x28
};
static_assert(sizeof(GameDataEnum) == 0x38);

/// A named structure: its members are named values of their own
struct GameDataStruct {
    u8 reserved00[0x18] = {};
    s32 count = 0;   // +0x18
    u8 reserved1c[4] = {};
};
static_assert(sizeof(GameDataStruct) == 0x20);

/// A named array of enum values
struct GameDataEnumArray : GameDataArray {
    GameDataEnumOrder order;   // +0x40
};
static_assert(sizeof(GameDataEnumArray) == 0x50);

/// A table from a name's hash to an index (open addressing by hash mod capacity, 0: empty)
struct GameDataNameTable {
    struct Entry {
        u32 nameHash;
        u32 index;
    };

    const Entry* pEntries = nullptr;
    u32 reserved08 = 0;
    u32 capacity = 0;   // +0x0c

    const Entry* Find(u32 nameHash) const;
};
static_assert(sizeof(GameDataNameTable) == 0x10);

/// The named values of one kind
template <typename T>
struct GameDataTable {
    u32 count = 0;   // an index at or past it is 0
    u8 reserved04[4] = {};
    const T* pItems = nullptr;
    GameDataNameTable names;
    u8 reserved20[0x40] = {};

    const T* Find(u32 nameHash) const {
        const GameDataNameTable::Entry* pEntry = names.Find(nameHash);
        return pEntry != nullptr ? &pItems[pEntry->index < count ? pEntry->index : 0] : nullptr;
    }
};
static_assert(sizeof(GameDataTable<GameDataBool>) == 0x60);

/// A step of an expression. The values go on a stack of flags; a comparison takes the number it compares with from the
/// next step (Op_EnumValue, Op_IntValue or Op_UIntValue).
struct GameDataExpressionStep {
    enum Op : u8 {
        Op_Bool = 0,
        Op_EnumEquals = 1,
        Op_EnumValue = 2,
        Op_And = 3,
        Op_Or = 4,
        Op_Not = 5,
        Op_BoolElement = 8,
        Op_EnumElementEquals = 9,
        Op_Expression = 10,
        Op_EnumIsBefore = 11,
        Op_EnumIsAfter = 12,
        Op_EnumElementIsBefore = 13,
        Op_EnumElementIsAfter = 14,
        Op_IntEquals = 15,
        Op_IntValue = 16,
        Op_IntElementEquals = 17,
        Op_IntIsLess = 18,
        Op_IntIsGreater = 19,
        Op_IntElementIsLess = 20,   // (is greater, too: the engine tests for Op_IntIsLess)
        Op_IntElementIsGreater = 21,
        Op_UIntEquals = 22,
        Op_UIntValue = 23,
        Op_UIntElementEquals = 24,
        Op_UIntIsLess = 25,
        Op_UIntIsGreater = 26,
        Op_UIntElementIsLess = 27,   // (is greater, too: the engine tests for Op_UIntIsLess)
        Op_UIntElementIsGreater = 28,
    };

    s32 index = 0;   // +0x00: an array's element
    u32 value = 0;   // +0x04: the name hash, or the number
    u8 op = 0;       // +0x08: Op
    u8 reserved09[3] = {};
};
static_assert(sizeof(GameDataExpressionStep) == 0xc);

struct GameDataExpression {
    u8 reserved00[8] = {};
    s32 stepCount = 0;                              // +0x08
    u8 reserved0c[4] = {};
    const GameDataExpressionStep* pSteps = nullptr;   // +0x10

    const GameDataExpressionStep& GetStep(u32 index) const {
        return pSteps[index < static_cast<u32>(stepCount) ? index : 0];
    }
};
static_assert(sizeof(GameDataExpression) == 0x18);

/// The game data: the game's named values
struct GameData {
    u8 reserved000[0x10] = {};
    GameDataTable<GameDataBool> bools;             // +0x010
    GameDataTable<GameDataArray> boolArrays;       // +0x070
    GameDataTable<GameDataNumber> ints;            // +0x0d0
    GameDataTable<GameDataArray> intArrays;        // +0x130
    u8 reserved190[0x250 - 0x190] = {};
    GameDataTable<GameDataEnum> enums;             // +0x250
    GameDataTable<GameDataEnumArray> enumArrays;   // +0x2b0
    u8 reserved310[0x790 - 0x310] = {};
    GameDataTable<GameDataNumber> uints;           // +0x790
    GameDataTable<GameDataArray> uintArrays;       // +0x7f0
    u8 reserved850[0xc10 - 0x850] = {};
    u32 structCount = 0;                             // +0xc10
    u8 reservedc14[4] = {};
    const GameDataStruct* pStructs = nullptr;        // +0xc18
    GameDataNameTable structNames;                   // +0xc20
    u8 reservedc30[0xc38 - 0xc30] = {};
    u32 expressionCount = 0;                         // +0xc38
    u8 reservedc3c[4] = {};
    const GameDataExpression* pExpressions = nullptr;   // +0xc40
    GameDataNameTable expressionNames;               // +0xc48
    u32 saveEntryCount = 0;                          // +0xc58
    const ActorSaveEntry* pSaveEntries = nullptr;    // +0xc60

    const ActorSaveEntry* FindSaveEntry(u64 hash) const;
    /// The structure of this name hash, or null
    const GameDataStruct* FindStruct(u32 nameHash) const;
    /// The flag of this name hash, or the first flag of the array of this name hash. False when there is none.
    bool GetBool(bool* pOut, u32 nameHash) const;
    /// The others' values likewise (the values' bits)
    bool GetInt(s32* pOut, u32 nameHash) const;
    bool GetUInt(u32* pOut, u32 nameHash) const;
    bool GetEnum(u32* pOut, u32 nameHash) const;
    /// An element of the array of this name hash, or the single value of this name hash when there is no such element
    bool GetBoolElement(bool* pOut, u32 nameHash, s32 index) const;
    bool GetIntElement(s32* pOut, u32 nameHash, s32 index) const;
    bool GetUIntElement(u32* pOut, u32 nameHash, s32 index) const;
    bool GetEnumElement(u32* pOut, u32 nameHash, s32 index) const;
    /// How the enum's value (its array's first) stands to another (GameDataEnumOrder::Compare)
    bool CompareEnum(s32* pOut, u32 nameHash, u32 other) const;
    /// Likewise an element of the array; index 0: the single value
    bool CompareEnumElement(s32* pOut, u32 other, u32 nameHash, s32 index) const;
    /// The expression of this name hash. False when there is none, or when it does not leave one value.
    bool EvaluateExpression(bool* pOut, u32 nameHash) const;
};
static_assert(NN_OFFSETOF(GameData, uints) == 0x790);
static_assert(NN_OFFSETOF(GameData, structNames) == 0xc20);
static_assert(NN_OFFSETOF(GameData, expressionNames) == 0xc48);
static_assert(NN_OFFSETOF(GameData, pSaveEntries) == 0xc60);

}  // namespace game
