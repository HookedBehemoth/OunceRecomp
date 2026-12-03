// What is drawn into the half color before and after the water ("Ext::BeforeWater", pass_water_depth_copy).
#pragma once

#include "agl/agl_DrawHolder.h"
#include "gsys/gsys_ColorCopy.h"
#include "gsys/gsys_RenderPipeline.h"

namespace gsys {

struct BeforeWaterEvent {
    enum Step : u32 { Step_Draw = 0, Step_Free = 1 };

    agl::DrawHolder* pHolder = nullptr;
    RenderPipeline* pPipeline = nullptr;   // +0x08
    RmViewRecord* pView = nullptr;         // +0x10
    u32 step = 0;                          // +0x18: Step_*
    u32 phase = 0;                         // +0x1c: 0: before the water, 1: after it
};
static_assert(NN_OFFSETOF(BeforeWaterEvent, phase) == 0x1c);

void DrawBeforeWater(ColorCopyPass& pass, const BeforeWaterEvent& event);

}  // namespace gsys
