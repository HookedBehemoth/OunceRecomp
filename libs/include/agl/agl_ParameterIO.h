#pragma once

#include "nn/types.h"
#include "nn/util/util_Hash.h"
#include "sead/sead_SafeString.h"

// agl::utl's parameter system: named, hashed parameters (ParameterBase / Parameter<T>) chained into parameter objects
// (IParameterObj), the objects into parameter lists (ParameterList), the root list being the IParameterIO a layer or
// subsystem derives from ("aglsdw", "aglsky", "aglstar", ...). The layouts are the engine's, read from their
// constructors in OoT (labels: f_80cfa8f0 ParameterBase, which hashes "default"; f_80cfcd20 initializeParameter, which
// links a parameter into its object; f_80cf9b80 IParameterObj; f_80723d70 ParameterList::addObj; f_80915c90
// IParameterIO, the list named "param_root"; their users sun_shadow_view_params_init, sky_lut_set_construct and
// f_80723e10, the "aglstar" layer), with this library's virtual table pointer at +0x0 where the engine has agl's. A parameter's value is at +0x18
// (docs: hr/sky.h "value = param + 0x18"; sun_shadow_view_params_init's parameters 0x20 apart).
//
// Names are hashed with CRC-32 (sead::HashCRC32::calcStringHash). The engine also stores, at IParameterObj +0x28 and
// ParameterList +0x40, the entry of its debug name table for the name when that table exists; this library leaves
// them null (there is no such table here).

namespace agl::utl {

class IParameterObj;

inline u32 CalcParameterNameHash(const char* pName) {
    u32 crc = nn::util::Crc32InitialValue;
    if (pName[0] == '\0') return 0;
    for (const char* p = pName; *p != '\0'; ++p) {
        crc = nn::util::UpdateCrc32(crc, static_cast<u8>(*p));
    }
    return ~crc;
}

/// A parameter: its name hash and the next parameter of its object.
class ParameterBase {
public:
    ParameterBase() : m_NameHash(CalcParameterNameHash("default")) {}
    virtual ~ParameterBase() = default;

    /// Names the parameter and appends it to the object's parameters (label and meta are only for editors).
    void initializeParameter(const char* pName, const char* pLabel, const char* pMeta, IParameterObj* pObj);

    u32 getNameHash() const { return m_NameHash; }
    ParameterBase* getNext() const { return m_pNext; }

protected:
    u32 m_NameHash = 0;                // +0x08
    ParameterBase* m_pNext = nullptr;  // +0x10
};

/// A parameter holding a T at +0x18.
template <typename T>
class Parameter : public ParameterBase {
public:
    Parameter() = default;
    Parameter(const T& value, const char* pName, const char* pLabel, IParameterObj* pObj) : m_Value(value) {
        initializeParameter(pName, pLabel, "", pObj);
    }

    /// Names the parameter, appends it to the object's and sets the value.
    void init(const T& value, const char* pName, const char* pLabel, IParameterObj* pObj) {
        initializeParameter(pName, pLabel, "", pObj);
        m_Value = value;
    }

    const T& ref() const { return m_Value; }
    T& ref() { return m_Value; }
    const T* getValuePtr() const { return &m_Value; }
    void setValue(const T& value) { m_Value = value; }

private:
    T m_Value{};  // +0x18
};

/// A parameter object: its parameters (a singly linked list kept with its tail), its name hash and the next object of
/// its list.
class IParameterObj {
public:
    virtual ~IParameterObj() = default;

    ParameterBase* getFirstParameter() const { return m_pFirstParameter; }
    s32 getParameterCount() const { return m_ParameterCount; }
    u32 getNameHash() const { return m_NameHash; }
    IParameterObj* getNext() const { return m_pNext; }

    /// The parameter with this name hash, or null.
    ParameterBase* findParameter(u32 nameHash) const;

private:
    friend class ParameterBase;
    friend class ParameterList;

    ParameterBase* m_pFirstParameter = nullptr;  // +0x08
    ParameterBase* m_pLastParameter = nullptr;   // +0x10
    s32 m_ParameterCount = 0;                    // +0x18
    u32 m_NameHash = 0;                          // +0x1c: set by ParameterList::addObj
    IParameterObj* m_pNext = nullptr;            // +0x20
    const void* m_pNameEntry = nullptr;          // +0x28: the debug name table's entry (see the top)
    u64 m_Unk30 = 0;                             // +0x30
};

/// A parameter list: its objects (a singly linked list kept with its tail) and its name hash.
class ParameterList {
public:
    virtual ~ParameterList() = default;

    /// Names the object and appends it to the list's objects.
    void addObj(IParameterObj* pObj, const char* pName);
    /// Takes the object out of the list, when it is in it (f_809ccb40).
    void removeObj(IParameterObj* pObj);

    IParameterObj* getFirstObj() const { return m_pFirstObj; }
    u32 getNameHash() const { return m_NameHash; }
    /// The object with this name hash, or null.
    IParameterObj* findObj(u32 nameHash) const;

protected:
    void setName(const char* pName) { m_NameHash = CalcParameterNameHash(pName); }

private:
    IParameterObj* m_pFirstObj = nullptr;  // +0x08
    IParameterObj* m_pLastObj = nullptr;   // +0x10
    u64 m_Unk18 = 0;                       // +0x18
    u64 m_Unk20 = 0;                       // +0x20
    u32 m_NameHash = 0;                    // +0x28
    u64 m_Unk30 = 0;                       // +0x30
    u64 m_Unk38 = 0;                       // +0x38
    const void* m_pNameEntry = nullptr;    // +0x40: the debug name table's entry (see the top)
};

/// The root parameter list ("param_root") of a parameter file: its type name (cut to 63 characters) and version.
class IParameterIO : public ParameterList {
public:
    IParameterIO(const char* pType, u32 version) : m_Type(pType), m_Version(version) { setName("param_root"); }

    const char* getType() const { return m_Type.cstr(); }
    u32 getVersion() const { return m_Version; }

private:
    sead::FixedSafeString<0x40> m_Type;      // +0x48
    u32 m_Version = 0;                       // +0x98
    u64 m_UnkA0 = 0;                         // +0xa0
    sead::FixedSafeString<0x100> m_Path;     // +0xa8
    u32 m_Unk1b8 = 0;                        // +0x1b8
    u32 m_Unk1bc = 2;                        // +0x1bc
};

// The engine's sizes (offsets checked in the tests, the classes being polymorphic).
static_assert(sizeof(ParameterBase) == 0x18);
static_assert(sizeof(Parameter<f32>) == 0x20);
static_assert(sizeof(Parameter<s32>) == 0x20);
static_assert(sizeof(Parameter<bool>) == 0x20);
static_assert(sizeof(IParameterObj) == 0x38);
static_assert(sizeof(ParameterList) == 0x48);
static_assert(sizeof(IParameterIO) == 0x1c0);

}  // namespace agl::utl
