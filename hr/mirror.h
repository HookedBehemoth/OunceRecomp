// The model mirror (docs/graphics/injection.md "B1 stage 1: the model mirror"): hr's own record of the models game logic
// has created, which of them are shown, and the state game logic handed them for the current frame. A host feeds it
// from the seam where game logic meets the graphics engine (the game's model groups and ModelUnits); hr then decides
// everything below that (culling, LOD, lists, blocks, passes) itself. The mirror holds plain values only: the ids are
// the host's opaque handles (in the game, the objects' guest addresses), and nothing here reads the host's memory.
//
// Thread safety: every member may be called from any thread. Lifetime events arrive on the game's loader and actor
// threads; a frame's state arrives between frame_begin and frame_end on the thread that takes the snapshot.
#pragma once

#include <cstdint>
#include <map>
#include <mutex>
#include <string>
#include <vector>

namespace hr {

/// One placement of a mirrored model in the frame: its world 3x4 (rows; translation at [3], [7], [11]), scale included
struct MirrorPlacement {
    float world[12] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0};
};

/// A model (the game's ModelUnit) as the frame's state left it
struct MirrorModel {
    uint64_t id = 0;            // (the host's handle)
    uint64_t group = 0;         // (the group whose node holds it; 0: none seen)
    std::string name;           // (the model resource's name; "" when the host could not name it)
    uint64_t impl = 0;          // (which implementation of the model interface the host made it with: its class id)
    uint32_t node = 0;          // (its index in the group's nodes)
    uint16_t parent = 0xffff;   // (the parent node's index; 0xffff: a root of the group)
    uint16_t parent_bone = 0xffff;
    uint8_t node_flags = 0;     // (the group's per-node flags, as the host reads them)
    int32_t scene_id = -1;      // (the scene the model says it is in; -1: none)
    uint32_t shape_bits[4] = {~0u, ~0u, ~0u, ~0u};   // (shape visibility, shapes 0..127, as game logic set it)
    uint32_t bone_bits = ~0u;                         // (bone visibility, bones 0..31)
    bool placed_by_group = false;   // (the group hands it its matrix: world below is the group's matrix x scale)
    bool instanced = false;     // (it draws at instances, not at world)
    MirrorPlacement world;      // (when placed_by_group and not instanced)
    std::vector<MirrorPlacement> instances;   // (the live instances, when instanced)
    uint32_t instance_slots = 0;              // (the instance set's size, live or not)
};

/// A frame's state of one shown group, as the host read it at its snapshot point
struct MirrorGroupState {
    uint64_t id = 0, scene = 0;
    float world[12] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0};
    float scale[3] = {1, 1, 1};
    bool custom_placement = false;   // (the group places its nodes itself: its world is not theirs)
    std::vector<MirrorModel> models;
};

class Mirror {
public:
    // ---- lifetime (any thread)
    void model_created(uint64_t model);                        // (a model was initialised from a resource)
    void model_destroyed(uint64_t model);
    void model_grouped(uint64_t group, uint64_t model, bool owned, const char* name, uint64_t impl);
    void group_shown(uint64_t group, uint64_t scene);          // (scene 0: hidden)
    void group_destroyed(uint64_t group);
    /// The groups now shown (in a scene), for the host's snapshot
    std::vector<uint64_t> shown_groups() const;

    // ---- the frame's state (one thread, between begin and end)
    void frame_begin(int64_t frame);
    void group_state(MirrorGroupState&& g);
    void frame_end();

    /// The last complete frame's models, one line each, then a summary, to `line`
    void dump(void (*line)(const char*)) const;

    struct Counts {
        uint64_t created = 0, destroyed = 0, grouped = 0, shown = 0, hidden = 0, groups_destroyed = 0;
        uint64_t live_models = 0, live_groups = 0, shown_groups = 0;
    };
    Counts counts() const;

private:
    struct Model {
        uint64_t group = 0;
        std::string name;
        uint64_t impl = 0;
        bool owned = false;
    };
    struct Group {
        uint64_t scene = 0;
        std::vector<uint64_t> models;   // (in the order they were grouped)
    };
    mutable std::mutex lock_;
    std::map<uint64_t, Model> models_;
    std::map<uint64_t, Group> groups_;
    Counts counts_;
    int64_t frame_ = -1, last_frame_ = -1;
    std::vector<MirrorGroupState> building_, last_;
};

}  // namespace hr
