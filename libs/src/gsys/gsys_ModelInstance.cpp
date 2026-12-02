#include <new>

#include "gsys/gsys_ModelItems.h"

namespace gsys {

namespace {

constexpr u16 NewInstanceFlags = 0x43;   // (meaning unknown)
constexpr u16 NewInstanceUnk88 = 8;      // bits 2..3 the block copies: 2
constexpr u32 AllViewsMask = 0xffffffff;

}  // namespace

void ConstructModelInstance(ModelInstance* pInstance) {
    ModelInstance& instance = *new (pInstance) ModelInstance;
    instance.matrix = {{{1.0f, 0.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 1.0f, 0.0f}}};
    instance.scale = {1.0f, 1.0f, 1.0f};
    instance.viewMask = AllViewsMask;
    instance.flags = NewInstanceFlags;
    instance.unk88 = NewInstanceUnk88;
}

}  // namespace gsys
