#pragma once

#include <algorithm>
#include <cstdarg>
#include <cstdio>
#include <cstring>

#include "nn/types.h"

namespace sead {

/// sead::SafeString: a pointer to a NUL-terminated string. The layout is the engine's from +0x8 on (+0x0 holds this
/// class's virtual table pointer, as the engine's object holds sead's).
class SafeString {
public:
    SafeString() : m_pStringTop(&cNullChar) {}
    explicit SafeString(const char* pString) : m_pStringTop(pString) {}
    virtual ~SafeString() = default;

    const char* cstr() const { return m_pStringTop; }
    s32 calcLength() const { return static_cast<s32>(std::strlen(m_pStringTop)); }
    bool isEqual(const SafeString& other) const { return std::strcmp(m_pStringTop, other.m_pStringTop) == 0; }
    bool isEmpty() const { return m_pStringTop[0] == '\0'; }

protected:
    static constexpr char cNullChar = '\0';

    const char* m_pStringTop;  // +0x08
};

/// sead::BufferedSafeString: a SafeString over a buffer of known size that it writes.
class BufferedSafeString : public SafeString {
public:
    BufferedSafeString(char* pBuffer, s32 bufferSize) : SafeString(pBuffer), m_BufferSize(bufferSize) {
        pBuffer[0] = '\0';
    }

    char* getBuffer() const { return const_cast<char*>(m_pStringTop); }
    s32 getBufferSize() const { return m_BufferSize; }

    /// Copies the string, cut to the buffer; returns the length written.
    s32 copy(const char* pString) {
        char* pBuffer = getBuffer();
        const usize length = std::min(std::strlen(pString), static_cast<usize>(m_BufferSize - 1));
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

    void clear() { getBuffer()[0] = '\0'; }

protected:
    s32 m_BufferSize;  // +0x10
};

/// sead::FixedSafeString<N>: a BufferedSafeString with its N-byte buffer in the object (at +0x14).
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
    char m_Buffer[N];  // +0x14
};

}  // namespace sead
