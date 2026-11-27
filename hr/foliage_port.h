// The foliage dispatches through the ports (hr/port/foliage): which program variation each dispatch binds, what it
// binds by name, the unified draw list's group count, and which mesh placement groups run. The renderer runs the plan
// in place of hr/foliage.cpp's own choices when the game's state is handed over (SceneInputs::FoliageStateInputs
// dispatch_given); the binds of the mesh placement groups (the port covers their gates and variations only) stay
// hr/foliage.cpp's tables, checked by name where the port gives them.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "foliage.h"
#include "scene_inputs.h"

namespace hr {

struct FoliagePlan {
    struct Bind {
        enum class Kind : uint8_t { Ubo, Storage, Texture } kind = Kind::Ubo;
        std::string name;            // (the program's name; a texture: empty, `index` its sampler index)
        uint32_t index = 0;
        Foliage::Src src = Foliage::Src::None;
        int type = -1;               // (Header / List / Behaviour: the hr placement type)
        std::string buf;             // (Src::Buf: the kBufs name)
        uint64_t guest = 0;          // (the port's bind address, in the plan's own address space)
    };
    struct Dispatch {
        std::string what;
        const char* program = nullptr;   // (the FoliageShader.sharcb program)
        uint32_t variation = 0;
        std::vector<Bind> binds;
        bool direct = false;
        uint32_t groups = 0;             // (direct: the x groups)
        int list_type = -1;              // (indirect: the draw list's hr type)
        uint32_t list_off = 0;           // (indirect: the record's byte offset)
        std::string indirect_buf;        // (indirect on a hr/foliage.cpp kBufs list instead of a draw list (a mesh temp list))
    };
    /// One mesh placement choice (vegetation_mesh_placement_choices): the hr placement type its grid record or unit
    /// kind is, the STEP, the program, the variation and whether AglOcclusionDepthData is bound
    struct Mesh {
        int type = -1;
        uint32_t step = 0, ft = 0;
        const char* program = nullptr;
        uint32_t variation = 0;
        bool occlusion = false;
        const char* label = nullptr;
    };
    bool unified_run = false;
    Dispatch unified;                    // (cull_grass_cut_dispatch)
    std::vector<Dispatch> impostors[2];  // (cull_dispatch_lists, depth_shadow 0 / 1)
    std::vector<Mesh> mesh;
    /// vegetation_mesh_placement 0x808833e0 whole (hr/port/foliage/mesh_placement.h): every group's program,
    /// variation, binds and indirect head, in the engine's order
    std::vector<Dispatch> mesh_dispatches;
    std::vector<std::string> notes;      // (binds whose address the plan does not know)
};

/// Runs the ports on the handed-over state (s.dispatch_given) with the options' strides from FoliageShader.sharcb.
/// false: why says (no program table, a program missing)
bool foliage_plan(const SceneInputs::FoliageStateInputs& s, const Sharcb& sharcb, FoliagePlan& out, std::string& why);

}  // namespace hr
