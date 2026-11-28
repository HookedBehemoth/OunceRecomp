// cull_cpu_shapes (0x8009bb80) run on its port (hr/port/render/cull_cpu_shapes.h) from the handed-over guest objects
// (engine block 0x22100, hr/guest_objects.h: the objects as at the call's entry), checked with hr::port_check against
// the engine's own results.
#pragma once
#include <array>
#include <map>
#include <string>
#include <vector>

#include <vector>

#include "guest_objects.h"
#include "port/cull/occluder_sphere.h"
#include "port/render/cull_cpu_shapes_types.h"
#include "port/render/occlusion_gated_draw_types.h"
#include "renderer.h"
#include "scene_inputs.h"

namespace hr {

/// (b1) Region A, cull_cpu_shapes_prepare, per kCcsCall record: the model, its pass bits and material set, the first
/// view and the context built from the guest ranges; the pass bits' rebuild (ShapePassFlag::kRebuild) runs
/// model_shape_pass_bits_build's port. Check: per shape item of a unit with an hr instance, its material's view 0 entry
/// (+4 / +5 / +8) against the e+4 / e+5 / e+8 the cull read (Instance::shape_e4 / cascade_e5 / shape_e8). Units whose
/// run reaches a hook the adapter does not provide, or whose inputs were not handed over, are left out and counted by
/// reason; logs the counts
///
/// (b2) Then the view loop, cull::cull_model_views_call with the index prepare returned, on the views, cameras, LOD
/// blocks, LOD owner and parameters, calc context and cascade set from the guest ranges (the cascade set's class
/// functions and planes: SceneInputs::sun_shadow_record; the view's occluder: SceneInputs::engine_occluder). Check: view
/// 0's record (R+0x10 the mask and +0x14, R+0x18..+0x1b) against the engine's (Instance::vr_10 / vr_18, and
/// cascade_r10 / cascade_r1b), and the membership (a record for view 0 against the engine's having one), for models
/// with one call in the present
/// The view loop's results (cull_model_views_call on the port) for one hr instance at the last
/// cull_shapes_port_prepare: view 0's record (R+0x10, +0x14, +0x18..+0x1b) and the shape items' variant byte e+5 of
/// view 0 (cast_bits, as prepare left them, by shape item index). Only models without an instance set, one call.
struct PortCullResult {
    bool record = false;    // the model has a view 0 record (else it left the view loop with none)
    uint32_t mask = 0;      // +0x10
    uint32_t unk_14 = 0;    // +0x14
    uint8_t lod = 0;        // +0x1a
    uint8_t flags = 0;      // +0x1b
    std::vector<uint8_t> e5;
};
/// By hr instance index; cleared at each cull_shapes_port_prepare
const std::map<uint32_t, PortCullResult>& cull_port_results();

/// An instance set's instance after the port's instance cull (cull_instances_view_call): view 0's record I+8
struct PortInstanceResult {
    uint32_t visibility_mask = 0;   // +0x08
    uint8_t lod = 0;                // [+0x00] (the chosen or forced LOD)
    float view_depth = 0;           // +0x10
    uint32_t set_model = 0xffffffffu;   // (the hr instance of the set's model m: its E2 lists hold the instanced items' records)
};
/// By the instance record I (guest; Instance::inst_record)
const std::map<uint64_t, PortInstanceResult>& cull_port_instances();

/// A record of a view's shape list as region E2 (cull_cpu_shapes_shape_lists) on the port appended it
struct PortShapeRecord {
    uint16_t view = 0;     // the view index
    uint8_t queue = 0;     // render::ShapeQueue
    uint16_t shape = 0;    // the item's shape entry h[SI+0x18] (Draw::shape)
    uint32_t mask = 0;     // +0x08
    uint16_t state = 0;    // +0x0e
    uint64_t sort_key = 0; // +0x00
    uint64_t item = 0;     // +0x10: the shape item SI (guest)
};
/// By hr instance index (models region E2 ran for at the last cull_shapes_port_prepare)
const std::map<uint32_t, std::vector<PortShapeRecord>>& cull_port_lists();
/// The record region E2 on the port wrote (or kept) at the engine's record address r, for the draw queues' build; null:
/// none (its model not run). Valid until the next cull_shapes_port_prepare
port::render::ShapeListRecord* cull_port_record(uint64_t r);

/// A shape's view 0 run list as region E2 built it (cull_cpu_shapes_submesh_runs): its LOD (+0x10; 0xff culled) and the
/// runs {first, count, lod} before the {0, 0, 0} end
struct PortRuns {
    uint8_t lod = 0;
    std::vector<std::array<uint16_t, 3>> runs;
};
/// By hr instance index, then shape entry h[SI+0x18]
const std::map<uint32_t, std::map<uint16_t, PortRuns>>& cull_port_runs();
/// A unit's blocks as region G (cull_cpu_shapes_blocks) wrote them for the frame's ring copy: per shape entry whose
/// view 0 slot shape_world_write_units wrote, that slot's 0x100-byte c4 block (+0x00..+0x34 the world rows and +0x30,
/// +0x40.. the staging's `staging` bytes written; the rest as captured), and the skeleton palette block (3x4 rows an
/// entry; empty: not written)
struct PortUnitBlocks {
    struct Shape {
        std::array<uint8_t, 0x100> block{};
        uint32_t staging = 0;
    };
    std::map<uint16_t, Shape> shapes;
    std::vector<float> palette;
    /// Per material index: its c5 copy of the frame as ubo_material_copy_write left it (the material's block size)
    std::map<uint16_t, std::vector<uint8_t>> materials;
};
/// By hr instance index
const std::map<uint32_t, PortUnitBlocks>& cull_port_unit_blocks();
/// Thrown by hr/scene_inputs.cpp's call_unknown_param_converter while region G's ubo_material_copy_write runs
/// (g_material_copy_active): a parameter converter that is not ported (its guest address)
struct UnportedConverter {
    uint64_t fn = 0;
};
extern thread_local bool g_material_copy_active;
/// An instance set model's queue record drawn by the instanced drawer (draw_occlusion_gated_b on the port,
/// render/occlusion_gated_draw.h) in the render job of one hr layer (SceneInputs::pass_cull's keys), the job's context
/// from job_context_setup on its handed-over inputs and the draw context's view index, LOD and draw flags from the
/// record and the job: the instances it drew (guest I) and the LOD each was drawn at (-1: a draw that names no LOD, the
/// stored list's indirect draw or mesh tasks). Records whose mask has no bit of the job's item mask are not drawn
/// (the record loop's test) and not listed.
struct PortSetDraw {
    int layer = 0;
    uint16_t view = 0;     // the record's view and queue (as PortShapeRecord)
    uint8_t queue = 0;
    uint16_t shape = 0;    // h[SI+0x18]
    std::map<uint64_t, int> drawn;
};
/// By the set model's hr instance index
const std::map<uint32_t, std::vector<PortSetDraw>>& cull_port_set_draws();
/// (the drawer's recording of the LOD mesh draws: the index buffer stand-in of LOD l is lod_tag(l); true when a
/// recording drawer took the draw)
bool cull_port_drawer_index_buffer(const void* buffer);
bool cull_port_drawer_active();
/// View 0's read-back record word h[R+0x54dc] (R = [ctx+0x138] + 0x5548·view, the pass descriptor's view word:
/// shadow::pass_queue_index), as the last cull call that read it saw it; false: none read at this present
bool cull_port_view0_word(uint16_t& out);

void cull_shapes_port_prepare(const GuestObjects& go, const SceneInputs& scene,
                              const std::vector<SceneInputs::ModelSetupInputs>* units, const std::vector<Instance>& instances);

/// The engine's occluder O = [V+0x818] as SceneInputs::engine_occluder hands it over: O's words and its three arrays
struct EngineOccluder {
    port::cull::Occluder o;
    std::vector<port::cull::OccluderDepthCell> cells;
    std::vector<port::cull::OccluderPyramidCell> pyramid;
    std::vector<port::cull::OccluderLevel> levels;
};

/// Parse the hand-over into out (its pointers into out's arrays); false when the sizes do not match
bool engine_occluder_parse(const std::vector<uint8_t>& ob, EngineOccluder& out);

/// A shape item region E2 built on the port (a queue record's item, ShapeListRecord::item) and the objects beside it:
/// its guest SI and model m, the hr instance of the unit, the model's host shape entries (ShapeCullEntry by
/// h[SI+0x18]) and the count of view indices its run lists hold ([SI+0x78] + 0x18 w). Valid until the next
/// cull_shapes_port_prepare; false: not an item of region E2's on the port this present
struct PortItemObjects {
    uint64_t guest_item = 0, guest_model = 0;
    uint32_t inst = 0;
    const port::render::ShapeCullEntry* entries = nullptr;
    uint32_t entry_count = 0;
    uint32_t view_count = 0;
};
bool cull_port_item(const port::render::ShapeListItem* item, PortItemObjects& out);

/// Region E1 (cull_cpu_shapes_cube_faces) on the port: the cube key list at its guest address (the face set's
/// [M+0xf18+0x218 + 8 sel] = the probe set's queue M+0x48 / +0x148) as the present's culls appended it, each record's
/// item E2's host item (records of shapes E2 did not build are left out, logged); null: no such list
const std::vector<port::render::ShapeListRecord>* cull_port_cube_queue(uint64_t guest_queue);
/// (the port hooks: region E1 is running on the port; a hook it reaches that the adapter does not provide throws)
bool cull_port_cube_active();
/// The instanced drawer (draw_occlusion_gated_b on the port) for the instance set model's item in a render job of the
/// port (its context ctx, the record's LOD, the job's draw flags, the job's pass view (0x480 bytes, its camera at +0x60)):
/// the instances drawn (guest I) and their LODs; false: not run (why)
bool cull_port_set_draw(uint64_t guest_model, uint64_t guest_item, port::render::InstanceDrawContext& ctx, uint32_t lod, uint32_t draw_flags,
                        const uint8_t* view, std::map<uint64_t, int>& drawn, std::string& why);
[[noreturn]] void cull_port_unreached(const char* hook);

/// The main view's occluder O = [V+0x818] (h[V] == 0) as a guest address, as the cull's views held it this present
/// (the object SceneInputs::engine_occluder hands over); 0: none or not seen
uint64_t cull_port_main_occluder();

}  // namespace hr
