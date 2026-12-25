#pragma once

#include "nn/types.h"
#include "nn/util/util_EnumFlags.h"

namespace agl {

/// A render pass's word: how its draws bind state and which job mask bits they take (gsys::RenderPassKey::passFlags,
/// the job context's and the draw context's passWord; the job adds ReverseDepth from the view). The Unk bits are read
/// where their effect's meaning is not known yet
enum class PassWord : u64 {
    None = 0,
    RegisterQueue = 1ull << 0,      // the key's queue gets its item mask in the registered mask
    KeepClassMask = 1ull << 1,      // the job context's stateClassMask is not taken from the key's registered mask
    DepthWrite = 1ull << 2,
    NoDepthWrite = 1ull << 3,
    DepthClamp = 1ull << 4,
    NoDepthTest = 1ull << 5,        // depth func Always, no depth write
    ReverseDepth = 1ull << 6,       // Gequal / Greater (the view's ProjectionSign)
    NoColorWrite = 1ull << 7,
    ColorWrite = 1ull << 8,         // colour written whatever the pass byte says
    AlphaWrite = 1ull << 9,
    NoChannelWrite = 1ull << 11,
    BlendAlpha = 1ull << 12,        // the key's blend targets: (SrcAlpha, OneMinusSrcAlpha)
    BlendMultiply = 1ull << 13,     // (DstColor, Zero)
    BlendAdd = 1ull << 14,          // (One, One)
    BlendConstant = 1ull << 15,     // (ConstantColor, OneMinusConstantAlpha) with the key's colour
    BlendAlphaSourceZero = 1ull << 16,   // alpha blending: target 0's source alpha factor Zero; the material's blend not taken
    BlendMask = 0x1f000,
    NoStateWrites = 1ull << 17,     // the state binds write nothing to the command buffer
    NoBlendClass = 1ull << 18,      // the state class's blend bit not taken
    PassGroupUnk8 = 1ull << 19,     // JobContext::passGroupBits 8
    ContextUnk200 = 1ull << 20,     // JobContext::flags 0x200
    PassGroupSelect1 = 1ull << 21,  // the pass group's selector 1 (0x10) whatever the pass says
    PassGroupUnk4 = 1ull << 22,     // JobContext::passGroupBits 4
    JobMaskQueue = 1ull << 23,      // the job mask's queue bit for a mask queue
    JobMaskSel40 = 1ull << 24,      // with the pass's mask select: JobMask::kSel40, JobContextFlag::CountFirst
    JobMaskSel20 = 1ull << 25,
    JobMaskSel80 = 1ull << 26,      // with the pass's mask select 80
    Unk28 = 1ull << 28,             // the view's ViewCameraViewFlag::Unk4 not taken; the terrain's mask cache not searched
    OccluderOnly = 1ull << 29,      // the draws' submesh paths only the occluder's
    ClaimsFirstView = 1ull << 30,   // the draws' kGateA path; the pass's first view taken when it has none
    MarksFirstView = 1ull << 31,    // on the pass's first view: JobMask::kFirstView; the markedRecordMask the key's
    NoContextUnk7c = 1ull << 32,    // JobContext::flags without 0x7c
    Unk33 = 1ull << 33,             // JobMask::kPassBit33
};
NN_UTIL_ENUM_FLAGS(PassWord)

}  // namespace agl
