// The foliage UboCtx through libs (gsys::FoliageCullContext::UpdateCtxBlocks, libs/src/gsys/gsys_Foliage.cpp):
// vegetation_ctx_update 0x80587c80 run on host objects at the engine's layouts built from its entry state as
// model_mirror.c mirror_foliage_ctx_inputs takes it (engine block 0x23400 | view, struct fol_ctx_in in
// hrhost/engine_blocks.h, with the bytes after it). libs writes the view's UboCtx copies (and UboBindless, which hr builds
// from its own buffers' addresses: written here to a scratch copy); the copies' bytes are the result.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace agl::utl {
struct ParameterTypeId;
}

namespace hr {

/// agl::utl::CastParameterObject (hr/scene_inputs.cpp defines it) while foliage_ctx_port_run runs libs: the run's casts
inline thread_local const void* (*g_foliage_ctx_cast)(const void* pObject, const agl::utl::ParameterTypeId& type) = nullptr;

struct FoliageCtxPort {
    std::vector<std::vector<uint8_t>> copies;   // (the view's UboCtx copies as libs wrote them, in copy order)
    std::vector<std::string> incomplete;        // (inputs the update reached that the block does not hold)
};

/// false (why set): the block is short or malformed
bool foliage_ctx_port_run(const std::vector<uint8_t>& block, FoliageCtxPort& out, std::string& why);

}  // namespace hr
