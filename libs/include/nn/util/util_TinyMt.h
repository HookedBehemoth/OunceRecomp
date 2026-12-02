#pragma once

#include "nn/types.h"

namespace nn::util {

/// The SDK's TinyMT generator (TinyMT32 with its standard parameters)
class TinyMt {
public:
    void Initialize(u32 seed);
    u32 GenerateRandomU32();

private:
    void NextState();

    u32 m_State[4] = {};
};
static_assert(sizeof(TinyMt) == 0x10);

}  // namespace nn::util
