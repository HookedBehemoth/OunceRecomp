#pragma once

#include "engine/engine_Boundary.h"
#include "agl/agl_DrawContext.h"
#include "gsys/gsys_Env.h"

namespace gsys {

// ---- The objects the environment update calls -------------------------------------------------------------------------

/// A 0x40-byte entry of EnvC10View, copied whole into its block; its words are not known
struct EnvC10Entry {
    u8 unk00[0x40] = {};
};

/// EnvC10View's uniform block
struct EnvC10Block {
    EnvC10Entry entry;
    u32 unk40 = 0;    // +0x40: EnvC10::unk2c
};

/// The whole of [scene+0xc10]
struct EnvC10View : EnvC10 {
    const EnvC10Entry* pEntries = nullptr;    // +0x40
    u8 reserved48[0x10] = {};
    agl::UniformBlock block;          // +0x58
};
static_assert(NN_OFFSETOF(EnvC10View, entryCount) == 0x38);
static_assert(NN_OFFSETOF(EnvC10View, pEntries) == 0x40);
static_assert(NN_OFFSETOF(EnvC10View, block) == 0x58);

/// [scene+0xef8]: the views seen in each of its records
struct EnvEf8 {
    struct View {
        static constexpr u8 Flag_Set = 1u << 0;

        EnvView* pView = nullptr;       // +0x0
        u8 reserved008[0x8a8] = {};
        u8 flags = 0;                   // +0x8b0
        u8 reserved8b1[7] = {};
    };
    struct Record {
        static constexpr u8 Flag_Set = 1u << 0;

        u32 viewCount = 0;              // +0x0
        u8 pad04[4] = {};
        View* pViews = nullptr;         // +0x8
        u8 flags = 0;                   // +0x10
        u8 reserved11[0x30f] = {};
    };

    u8 reserved000[0x180] = {};
    u32 recordCount = 0;                // +0x180
    u8 pad184[4] = {};
    Record* pRecords = nullptr;         // +0x188
};
static_assert(NN_OFFSETOF(EnvEf8::View, flags) == 0x8b0);
static_assert(sizeof(EnvEf8::View) == 0x8b8);
static_assert(NN_OFFSETOF(EnvEf8::Record, flags) == 0x10);
static_assert(sizeof(EnvEf8::Record) == 0x320);
static_assert(NN_OFFSETOF(EnvEf8, pRecords) == 0x188);

/// The tone curve's block (a record of EnvCa8View)
struct EnvToneCurveBlock {
    f32 highlightsContrast = 0.0f;   // +0x00: EnvCa8View's, as the next four
    f32 shadowContrast = 0.0f;       // +0x04
    f32 highlightsThreshold = 0.0f;  // +0x08
    f32 shadowThreshold = 0.0f;      // +0x0c
    f32 detailStrength = 0.0f;       // +0x10
    f32 minLog2 = 0.0f;              // +0x14
    f32 maxLog2 = 0.0f;              // +0x18
    f32 rangeLog2 = 0.0f;            // +0x1c
    f32 inverseRangeLog2 = 0.0f;     // +0x20
    f32 middleGrayLog2 = 0.0f;       // +0x24: with the bias
    f32 adaptationRangeMin = 0.0f;   // +0x28: EnvCa8View's
    f32 adaptationRangeMax = 0.0f;   // +0x2c: EnvCa8View's
    f32 adaptationMarginMin = 0.0f;  // +0x30: a margin above the least, at most 0
    f32 adaptationMarginMax = 0.0f;  // +0x34: a margin below the most, at least 0
};
static_assert(sizeof(EnvToneCurveBlock) == 0x38);

/// The whole of a record of [scene+0xca8]
struct EnvCa8ViewRecord {
    agl::UniformBlock exposureBlock;     // +0x0: 2^unk380
    agl::UniformBlock toneCurveBlock;    // +0x88
    u8 reserved110[0x270] = {};
    f32 unk380 = 0.0f;                   // +0x380: EnvCa8Record's
    u8 reserved384[4] = {};
};
static_assert(NN_OFFSETOF(EnvCa8ViewRecord, toneCurveBlock) == 0x88);
static_assert(NN_OFFSETOF(EnvCa8ViewRecord, unk380) == 0x380);
static_assert(sizeof(EnvCa8ViewRecord) == sizeof(EnvCa8Record));

/// The whole of [scene+0xca8]: the tone mapping's object. Its values are in the order of its parameter class's field
/// visitor (f_834f3a30: HighlightsContrast, ShadowContrast, HighlightsThreshold, ...)
struct EnvCa8View : EnvCa8 {
    static constexpr u8 Flags_On = 1;    // (the whole byte: no other bit set)

    u8 reserved1e9[0x1f] = {};
    f32 highlightsContrast = 0.0f;       // +0x208
    u8 reserved20c[0x1c] = {};
    f32 shadowContrast = 0.0f;           // +0x228
    u8 reserved22c[0x1c] = {};
    f32 highlightsThreshold = 0.0f;      // +0x248
    u8 reserved24c[0x1c] = {};
    f32 shadowThreshold = 0.0f;          // +0x268
    u8 reserved26c[0x1c] = {};
    f32 middleGrayBiasExp = 0.0f;        // +0x288
    u8 reserved28c[0x1c] = {};
    f32 detailStrength = 0.0f;           // +0x2a8
    u8 reserved2ac[0x1c] = {};
    f32 adaptationRangeMin = 0.0f;       // +0x2c8: AdaptationRangeExp
    f32 adaptationRangeMax = 0.0f;       // +0x2cc
    u8 reserved2d0[0x58] = {};
    f32 bilateralEdgeKernel = 0.0f;      // +0x328: BilateralEdgeKernel: a slice's height, in stops
    u8 reserved32c[0x1c] = {};
    u32 bilateralSlice = 0;              // +0x348: BilateralSlice: their number
    u8 reserved34c[4] = {};
};
static_assert(NN_OFFSETOF(EnvCa8View, highlightsContrast) == 0x208);
static_assert(NN_OFFSETOF(EnvCa8View, adaptationRangeMin) == 0x2c8);
static_assert(NN_OFFSETOF(EnvCa8View, bilateralEdgeKernel) == 0x328);
static_assert(NN_OFFSETOF(EnvCa8View, bilateralSlice) == 0x348);

/// f_80493950: the record's exposure and tone curve blocks of one view (EnvCa8::Update)
GUEST_REPLACE(blocks_tone_curve) void UpdateToneCurve(EnvCa8View& object, u32 viewIndex);

}  // namespace gsys
