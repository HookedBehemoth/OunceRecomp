// render_job_record (0x80084de0) per render job on libs (gsys_JobRecord.cpp): the jobs gsys::RenderPipeline::NextJob
// handed out (queue_jobs_port.h), their pass (the view element E), key and queue records,
// with the shape items region E2 built (cull_shapes_port.h). At every present (N8): on the compared present's snapshot,
// else on the registration objects' copy (the queue build's and view pass setups' objects among them); the managers,
// view elements and pipeline objects are the engine's (mirrored).
#pragma once
#include <cstdint>
#include <map>
#include <utility>
#include <vector>

#include "guest_objects.h"
#include "submesh_runs.h"

namespace hr {

class SceneInputs;

/// One shape item's draws in a layer's jobs
struct JobDraw {
    int lod = -1;          // the record's LOD (QueueRecord::state bits 6..9)
    bool whole = false;    // a whole-LOD draw without index runs (the precompiled list, the mesh tasks)
    bool self = false;     // the item drew itself (item_draw_self: not the default drawer)
    std::vector<std::pair<uint32_t, uint32_t>> runs;   // the index draws: first index, count (in the LOD mesh's indices)
    uint32_t other_lod_runs = 0;                       // runs of a LOD mesh other than lod (not in runs)
    uint64_t drawer = 0;                               // self: the item's drawer [[SI]+0x58] (a guest code address)
    uint64_t delegate = 0;                             // draw_shape's item: the delegate function it called (not ported)
    int delegate_kind = -1;                            // (1 the +0x30 slot, 2 the +0x58 slot, 3 the member, 4 the invoke, 5 the
                                                       // gated class's +0x20 slot, not ported: what follows unknown)
    uint64_t delegate_scene = 0;                       // kind 1: the object's [this+0x18] (draw_deformable_model: the tera scene)
    std::vector<uint64_t> mesh_tasks;                  // mesh_drawer_gather_a's DrawMeshTasksIndirect records (guest addresses)
    std::map<uint64_t, int> set_drawn;                 // self: a probe set job's instanced drawer: the instances drawn (guest I), their LOD
};

/// An hr layer's jobs (SceneInputs::kPassCullDepth: view 0's passes 5 / 6; kPassCullColour: view 0's passes 0x13 and
/// 8; cascade k: view 0's pass 1 + k)
struct JobLayer {
    bool covered = false;   // every job of the layer ran its record loop on the port
    uint32_t jobs = 0, failed = 0;
    std::map<uint32_t, std::map<uint16_t, JobDraw>> drawn;   // hr instance -> shape entry h[SI+0x18] -> its draws
    /// draw_shape's foliage items by their class's drawer (the delegate's vtable +0x58, e.g. mesh_drawer_gather_a
    /// 0x82c039c0 (Turf1)): the mesh-task draws the ported drawer made (0: the class's items reached, none drawn)
    std::map<uint64_t, uint32_t> foliage_draws;
    /// the items whose class check (+0x20) is not ported, by that function (hr's own draws stand for them)
    std::map<uint64_t, uint32_t> foliage_unported;
};
/// mesh_drawer_gather_a 0x82c039c0: Turf1's drawer (its class's name methods 0x82c03e40 "Turf1" / 0x82c03e50 "FoliageTurf1")
constexpr uint64_t kTurf1Drawer = 0x82c039c0;

/// The jobs of the present (queue_port_jobs) through job_context_setup, draw_context_values, job_mask_compute and
/// job_records_dispatch; logs the counts. Run after pass_setup_port_run.
void job_record_port_run(const GuestObjects& go, const SceneInputs& scene);
/// Drops the last run's results (a present the jobs do not run)
void job_record_port_clear();
/// Each job's draw flags w21 (its job mask) and its camera record's cull volume ([P+0x18] + 0x480 k + 0x2f0, the view
/// element's, mirrored) at the last run, by the engine block's key 0x40000000 | pass byte << 16 | k << 8 | (w21 & 0xff)
/// (model_mirror.c mirror_rjr_cull); only the jobs that reached the job mask
const std::map<uint32_t, PassCull>& job_record_port_culls();
/// The layer's result at the last run; null: no job of the layer
const JobLayer* job_record_port_layer(int layer);
/// A probe set job's draws at the last run (covered: it ran on the port), by its queue (X+0x48 + 0x100 q), key ([X+0x250]
/// + 0xc0 k) and range start (the job's order +0x68, render_job_record 0x800851c0); null: no such job
const JobLayer* job_record_port_probe_job(uint64_t guest_queue, uint64_t guest_key, int32_t range_start);

}  // namespace hr
