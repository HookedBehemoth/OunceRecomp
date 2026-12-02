// hr drawing what the model mirror holds (docs/graphics/injection.md "B1 stage 1", step 3), in the game's process:
// the models the mirror learns of are loaded on hr's own worker as they come; at debug.dump's frame the worker draws
// the shown models at bind pose, from the calls' worlds and instances and the handed-over camera, with hr's own
// passes, into hr's own targets, and writes them beside the game's dump for the verifier.
#pragma once

#include <cstdint>
#include <string>

#include "hr_host.h"

namespace hr {
class Assets;
class Device;
class Mirror;
}  // namespace hr

namespace hrhost {

/// Starts the worker (once hr's device and assets are up). log: one line to the run's log
bool mirror_draw_start(hr::Device& dev, hr::Assets& assets, hr::Mirror& mirror, void (*log)(const char*), std::string& error);
/// A model the mirror named: its resources are looked up or loaded on the worker (any thread; returns at once)
void mirror_draw_model(const std::string& name);
/// The run's end after the compare report (hr_host_args::quit; null: the run goes on)
void mirror_draw_set_quit(void (*quit)(int));
/// Draws the mirror's draw set now (on the worker; returns at once): out_dir receives nld.bin (bloom/), draws.tsv and
/// a summary line in the log
void mirror_draw_frame(const std::string& out_dir, int64_t present);

// ---- the comparator (work/handover/compare.md; hr/compare.h): at a selected present, hr's frame is kept in memory (its
// targets and its trace) and compared with the game's targets in pass order once both are complete; the log gets one line
// per target up to the first divergence; only then are files written: <out>/compare_<present>/ report.txt and the
// diverging pair (game_<name>.cmp, hr_<name>.cmp; hrhost/cmp_check reads them)
/// present -1: off; every > 0: also each every-th present after it; out_dir: where the diverging pair goes (empty: the
/// hr frame's out_dir)
void mirror_draw_cmp_config(int64_t present, int64_t every, const std::string& out_dir);
/// One game target (any thread; copied)
void mirror_draw_cmp_game_target(const hr_cmp_target* t);
/// The game's targets of `present` are complete
void mirror_draw_cmp_game_done(int64_t present);

/// The precomputed culling's inputs of the game's last finished update and what came of it. False: none yet
bool mirror_hidden_boxes(hr_host_hidden_boxes& in, hr_host_hidden_boxes_result& r);

}  // namespace hrhost
