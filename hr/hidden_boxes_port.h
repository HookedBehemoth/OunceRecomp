// The precomputed culling on libs (game::PrecomputedCulling): the boxes the camera and the player are in, and the
// placements that every one of these boxes hides. The stage's box file and the boxes' lists are read from the romfs.
#pragma once

#include <array>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "romfs.h"

namespace hr {

class HiddenBoxes {
public:
    /// How many boxes and lists the engine keeps
    struct Capacities {
        int candidates = 64, active = 64, kept = 64, entries = 64;
        bool operator==(const Capacities&) const = default;
    };

    HiddenBoxes();
    ~HiddenBoxes();
    /// Takes a stage's box file. False: the stage has none, or it cannot be read; nothing is hidden then
    bool start(const Romfs& romfs, const std::string& stage, const Capacities& capacities);
    /// One update: the positions in the engine's order (the eye first), at most 10. Loads the lists that are asked for
    void step(const std::vector<std::array<float, 3>>& positions, bool event_running);
    bool hidden(uint64_t hash) const;
    /// True when every active box's list is loaded and there is one
    bool on() const;

    /// Every placement that is hidden now
    std::vector<uint64_t> hidden_placements() const;
    std::vector<uint64_t> active_boxes() const;
    struct List {
        uint64_t box = 0;
        uint32_t count = 0;
        bool active = false, loaded = false;
    };
    std::vector<List> lists() const;
    std::vector<std::string> notes;

private:
    struct State;
    std::unique_ptr<State> state_;
};

}  // namespace hr
