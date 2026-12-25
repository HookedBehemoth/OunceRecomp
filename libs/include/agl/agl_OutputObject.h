#pragma once

#include "engine/engine_Boundary.h"
#include "agl/agl_Draw.h"
#include "agl/agl_RenderTarget.h"
#include "agl/agl_TextureSampling.h"
#include "nn/util/util_EnumFlags.h"
#include "nn/util/util_MathTypes.h"
#include "sead/sead_Curve.h"

namespace agl {

struct DrawHolder;

/// OutputObject::flags
enum class OutputObjectFlag : u32 {
    None = 0,
    Changed = 1u << 1,   // the table is drawn again
    IsMade = 1u << 2,
};
NN_UTIL_ENUM_FLAGS(OutputObjectFlag)

/// Draws a picture with its colors changed by a table
struct OutputObject {
    static constexpr s32 LayerCount = 12;
    static constexpr s32 ValueCount = 40;
    static constexpr s32 CurveSetCount = 4;
    static constexpr s32 TargetCount = 8;
    static constexpr s32 None = -1;

    enum LayerType : u32 {
        LayerType_Curves = 6,       // colors by four curves
        LayerType_ColorGroups = 7,  // one value, then up to 3 groups of 3
        LayerType_RangeGroups = 8,  // up to 6 groups of 2
        LayerType_OneValue = 9,     // as the types before 6
    };
    struct LayerSlot {
        u8 reserved00[0x18] = {};
        s32 layer = 0;              // +0x18: None: the slot is free
        u32 reserved1c = 0;
    };
    /// A change of the colors
    struct Layer {
        static constexpr u8 Flag_HasGroups = 1u << 0;   // bit 1 + i: group i is used

        u8 reserved00[0x70] = {};
        u32 type = 0;               // +0x70: LayerType
        u8 reserved74[0x90 - 0x74] = {};
        s32 first = 0;              // +0x90: its first value, or its set of curves; None: the layer is off
        u32 reserved94 = 0;
        u8 flags = 0;               // +0x98: Flag_*
        u8 reserved99[7] = {};
    };
    struct Value {
        u8 reserved00[0x18] = {};
        nn::util::Float4 value{};   // +0x18
    };
    struct CurveSet {
        u8 reserved00[0x18] = {};
        sead::Curve curves[4];      // +0x18
        u8 reserved78[0x280 - 0x78] = {};
    };

    u8 reserved000[0x230] = {};
    u8 isOn = 0;                           // +0x230
    u8 reserved231[0x258 - 0x231] = {};
    LayerSlot slots[LayerCount];           // +0x258: in the order the layers are put on
    Layer layers[LayerCount];              // +0x3d8
    Value values[ValueCount];              // +0xb58
    CurveSet curveSets[CurveSetCount];     // +0x1198
    u8 reserved1b98[0x1c0c - 0x1b98] = {};
    f32 tableCoordScale = 0.0f;            // +0x1c0c: 1 - 1 / the table's size
    f32 tableCoordOffset = 0.0f;           // +0x1c10: 0.5 / the size: a colour of 0..1 to its texels' centers
    u32 reserved1c14 = 0;
    RenderBuffer buffer;                   // +0x1c18: the table's
    TargetData targets[TargetCount];       // +0x1c80: eight slices of the table
    TextureData tableTexture;    // +0x24c0
    TextureSamplerData table;              // +0x2580
    u8 reserved2678[0x2698 - 0x2678] = {};
    u32 inputCount = 0;                    // +0x2698
    u32 reserved269c = 0;
    TextureSamplerData* pInputs = nullptr; // +0x26a0
    u64 reserved26a8 = 0;
    OutputObjectFlag flags = OutputObjectFlag::None;                         // +0x26b0: Flag_*
    u8 reserved26b4[0x26d0 - 0x26b4] = {};

    /// Draws the table when a layer changed (output_object_begin)
    GUEST_REPLACE(output_object_begin) void DrawTable(DrawHolder& holder);

    /// The picture, over the whole buffer (f_8354c710)
    void Draw(DrawHolder& holder, u32 index, RenderBuffer& buffer, const TextureData& picture);
};
static_assert(NN_OFFSETOF(OutputObject, isOn) == 0x230);
static_assert(sizeof(OutputObject::LayerSlot) == 0x20);
static_assert(sizeof(OutputObject::Layer) == 0xa0);
static_assert(sizeof(OutputObject::Value) == 0x28);
static_assert(sizeof(OutputObject::CurveSet) == 0x280);
static_assert(NN_OFFSETOF(OutputObject::CurveSet, curves) == 0x18);
static_assert(NN_OFFSETOF(OutputObject::Layer, type) == 0x70);
static_assert(NN_OFFSETOF(OutputObject::Layer, first) == 0x90);
static_assert(NN_OFFSETOF(OutputObject::Layer, flags) == 0x98);
static_assert(NN_OFFSETOF(OutputObject, slots) == 0x258);
static_assert(NN_OFFSETOF(OutputObject, layers) == 0x3d8);
static_assert(NN_OFFSETOF(OutputObject, values) == 0xb58);
static_assert(NN_OFFSETOF(OutputObject, curveSets) == 0x1198);
static_assert(NN_OFFSETOF(OutputObject, buffer) == 0x1c18);
static_assert(NN_OFFSETOF(OutputObject, targets) == 0x1c80);
static_assert(NN_OFFSETOF(OutputObject, tableTexture) == 0x24c0);
static_assert(NN_OFFSETOF(OutputObject, flags) == 0x26b0);
static_assert(NN_OFFSETOF(OutputObject, tableCoordScale) == 0x1c0c);
static_assert(NN_OFFSETOF(OutputObject, table) == 0x2580);
static_assert(NN_OFFSETOF(OutputObject, inputCount) == 0x2698);
static_assert(NN_OFFSETOF(OutputObject, pInputs) == 0x26a0);
static_assert(sizeof(OutputObject) == 0x26d0);

}  // namespace agl
