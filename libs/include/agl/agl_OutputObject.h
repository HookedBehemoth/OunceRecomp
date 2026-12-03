#pragma once

#include "agl/agl_TextureSampling.h"

namespace agl {

struct DrawHolder;
class RenderBuffer;

/// Draws a picture with its colors changed by a table
struct OutputObject {
    u8 unk000[0x230] = {};
    u8 isOn = 0;                           // +0x230
    u8 unk231[0x1c0c - 0x231] = {};
    f32 unk1c0c = 0.0f;
    f32 unk1c10 = 0.0f;
    u8 unk1c14[0x2580 - 0x1c14] = {};
    TextureSamplerData table;              // +0x2580
    u8 unk2678[0x2698 - 0x2678] = {};
    u32 inputCount = 0;                    // +0x2698
    u32 unk269c = 0;
    TextureSamplerData* pInputs = nullptr; // +0x26a0
    u8 unk26a8[0x26d0 - 0x26a8] = {};

    /// The picture, over the whole buffer (f_8354c710)
    void Draw(DrawHolder& holder, u32 index, RenderBuffer& buffer, const RegisteredTextureData& picture);
};
static_assert(NN_OFFSETOF(OutputObject, isOn) == 0x230);
static_assert(NN_OFFSETOF(OutputObject, unk1c0c) == 0x1c0c);
static_assert(NN_OFFSETOF(OutputObject, table) == 0x2580);
static_assert(NN_OFFSETOF(OutputObject, inputCount) == 0x2698);
static_assert(NN_OFFSETOF(OutputObject, pInputs) == 0x26a0);
static_assert(sizeof(OutputObject) == 0x26d0);

}  // namespace agl
