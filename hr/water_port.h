// The water-volume list through the port (hr/port/water/water_volume_list: water_volume_view_list_build 0x8034cea0) on
// the main view's handed-over entry state (SceneInputs::water_list_inputs). The engine's list (SceneInputs::water_list)
// and the blocks and table entries it wrote are the check values.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "scene_inputs.h"

namespace hr {

struct WaterPortList {
    std::vector<SceneInputs::WaterItem> items;      // (in list order, as water_list())
    std::vector<std::vector<uint8_t>> blocks;       // (per listed item: its 0x70-byte block)
    std::vector<uint8_t> table;                     // (0x600 bytes: the entries the call wrote, the rest zero)
};

/// Runs the port on `in`. false: why says (the object's pass off, a malformed input)
bool water_port_list(const SceneInputs::WaterListInputs& in, WaterPortList& out, std::string& why);

/// The port's list against the engine's (`engine`: water_list(); the blocks and the listed table entries against
/// in.blocks / in.table when given), through hr::port_check; one line per value. True when every value is equal
bool water_port_check(const SceneInputs::WaterListInputs& in, const std::vector<SceneInputs::WaterItem>* engine, const WaterPortList& port,
                      long long present);

}  // namespace hr
