#include "port/render/view_frustum_cluster_dispatch.h"

#include "port/render/ubo_object_bind.h"

namespace hr::port::render {

namespace {
/// The location word of entry k when the program has more than k entries (cmp #k, csel hi: unsigned), else entry 0's
uint32_t location_at(const ClusterProgram& p, uint32_t k) {
    return p.locations[(p.location_count > k ? k : 0) * ClusterProgram::kEntryWords];
}
const UniformObject* occlusion_block(const ViewFrustumCluster& c) {
    return c.occlusion_blocks ? &c.occlusion_blocks[c.occlusion_current] : nullptr;   // umaddl 0x80296028
}
}  // namespace

uint32_t view_frustum_cluster_variation(const ViewFrustumCluster& c, const ClusterProgramSet& set) {
    const uint32_t u = (c.flags & ViewFrustumCluster::kFlagNoOcclusion) == 0 && occlusion_block(c) ? 1 : 0;
    return set.count <= u ? 0 : u;   // cmp w9, w24; csel wzr, w24, ls
}

void view_frustum_cluster_dispatch(const ViewFrustumCluster& c, const ClusterProgram& clear, const JobHolder& job,
                                   ViewFrustumClusterHooks& h) {
    if ((c.flags & ViewFrustumCluster::kFlagGateMask) != ViewFrustumCluster::kFlagGate || !c.cluster_data || !c.bounding) return;
    h.bind_program(clear);
    ubo_object_bind_member(c.temp, job, location_at(clear, 3), 0);
    h.dispatch(1, 1, 1);
    if (c.barrier) h.barrier(ClusterBarrier::kBits);
    const UniformObject* occ = occlusion_block(c);
    const bool u = (c.flags & ViewFrustumCluster::kFlagNoOcclusion) == 0 && occ;
    const ClusterProgram& p = clear.set->programs[view_frustum_cluster_variation(c, *clear.set)];
    h.bind_program(p);
    ubo_object_bind_member(c.header, job, *p.uniform_location, 0);   // ubo_object_bind_uniform 0x80296088
    ubo_object_bind_member(*c.cluster_data, job, p.locations[0], 0);
    ubo_object_bind_member(*c.bounding, job, location_at(p, 1), 0);
    ubo_object_bind_member(c.index, job, location_at(p, 2), 0);
    ubo_object_bind_member(c.temp, job, location_at(p, 3), 0);
    if (u) ubo_object_bind_member(*occ, job, location_at(p, 4), 0);
    const uint32_t n = c.size_y * c.size_x * c.size_z + 0x5f;   // mul w8, w9, w8; madd (32-bit)
    h.dispatch(n / 0x60, 1, 1);
    h.cluster_data_after(c.cluster_data, 0, 1);
}

}  // namespace hr::port::render
