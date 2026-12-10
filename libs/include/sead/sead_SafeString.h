#pragma once

#include <cstdarg>
#include <cstdio>
#include <cstring>

#include "engine/engine_Boundary.h"
#include "nn/types.h"
#include "nn/util/util_MinMax.h"

namespace sead {

/// sead::SafeString: a pointer to a NUL-terminated string. In this engine the string classes have no virtual table:
/// agl::utl::IParameterIO's FixedSafeString members are {pointer, buffer size, buffer} with nothing before the pointer
/// (its constructor, see agl_ParameterIO.h).
class SafeString {
public:
    SafeString() : m_pStringTop(&cNullChar) {}
    explicit SafeString(const char* pString) : m_pStringTop(pString) {}

    /// The longest string the engine measures (a longer one counts as empty)
    static constexpr s32 cMaximumLength = 0x400000;

    const char* cstr() const { return m_pStringTop; }
    /// The length: 0 with no string and for one longer than cMaximumLength
    s32 calcLength() const {
        if (m_pStringTop == nullptr) return 0;
        s32 length = 0;
        while (m_pStringTop[length] != '\0') {
            if (length == cMaximumLength) return 0;
            ++length;
        }
        return length;
    }
    /// Equal strings (the same one, or equal within cMaximumLength characters and their end)
    bool isEqual(const SafeString& other) const {
        if (m_pStringTop == other.m_pStringTop) return true;
        for (s32 i = 0; i <= cMaximumLength; ++i) {
            if (m_pStringTop[i] != other.m_pStringTop[i]) return false;
            if (m_pStringTop[i] == '\0') return true;
        }
        return false;
    }
    bool isEmpty() const { return m_pStringTop[0] == '\0'; }

    /// The first n characters compared (at most cMaximumLength): 0 when equal (or the same string), else the sign of
    /// the first difference, a string that ends first being the lesser
    s32 comparen(const SafeString& other, s32 n) const {
        if (n > cMaximumLength) n = cMaximumLength;
        if (m_pStringTop == other.m_pStringTop) return 0;
        for (s32 i = 0; i < n; ++i) {
            const u8 c = static_cast<u8>(m_pStringTop[i]);
            const u8 otherC = static_cast<u8>(other.m_pStringTop[i]);
            if (c != otherC) return c < otherC ? -1 : 1;
            if (c == '\0') return 0;
        }
        return 0;
    }

    /// SafeString::findIndex (f_809d78c0): where the string first holds the other, or -1
    GUEST_REPLACE(sead_string_find_index) s32 findIndex(const SafeString& other) const {
        const s32 length = calcLength();
        const s32 otherLength = other.calcLength();
        for (s32 i = 0; i <= length - otherLength; ++i) {
            if (SafeString(m_pStringTop + i).comparen(other, otherLength) == 0) return i;
        }
        return -1;
    }

    /// The string from a character on (empty when that is past its end)
    SafeString getPart(s32 at) const {
        if (at < 0 || at > calcLength()) return SafeString();
        return SafeString(m_pStringTop + at);
    }

protected:
    static constexpr char cNullChar = '\0';

    const char* m_pStringTop;  // +0x00
};
static_assert(sizeof(SafeString) == 0x8);

/// sead::BufferedSafeString: a SafeString over a buffer of known size that it writes.
class BufferedSafeString : public SafeString {
public:
    BufferedSafeString(char* pBuffer, s32 bufferSize) : SafeString(pBuffer), m_BufferSize(bufferSize) {
        pBuffer[0] = '\0';
    }

    char* getBuffer() const { return const_cast<char*>(m_pStringTop); }
    s32 getBufferSize() const { return m_BufferSize; }
    /// Ends the string at the buffer's last byte, whatever was written there
    void terminate() { getBuffer()[m_BufferSize - 1] = '\0'; }

    /// Copies the string, cut to the buffer; returns the length written.
    s32 copy(const char* pString) {
        char* pBuffer = getBuffer();
        if (pString == pBuffer) return calcLength();
        const usize length = nn::util::Min(std::strlen(pString), static_cast<usize>(m_BufferSize - 1));
        std::memmove(pBuffer, pString, length);
        pBuffer[length] = '\0';
        return static_cast<s32>(length);
    }

    /// printf into the buffer, cut to it; returns the length vsnprintf reports.
    s32 format(const char* pFormat, ...) __attribute__((format(printf, 2, 3))) {
        va_list args;
        va_start(args, pFormat);
        const s32 length = std::vsnprintf(getBuffer(), static_cast<usize>(m_BufferSize), pFormat, args);
        va_end(args);
        return length;
    }

    /// Copies at most a number of characters, cut to the buffer
    void copy(const char* pString, s32 length) {
        char* pBuffer = getBuffer();
        if (pString == pBuffer) return;
        length = nn::util::Min(length, m_BufferSize - 1);
        std::memmove(pBuffer, pString, static_cast<usize>(length));
        pBuffer[length] = '\0';
    }

    /// Appends at most a number of characters, cut to the buffer
    void append(const char* pString, s32 length) {
        terminate();
        const s32 end = calcLength();
        length = nn::util::Min(length, m_BufferSize - 1 - end);
        if (length <= 0) return;
        std::memmove(getBuffer() + end, pString, static_cast<usize>(length));
        getBuffer()[end + length] = '\0';
    }

    /// printf to the string's end, cut to the buffer
    void appendFormat(const char* pFormat, ...) __attribute__((format(printf, 2, 3))) {
        terminate();
        const s32 end = calcLength();
        va_list args;
        va_start(args, pFormat);
        std::vsnprintf(getBuffer() + end, static_cast<usize>(m_BufferSize - end), pFormat, args);
        va_end(args);
    }

    /// Copies the other string from a character on, cut to the buffer; ends the string after it only when it was
    /// shorter. Returns the length copied (nothing is written when that is 0)
    s32 copyAt(s32 at, const SafeString& other) {
        terminate();
        char* pBuffer = getBuffer();
        const s32 length = calcLength();
        s32 copyLength = other.calcLength();
        if (copyLength >= m_BufferSize - at) copyLength = m_BufferSize - at - 1;
        if (copyLength <= 0) return 0;
        std::memcpy(pBuffer + at, other.cstr(), static_cast<usize>(copyLength));
        if (at + copyLength > length) pBuffer[at + copyLength] = '\0';
        return copyLength;
    }

    void clear() { getBuffer()[0] = '\0'; }

    /// SafeString::compare (f_80c7a000): ended in its buffer first; 0 for the same string or equal within
    /// cMaximumLength characters, else the sign of the first difference (a string that ends first is the lesser)
    s32 compare(const SafeString& other) {
        terminate();
        const char* pString = cstr();
        const char* pOther = other.cstr();
        if (pString == pOther) return 0;
        for (s32 i = 0; i < cMaximumLength; ++i) {
            const u8 c = static_cast<u8>(pString[i]);
            const u8 otherC = static_cast<u8>(pOther[i]);
            if (c != otherC) return c < otherC ? -1 : 1;
            if (c == '\0') return 0;
        }
        return 0;
    }

protected:
    s32 m_BufferSize;  // +0x08
};

/// sead::FixedSafeString<N>: a BufferedSafeString with its N-byte buffer in the object (at +0xc).
template <s32 N>
class FixedSafeString : public BufferedSafeString {
public:
    FixedSafeString() : BufferedSafeString(m_Buffer, N) {}
    explicit FixedSafeString(const char* pString) : BufferedSafeString(m_Buffer, N) { copy(pString); }
    FixedSafeString(const FixedSafeString& other) : BufferedSafeString(m_Buffer, N) { copy(other.cstr()); }
    FixedSafeString& operator=(const FixedSafeString& other) {
        copy(other.cstr());
        return *this;
    }

private:
    char m_Buffer[N];  // +0x0c
};

}  // namespace sead
