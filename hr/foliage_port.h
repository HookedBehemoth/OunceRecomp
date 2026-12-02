// The foliage dispatches through libs (gsys::FoliageCullContext, libs/include/gsys/gsys_Foliage.h): which program
// variation each dispatch binds, what it binds by name, the unified draw list's group count and the indirect heads.
// The renderer runs the plan in place of hr/foliage.cpp's own choices when the game's state is handed over
// (SceneInputs::FoliageStateInputs dispatch_given). libs runs on host objects at the engine's layouts built from the
// state; every bound object is mapped back to what hr binds for it.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "foliage.h"
#include "scene_inputs.h"

namespace gsys {
struct FoliageSystem;
struct FoliageFluidTexture;
struct FoliageDefaultTextures;
struct SceneDepthResources;
struct TiledCacheSettings;
}  // namespace gsys

namespace hr {

/// The engine singletons libs' foliage code reads (gsys::GetFoliageSystem and the others): set around the libs calls
/// (the plan, the gather draws of hr/foliage_gather_port.cpp)
struct FoliageSingletons {
    const gsys::FoliageSystem* system = nullptr;
    const gsys::FoliageFluidTexture* fluid = nullptr;
    const gsys::FoliageDefaultTextures* defaults = nullptr;
    const gsys::SceneDepthResources* depth = nullptr;
    const gsys::TiledCacheSettings* tiled = nullptr;
};
inline thread_local FoliageSingletons g_foliage_singletons;

struct FoliagePlan {
    struct Bind {
        enum class Kind : uint8_t { Ubo, Storage, Texture } kind = Kind::Ubo;
        std::string name;            // (the program's name; a texture: its sampler's name, `index` its compute location)
        uint32_t index = 0;
        Foliage::Src src = Foliage::Src::None;
        int type = -1;               // (Header / List / Behaviour: the hr placement type)
        std::string buf;             // (Src::Buf: the kBufs name)
        uint64_t guest = 0;          // (the bound object's host address in the plan)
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
    bool unified_run = false;
    Dispatch unified;                    // (cull_grass_cut_dispatch)
    std::vector<Dispatch> impostors[2];  // (cull_dispatch_lists, depth_shadow 0 / 1)
    /// vegetation_mesh_placement (gsys::FoliageCullContext::DispatchMeshPlacement): every group's program, variation,
    /// binds and indirect head, in the engine's order
    std::vector<Dispatch> mesh_dispatches;
    std::vector<std::string> notes;      // (binds whose address the plan does not know)
};

/// Runs libs on the handed-over state (s.dispatch_given) with the options' strides from FoliageShader.sharcb.
/// false: why says (no program table, a program missing)
bool foliage_plan(const SceneInputs::FoliageStateInputs& s, const Sharcb& sharcb, FoliagePlan& out, std::string& why);

}  // namespace hr
