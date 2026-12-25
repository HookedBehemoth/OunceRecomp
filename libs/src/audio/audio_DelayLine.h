#pragma once

#include <algorithm>
#include <vector>

#include "nn/types.h"

namespace nn::audio::detail {

/// A line of samples that comes round after a length of up to its capacity
template <typename T>
class DelayLine {
public:
    explicit DelayLine(int capacity = 0) : m_Samples(static_cast<size_t>(std::max(capacity, 1))), m_Length(static_cast<int>(m_Samples.size())) {}

    /// From its first sample on, which keep what they hold
    void SetLength(int length) { m_Length = std::clamp(length, 1, GetCapacity()), m_At = 0; }
    int GetLength() const { return m_Length; }
    int GetCapacity() const { return static_cast<int>(m_Samples.size()); }
    void Clear() { std::fill(m_Samples.begin(), m_Samples.end(), T{}), m_At = 0; }

    /// The oldest, which the next Write replaces
    T Read() const { return m_Samples[static_cast<size_t>(m_At)]; }
    void Write(T sample) {
        m_Samples[static_cast<size_t>(m_At)] = sample;
        if (++m_At >= m_Length) m_At = 0;
    }
    /// The one that was written so many before the next, 1 to its length
    T ReadBack(int samples) const {
        const int at = m_At - samples;
        return m_Samples[static_cast<size_t>(at < 0 ? at + m_Length : at)];
    }

private:
    std::vector<T> m_Samples;
    int m_Length, m_At = 0;
};

}  // namespace nn::audio::detail
