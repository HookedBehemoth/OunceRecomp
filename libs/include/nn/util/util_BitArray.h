#pragma once

#include "nn/types.h"
#include "nn/util/util_BitUtil.h"

namespace nn::util {

class BitArray {
public:
    static constexpr usize BitsPerWord = 32;

    BitArray() : m_pWords(nullptr), m_BitCount(0) {}
    BitArray(u32* pWords, usize bitCount) : m_pWords(pWords), m_BitCount(bitCount) {}

    void Reset(u32* pWords, usize bitCount) {
        m_pWords = pWords;
        m_BitCount = bitCount;
    }

    usize GetBitCount() const { return m_BitCount; }
    usize GetWordCount() const { return DivideUp(m_BitCount, BitsPerWord); }

    bool Test(usize index) const {
        return (m_pWords[index / BitsPerWord] & (1u << (index % BitsPerWord))) != 0;
    }

    void Set(usize index) {
        m_pWords[index / BitsPerWord] |= (1u << (index % BitsPerWord));
    }

    void Reset(usize index) {
        m_pWords[index / BitsPerWord] &= ~(1u << (index % BitsPerWord));
    }

    void Clear() {
        const usize words = GetWordCount();
        for (usize i = 0; i < words; ++i) {
            m_pWords[i] = 0;
        }
    }

    u32 GetWord(usize wordIndex) const { return m_pWords[wordIndex]; }
    void SetWord(usize wordIndex, u32 value) { m_pWords[wordIndex] = value; }
    void OrWord(usize wordIndex, u32 mask) { m_pWords[wordIndex] |= mask; }

    u32* Data() { return m_pWords; }
    const u32* Data() const { return m_pWords; }

private:
    u32* m_pWords;
    usize m_BitCount;
};

}  // namespace nn::util
