#pragma once

#include "nn/util/util_MathTypes.h"
#include "nn/vfx/vfx_EmitterBuffer.h"

namespace nn::vfx {

/// The emitter's uniform block
struct EmitterBlockData {
    nn::util::MatrixColumnMajor4x3f worldMatrix{};           // the set's matrix times the local one
    nn::util::MatrixColumnMajor4x3f setMatrix{};
    nn::util::MatrixColumnMajor4x3f setUnitMatrix{};         // without scale
    nn::util::MatrixColumnMajor4x3f localMatrix{};
    nn::util::MatrixColumnMajor4x3f localUnitMatrix{};       // without scale
    nn::util::Float3 setAxisLengths{};                       // +0x140
    f32 timeSinceCopy = 0.0f;
    nn::util::Float3 emitterScale{};
    f32 computeEmitCount = 0.0f;
    nn::util::Float3 setScale{};
    f32 computeCounterE0 = 0.0f;
    nn::util::Float4 color{};                                // +0x170
    nn::util::Float4 reserved180{1.0f, 1.0f, 1.0f, 1.0f};
    nn::util::Float4 reserved190{1.0f, 1.0f, 1.0f, 1.0f};
    f32 fadeValue = 1.0f;                                    // +0x1a0
    f32 fadeScale = 1.0f;
    f32 reserved1a8[2] = {};
    nn::util::Float3 vector330{};                            // +0x1b0: the set's
    f32 reserved1bc = 0.0f;
    nn::util::Float3 wind{};
    f32 reserved1cc = 0.0f;
};
static_assert(NN_OFFSETOF(EmitterBlockData, setAxisLengths) == 0x140);
static_assert(NN_OFFSETOF(EmitterBlockData, color) == 0x170);
static_assert(NN_OFFSETOF(EmitterBlockData, fadeValue) == 0x1a0);
static_assert(NN_OFFSETOF(EmitterBlockData, vector330) == 0x1b0);
static_assert(sizeof(EmitterBlockData) == EmitterBlock::BlockSize);

}  // namespace nn::vfx
