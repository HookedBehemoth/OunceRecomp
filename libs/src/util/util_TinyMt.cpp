#include "nn/util/util_TinyMt.h"

namespace nn::util {
namespace {

constexpr u32 ParamMat1 = 0x8f7011eeu;
constexpr u32 ParamMat2 = 0xfc78ff1fu;
constexpr u32 ParamTemper = 0x3793fdffu;
constexpr u32 InitMultiplier = 1812433253u;
constexpr u32 StateMask = 0x7fffffffu;
constexpr u32 InitLoopCount = 8;
constexpr u32 WarmUpCount = 8;

}  // namespace

void TinyMt::Initialize(u32 seed) {
    m_State[0] = seed;
    m_State[1] = ParamMat1;
    m_State[2] = ParamMat2;
    m_State[3] = ParamTemper;
    for (u32 i = 1; i < InitLoopCount; ++i) {
        const u32 previous = m_State[(i - 1) & 3];
        m_State[i & 3] ^= i + InitMultiplier * (previous ^ (previous >> 30));
    }
    // the all zero state has no period
    if ((m_State[0] & StateMask) == 0 && m_State[1] == 0 && m_State[2] == 0 && m_State[3] == 0) {
        m_State[0] = 'T';
        m_State[1] = 'I';
        m_State[2] = 'N';
        m_State[3] = 'Y';
    }
    for (u32 i = 0; i < WarmUpCount; ++i) NextState();
}

void TinyMt::NextState() {
    u32 x = (m_State[0] & StateMask) ^ m_State[1] ^ m_State[2];
    u32 y = m_State[3];
    x ^= x << 1;
    y ^= (y >> 1) ^ x;
    m_State[0] = m_State[1];
    m_State[1] = m_State[2];
    m_State[2] = x ^ (y << 10);
    m_State[3] = y;
    if ((y & 1) != 0) {
        m_State[1] ^= ParamMat1;
        m_State[2] ^= ParamMat2;
    }
}

u32 TinyMt::GenerateRandomU32() {
    NextState();
    const u32 sum = m_State[0] + (m_State[2] >> 8);
    u32 value = m_State[3] ^ sum;
    if ((sum & 1) != 0) value ^= ParamTemper;
    return value;
}

}  // namespace nn::util
