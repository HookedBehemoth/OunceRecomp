// The programs (libs/src/vk/vk_program.cpp), which nn::gfx::Program holds
#pragma once

#include "nn/gfx/gfx_FixedState.h"
#include "nn/gfx/gfx_Program.h"
#include "nn/types.h"

namespace vk {

/// A program: its stages' code. The renderer copies pStages and reads the code itself later, on its workers: the code and
/// the control sections stay where they are until the program is released
struct Program;
/// Of 0 to 6 stages, else null (a program of no stage can be bound, and draws nothing). One release ends the caller's use of
/// it; what recorded it keeps it as long as it needs. Null may be released
Program* CreateProgram(s32 count, const nn::gfx::ShaderStageCode* pStages);
void ReleaseProgram(Program* pProgram);
/// The program will be drawn with these vertex attributes, by location, into targets that are not integers: what its first
/// such draw needs is made on the workers
void PrepareProgram(Program* pProgram, s32 attributeCount, const nn::gfx::VertexAttribState* pAttributes);

}  // namespace vk
