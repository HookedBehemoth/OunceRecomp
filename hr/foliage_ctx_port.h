// The foliage UboCtx on the port (hr/port/foliage/ctx_update.cpp): vegetation_ctx_update 0x80587c80 run on its entry
// state as model_mirror.c mirror_foliage_ctx_inputs takes it (engine block 0x23400 | view, struct fol_ctx_in in
// hrhost/engine_blocks.h, with the bytes after it). The port writes the view's UboCtx copies (and UboBindless, which
// hr builds from its own buffers' addresses: not mapped here); the copies' bytes are the result.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace hr {

struct FoliageCtxPort {
    std::vector<std::vector<uint8_t>> copies;   // (the view's UboCtx copies as the port wrote them, in copy order)
    std::vector<std::string> incomplete;        // (inputs the port reached that the block does not hold)
};

/// false (why set): the block is short or malformed
bool foliage_ctx_port_run(const std::vector<uint8_t>& block, FoliageCtxPort& out, std::string& why);

}  // namespace hr
