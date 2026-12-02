// The game data's values by name and its expressions
#include "game/game_GameData.h"

namespace game {

namespace {

/// The expression's values. One that does not fit is dropped.
class FlagStack {
public:
    void Push(bool value) {
        if (m_Count < Capacity) m_Values[m_Count++] = value;
    }
    bool Pop() { return m_Values[--m_Count]; }
    bool& GetTop() { return m_Values[m_Count - 1]; }
    s32 GetCount() const { return m_Count; }

private:
    static constexpr s32 Capacity = 32;

    s32 m_Count = 0;
    bool m_Values[Capacity];
};

/// The array's element, null: there is none
template <typename Array>
const u32* FindElement(const Array* pArray, s32 index) {
    if (pArray == nullptr || index < 0 || index >= pArray->GetCount()) return nullptr;
    return &pArray->pValues[static_cast<u32>(index) < pArray->size ? index : 0];
}

/// The single value, else the array's first
template <typename Single, typename Array>
const u32* FindValue(const GameDataTable<Single>& singles, const GameDataTable<Array>& arrays, u32 nameHash) {
    if (nameHash == 0) return nullptr;
    if (const Single* pSingle = singles.Find(nameHash)) return &pSingle->value;
    const Array* pArray = arrays.Find(nameHash);
    return pArray != nullptr && pArray->GetCount() > 0 ? &pArray->pValues[0] : nullptr;
}

/// The array's element, else the single value
template <typename Single, typename Array>
const u32* FindElementValue(const GameDataTable<Single>& singles, const GameDataTable<Array>& arrays, u32 nameHash,
                            s32 index) {
    if (nameHash == 0) return nullptr;
    if (const u32* pElement = FindElement(arrays.Find(nameHash), index)) return pElement;
    const Single* pSingle = singles.Find(nameHash);
    return pSingle != nullptr ? &pSingle->value : nullptr;
}

template <typename T>
bool Read(T* pOut, const u32* pValue) {
    if (pValue == nullptr) return false;
    *pOut = static_cast<T>(*pValue);
    return true;
}

}  // namespace

const GameDataNameTable::Entry* GameDataNameTable::Find(u32 nameHash) const {
    if (pEntries == nullptr || capacity == 0) return nullptr;
    const u32 first = nameHash % capacity;
    u32 i = first;
    do {
        if (pEntries[i].nameHash == nameHash) return &pEntries[i];
        if (pEntries[i].nameHash == 0) return nullptr;
        i = i + 1 < capacity ? i + 1 : 0;
    } while (i != first);
    return nullptr;
}

bool GameData::GetBool(bool* pOut, u32 nameHash) const {
    if (nameHash == 0) return false;
    if (const GameDataBool* pBool = bools.Find(nameHash)) {
        *pOut = pBool->value != 0;
        return true;
    }
    if (const GameDataArray* pArray = boolArrays.Find(nameHash)) {
        if (pArray->GetCount() < 1) return false;
        *pOut = (pArray->pValues[0] & 1) != 0;
        return true;
    }
    return false;
}

s32 GameDataEnumOrder::Compare(u32 value, u32 other) const {
    if (value == other) return 0;
    for (s32 i = 0; i < count; ++i) {
        if (pValues[i] == value) return 1;
        if (pValues[i] == other) return -1;
    }
    return 1;
}

bool GameData::GetInt(s32* pOut, u32 nameHash) const { return Read(pOut, FindValue(ints, intArrays, nameHash)); }
bool GameData::GetUInt(u32* pOut, u32 nameHash) const { return Read(pOut, FindValue(uints, uintArrays, nameHash)); }
bool GameData::GetEnum(u32* pOut, u32 nameHash) const { return Read(pOut, FindValue(enums, enumArrays, nameHash)); }

bool GameData::GetIntElement(s32* pOut, u32 nameHash, s32 index) const {
    return Read(pOut, FindElementValue(ints, intArrays, nameHash, index));
}
bool GameData::GetUIntElement(u32* pOut, u32 nameHash, s32 index) const {
    return Read(pOut, FindElementValue(uints, uintArrays, nameHash, index));
}
bool GameData::GetEnumElement(u32* pOut, u32 nameHash, s32 index) const {
    return Read(pOut, FindElementValue(enums, enumArrays, nameHash, index));
}

bool GameData::GetBoolElement(bool* pOut, u32 nameHash, s32 index) const {
    if (nameHash == 0) return false;
    const GameDataArray* pArray = boolArrays.Find(nameHash);
    if (pArray != nullptr && index >= 0 && index < pArray->GetCount()) {
        *pOut = (pArray->pValues[index >> 5] >> (index & 31) & 1) != 0;
        return true;
    }
    const GameDataBool* pBool = bools.Find(nameHash);
    if (pBool == nullptr) return false;
    *pOut = pBool->value != 0;
    return true;
}

bool GameData::CompareEnum(s32* pOut, u32 nameHash, u32 other) const {
    if (nameHash == 0) return false;
    if (const GameDataEnum* pEnum = enums.Find(nameHash)) {
        *pOut = pEnum->order.Compare(pEnum->value, other);
        return true;
    }
    const GameDataEnumArray* pArray = enumArrays.Find(nameHash);
    if (pArray == nullptr) return false;
    *pOut = pArray->order.Compare(pArray->pValues[0], other);
    return true;
}

bool GameData::CompareEnumElement(s32* pOut, u32 other, u32 nameHash, s32 index) const {
    if (nameHash == 0) return false;
    if (index == 0) {
        const GameDataEnum* pEnum = enums.Find(nameHash);
        if (pEnum == nullptr) return false;
        *pOut = pEnum->order.Compare(pEnum->value, other);
        return true;
    }
    const GameDataEnumArray& array = *enumArrays.Find(nameHash);
    const u32 element = static_cast<u32>(index) < array.size ? static_cast<u32>(index) : 0;
    *pOut = array.order.Compare(array.pValues[element], other);
    return true;
}

bool GameData::EvaluateExpression(bool* pOut, u32 nameHash) const {
    using Step = GameDataExpressionStep;

    if (nameHash == 0) return false;
    const GameDataNameTable::Entry* pEntry = expressionNames.Find(nameHash);
    if (pEntry == nullptr) return false;
    const GameDataExpression& expression = pExpressions[pEntry->index < expressionCount ? pEntry->index : 0];

    FlagStack stack;
    for (s32 i = 0; i < expression.stepCount; ++i) {
        const Step& step = expression.GetStep(static_cast<u32>(i));
        const Step& next = expression.GetStep(static_cast<u32>(i) + 1);
        bool flag;
        s32 number;
        u32 word;
        switch (step.op) {
            case Step::Op_Bool:
                if (GetBool(&flag, step.value)) stack.Push(flag);
                break;
            case Step::Op_BoolElement:
                if (GetBoolElement(&flag, step.value, step.index)) stack.Push(flag);
                break;
            case Step::Op_Expression:
                if (EvaluateExpression(&flag, step.value)) stack.Push(flag);
                break;

            case Step::Op_And:
            case Step::Op_Or:
                if (stack.GetCount() < 2) return false;
                flag = stack.Pop();
                stack.GetTop() = step.op == Step::Op_And ? (stack.GetTop() && flag) : (stack.GetTop() || flag);
                break;
            case Step::Op_Not:
                if (stack.GetCount() == 0) return false;
                stack.GetTop() = !stack.GetTop();
                break;

            case Step::Op_EnumEquals:
                if (next.op == Step::Op_EnumValue && GetEnum(&word, step.value)) stack.Push(word == next.value);
                break;
            case Step::Op_EnumElementEquals:
                if (next.op == Step::Op_EnumValue && GetEnumElement(&word, step.value, step.index)) {
                    stack.Push(word == next.value);
                }
                break;
            case Step::Op_EnumIsBefore:
            case Step::Op_EnumIsAfter:
                if (next.op == Step::Op_EnumValue && CompareEnum(&number, step.value, next.value)) {
                    stack.Push(step.op == Step::Op_EnumIsBefore ? number > 0 : number < 0);
                }
                break;
            case Step::Op_EnumElementIsBefore:
            case Step::Op_EnumElementIsAfter:
                if (next.op == Step::Op_EnumValue && CompareEnumElement(&number, next.value, step.value, step.index)) {
                    stack.Push(step.op == Step::Op_EnumElementIsBefore ? number > 0 : number < 0);
                }
                break;

            case Step::Op_IntEquals:
                if (next.op == Step::Op_IntValue && GetInt(&number, step.value)) {
                    stack.Push(number == static_cast<s32>(next.value));
                }
                break;
            case Step::Op_IntElementEquals:
                if (next.op == Step::Op_IntValue && GetIntElement(&number, step.value, step.index)) {
                    stack.Push(number == static_cast<s32>(next.value));
                }
                break;
            case Step::Op_IntIsLess:
            case Step::Op_IntIsGreater:
                if (next.op == Step::Op_IntValue && GetInt(&number, step.value)) {
                    const s32 other = static_cast<s32>(next.value);
                    stack.Push(step.op == Step::Op_IntIsLess ? number < other : number > other);
                }
                break;
            case Step::Op_IntElementIsLess:
            case Step::Op_IntElementIsGreater:
                if (next.op == Step::Op_IntValue && GetIntElement(&number, step.value, step.index)) {
                    stack.Push(number > static_cast<s32>(next.value));
                }
                break;

            case Step::Op_UIntEquals:
                if (next.op == Step::Op_UIntValue && GetUInt(&word, step.value)) stack.Push(word == next.value);
                break;
            case Step::Op_UIntElementEquals:
                if (next.op == Step::Op_UIntValue && GetUIntElement(&word, step.value, step.index)) {
                    stack.Push(word == next.value);
                }
                break;
            case Step::Op_UIntIsLess:
            case Step::Op_UIntIsGreater:
                if (next.op == Step::Op_UIntValue && GetUInt(&word, step.value)) {
                    stack.Push(step.op == Step::Op_UIntIsLess ? word < next.value : word > next.value);
                }
                break;
            case Step::Op_UIntElementIsLess:
            case Step::Op_UIntElementIsGreater:
                if (next.op == Step::Op_UIntValue && GetUIntElement(&word, step.value, step.index)) {
                    stack.Push(word > next.value);
                }
                break;
            default:
                break;
        }
    }
    if (stack.GetCount() != 1) return false;
    *pOut = stack.Pop();
    return true;
}

}  // namespace game
