// hr drawing what the model mirror holds (docs/graphics/injection.md "B1 stage 1", step 3), in the game's process:
// the models the mirror learns of are loaded on hr's own worker as they come; at debug.dump's frame the worker draws
// the shown models at bind pose, from the calls' worlds and instances and the handed-over camera, with hr's own
// passes, into hr's own targets, and writes them beside the game's dump for the verifier.
#pragma once

#include <cstdint>
#include <string>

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
/// Draws the mirror's draw set now (on the worker; returns at once): out_dir receives nld.bin (bloom/), draws.tsv and
/// a summary line in the log
void mirror_draw_frame(const std::string& out_dir, int64_t present);

}  // namespace hrhost
