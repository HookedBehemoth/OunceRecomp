// scene_env_procedural_update 0x80494700 on hr, every present (takeover N3): the update's inputs as the engine holds
// them at the call of phase 0 for the main view (EB_ENV_UPDATE_IN, hrhost/engine_blocks.h; games/oot/patches/model_mirror.c
// mirror_env_* / mirror_eu_*) rebuilt into an EnvHandover (hr/scene_inputs.h): host copies of the objects the update
// follows, each pointer field it follows relocated to the copy of its object (libs' structs, libs/include/gsys/gsys_Env.h,
// by named field), the pointers phase 0 does not follow cleared, and the engine's results of the calls libs declares in
// the handover's maps. BlankScene::environment runs libs gsys::UpdateSceneEnv on it and checks the item against engine
// block 6 of the same present.
#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>

#include "scene_inputs.h"

namespace hr {

/// The handover of the block (present: the present it was sent with); null (why) when the block is malformed or an
/// object the update follows was not handed over
std::shared_ptr<EnvHandover> env_handover_from_block(const uint8_t* block, size_t size, long long present, std::string& why);

}  // namespace hr
