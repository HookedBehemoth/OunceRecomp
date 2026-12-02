// The weather and time environment on hr: gsys::WorldEnv::Update (libs/src/gsys/gsys_WorldEnv*.cpp), each frame on what
// the game handed over (EB_WORLD_ENV_IN, hrhost/engine_blocks.h): the frame's input, request and parameters, and the
// palettes' values. hr keeps its own WorldEnv between the frames; only the words the game changed between two updates
// are taken from it again. The engine's WorldEnv after its update is a check value.
#pragma once

#include <cstddef>
#include <cstdint>

namespace hr {

struct MirrorEnv;
struct EnvHandover;

/// Runs a frame's update and puts its environment into env, which holds the engine's (checked against it); false: the
/// block is malformed or lacks an object (logged)
bool world_env_port_frame(const uint8_t* block, size_t size, long long present, MirrorEnv& env);

/// gsys::WorldEnv::Apply of hr's environment on hr's copy of the scene (the newest update before its present): what the
/// palettes give of the sky, the fog, the main light, the exposure, the shadows and the view's weather words. The engine's
/// words there before are check values. false: no update was run
bool world_env_port_apply(EnvHandover& handover);

}  // namespace hr
