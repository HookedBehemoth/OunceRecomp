// Verified against 0x8034cea0 .. 0x8034d784 by line on 2026-11-27: 1 deviation fixed (see water_volume_list.h)
#include "port/water/water_volume_list.h"

#include <cmath>

#include "port/a64.h"

namespace hr::port::water {

namespace {

/// The item's sphere centre (x, y, z) in view space: F's view columns, the translation column first, then the three
/// fmla in the order the block issues them (two orders: 0x8034cf4c..0x8034cf64 x, y, z; 0x8034cffc..0x8034d018 y, x, z)
struct ViewPoint {
    float x, y, z;
};

inline ViewPoint view_point_xyz(const ViewFrustum& f, float x, float y, float z) {
    const float(&c)[4][4] = f.view_columns;
    ViewPoint p;
    p.x = std::fma(c[2][0], z, std::fma(c[1][0], y, std::fma(c[0][0], x, c[3][0])));
    p.y = std::fma(c[2][1], z, std::fma(c[1][1], y, std::fma(c[0][1], x, c[3][1])));
    p.z = std::fma(c[2][2], z, std::fma(c[1][2], y, std::fma(c[0][2], x, c[3][2])));
    return p;
}

inline ViewPoint view_point_yxz(const ViewFrustum& f, float x, float y, float z) {
    const float(&c)[4][4] = f.view_columns;
    ViewPoint p;
    p.x = std::fma(c[2][0], z, std::fma(c[0][0], x, std::fma(c[1][0], y, c[3][0])));
    p.y = std::fma(c[2][1], z, std::fma(c[0][1], x, std::fma(c[1][1], y, c[3][1])));
    p.z = std::fma(c[2][2], z, std::fma(c[0][2], x, std::fma(c[1][2], y, c[3][2])));
    return p;
}

/// The sphere test (0x8034cf60..0x8034cfa8 and its twin 0x8034d00c..0x8034d058): true when the sphere is listed
inline bool sphere_in_view(const ViewFrustum& f, const ViewPoint& p, float r) {
    const float neg_z = -p.z;                                   // fneg
    if (f.near_distance - r > neg_z) return false;              // fcmp near - r, -z; b.gt: not taken on NaN
    if (f.far_distance < neg_z - r) return false;               // fcmp far, -z - r; b.mi: not taken on NaN
    // ld4 of the 4 side planes (nx, ny, nz, d): lane j = n_j·p - d_j as fneg d, fmla ny·y, nx·x, nz·z
    const float(&s)[4][4] = f.side_planes;
    float dist[4];
    for (int j = 0; j < 4; j++) dist[j] = std::fma(s[j][2], p.z, std::fma(s[j][0], p.x, std::fma(s[j][1], p.y, -s[j][3])));
    const float m = fmaxv4(dist);
    if (!(m < r)) return false;                                 // fcmp max, r; b.pl: taken on NaN
    return true;
}

/// The append (0x8034cfb0..0x8034cfcc): while k < capacity (re-read, signed), items[k] = item and k = count + 1
inline void list_append(ViewVolumeList& list, int32_t& k, VolumeItem* item) {
    if (k >= list.capacity) return;                             // b.ge
    list.items[k] = item;                                       // str x15, [x16, w9, sxtw #3]
    k = list.count + 1;
    list.count = k;
}

/// The copy flip: copy_state's high nibble becomes (~(state >> 4)) & 1, the low nibble kept; returns the new copy
inline uint32_t copy_flip(view::ViewBlock& b, uint8_t state) {
    const uint32_t copy = ~((uint32_t)state >> view::kCurrentCopyShift) & 1u;   // eor w, -1, w lsr #4; and #1
    b.copy_state = (uint8_t)((state & view::kCopyCountMask) | copy << view::kCurrentCopyShift);
    return copy;
}

/// The flush of [start, start + size) rounded out to kFlushGranule (0x8034d4a4..0x8034d4c4, 0x8034d5b4..0x8034d5d4)
inline void pool_flush(uint64_t pool, uint64_t start, uint32_t size) {
    const uint64_t first = start & ~(kFlushGranule - 1);
    const uint64_t end = ((uint64_t)size + start + (kFlushGranule - 1)) & ~(kFlushGranule - 1);
    nvn_memory_pool_flush_mapped_range(pool, first, end - first);
}

}  // namespace

// ---- 0x8034d670..0x8034d780: instance_scaled_matrix_get -------------------------------------------------------------

void instance_scaled_matrix_get(const VolumeInstance& inst, float (*out)[4], const float (*post)[4]) {
    // 0x8034d670..0x8034d714: the 3x3 part column-scaled (stores in this order), then the translations
    for (int k = 0; k < 3; k++)
        for (int j = 0; j < 3; j++) out[k][j] = inst.matrix[k][j] * inst.scale[j];
    out[0][3] = inst.matrix[0][3];
    out[1][3] = inst.matrix[1][3];
    out[2][3] = inst.matrix[2][3];
    if (!post) return;                                          // cbnz x2
    // 0x8034d720..0x8034d77c: every row read back first (q0, q1, q2), then each lane fmul, fmla, fmla and the fadd of
    // (0, 0, 0, r.w) (0 + v keeps the fadd: -0 becomes +0); stores after all loads
    float rows[3][4];
    for (int k = 0; k < 3; k++)
        for (int l = 0; l < 4; l++) rows[k][l] = out[k][l];
    float res[3][4];
    for (int k = 0; k < 3; k++) {
        const float(&r)[4] = rows[k];
        for (int l = 0; l < 4; l++) {
            const float v = std::fma(post[2][l], r[2], std::fma(post[1][l], r[1], post[0][l] * r[0]));
            const float init = l == 3 ? r[3] : 0.0f;
            res[k][l] = init + v;
        }
    }
    for (int k = 0; k < 3; k++)
        for (int l = 0; l < 4; l++) out[k][l] = res[k][l];
}

// ---- 0x8034cea0..0x8034d668: water_volume_view_list_build -----------------------------------------------------------

void water_volume_view_list_build(WaterVolumeObject& obj, uint32_t view, const ViewFrustum& f) {
    if (!(obj.flags & WaterObjectFlag::kEnabled)) return;      // ldrb [x0+0x290]; tbz #0

    // 0x8034ced0..0x8034cef4: the list of view `view` (view 0 at or past the count: csel lo), emptied
    const uint32_t v = view < obj.view_count ? view : 0u;
    ViewVolumeList& list = obj.view_lists[(int32_t)v];          // smaddl: sign-extended index · 0xc8
    list.count = 0;
    list.plain_listed = 0;                                      // strh wzr, [x23, #0xc0]: both flag bytes
    list.model_listed = 0;

    // 0x8034cef8..0x8034d060: the view test of every registered item, appended in array order
    if (obj.item_count != 0) {
        const uint32_t view_bit = 1u << (view & 31);            // lsl w12, w11, w1: the unclamped index
        VolumeItem* const* it = obj.items;
        uint64_t remaining = (uint64_t)(int64_t)obj.item_count << 3;
        int32_t k = 0;
        do {
            VolumeItem* item = *it;
            if ((item->flags & VolumeItemFlag::kFromModel) == 0) {
                // 0x8034cf4c..0x8034cfac: a plain item, its own sphere, no view mask
                const ViewPoint p = view_point_xyz(f, item->sphere[0], item->sphere[1], item->sphere[2]);
                if (sphere_in_view(f, p, item->sphere[3])) {
                    list.plain_listed = 1;
                    list_append(list, k, item);
                }
            } else {
                // 0x8034cf20..0x8034cff8: a model-backed item, the model's masks and sphere, or its instance's
                const VolumeModel* model = item->model;
                const float* sphere = nullptr;
                bool masked_in = false;                         // (not the pointer: the code reads a null sphere)
                if (model->instance_set == nullptr) {
                    if ((model->view_mask & view_bit) != 0 && (model->view_result & view_bit) != 0)
                        sphere = model->sphere, masked_in = true;
                } else {
                    const VolumeInstance* inst = item->instance;
                    if ((inst->flags & cull::InstanceFlag::kDraw) != 0 && (inst->view_mask & view_bit) != 0)
                        sphere = inst->world_sphere, masked_in = true;
                }
                // 0x8034cffc..0x8034d05c
                if (masked_in) {
                    const ViewPoint p = view_point_yxz(f, sphere[0], sphere[1], sphere[2]);
                    if (sphere_in_view(f, p, sphere[3])) {
                        list.model_listed = 1;
                        list_append(list, k, item);
                    }
                }
            }
            ++it;
            remaining -= 8;
        } while (remaining != 0);
    }

    // 0x8034d064..0x8034d074: sincosf(-pi/4); sin goes to sp+0x60, the frame's first word
    VolumeBlock frame;                                          // sp+0x60 (the rest of the stack: U, zero here)
    float cos_value = 0;                                        // sp+0xd4
    math_sincosf(kSurfaceAngle, &frame.world[0][0], &cos_value);
    const float sin_value = frame.world[0][0];

    // 0x8034d078..0x8034d10c: the table: flip, the alignment slot called twice (no compare), its CPU address
    GpuBlock& table = list.table;
    {
        const uint8_t state = table.block.copy_state;
        const uint16_t stride = table.block.copy_stride;
        const uint32_t size = table.block.copy_size;
        const uint32_t copy = copy_flip(table.block, state);
        const uint32_t a1 = gpu_block_alignment(table.block.alignment_vfunc, table);
        const uint32_t a2 = gpu_block_alignment(table.block.alignment_vfunc, table);
        const uint64_t offset = table.block.offset;
        const uint64_t base = view::block_cpu_base(table.block);
        const uint32_t aligned = (size + a1 - 1u) & (0u - a2);
        const uint32_t copy_elems = copy * (uint32_t)stride;    // umull, then umaddl of its low word
        const uint64_t addr = (uint64_t)copy_elems * (uint64_t)aligned + offset + base;
        table.block.current_cpu = base == 0 ? 0 : addr;         // csel eq
    }

    const int64_t listed = (int64_t)list.count;                 // ldrsw
    if (listed != 0) {
        // 0x8034d118..0x8034d1bc: the surface rotation's three vectors (sp+0x10, +0x20, +0x30)
        const float s = sin_value, c = cos_value;
        const float two_s = s + s;
        const float two_c = c + c;
        const float s0 = s * 0.0f;
        const float s6 = -(s * two_s);                          // fnmul
        const float s1 = s * -0.0f;
        const float s3 = s0 * s0;
        const float s2 = two_s * s0;
        const float s1b = s1 * s0;
        const float s0b = s0 * two_c;
        const float s4 = s * two_c;
        const float s7 = 1.0f - s3;
        const float s17 = s2 - s0b;
        const float s0c = s2 + s0b;
        const float s2b = s6 + 1.0f;
        const float s16 = s7 + s1b;
        const float s1c = s2b + s1b;
        const float s2c = s3 + s4;
        const float s3b = s3 - s4;
        const float s4b = s7 + s6;
        const float rot_a[4] = {s16, s17, s0c, 0.0f};           // sp+0x10, times row.x
        const float rot_b[4] = {s0c, s1c, s3b, kSurfaceLift};   // sp+0x20, times row.y
        const float rot_c[4] = {s17, s2c, s4b, 0.0f};           // sp+0x30, times row.z

        VolumeItem* const* it = list.items;
        uint64_t remaining = (uint64_t)listed << 3;
        float row1_w = 0;                                       // sp+0x50 lane 3
        do {
            VolumeItem& item = **it;
            // 0x8034d1c4..0x8034d228 / 0x8034d3d4..0x8034d420: the frame's rows
            if ((item.flags & VolumeItemFlag::kFromModel) == 0) {
                for (int k = 0; k < 3; k++)
                    for (int l = 0; l < 4; l++) frame.world[k][l] = item.world[k][l];
                for (int k = 0; k < 3; k++) {
                    const float(&r)[4] = item.world[k];
                    for (int l = 0; l < 4; l++) {
                        const float init = l == 3 ? r[3] : 0.0f;    // movi 0; mov v.s[3], row.s[3]
                        frame.surface[k][l] = std::fma(rot_c[l], r[2], std::fma(rot_b[l], r[1], std::fma(rot_a[l], r[0], init)));
                    }
                }
                row1_w = frame.surface[1][3];
            } else {
                VolumeModel& model = *item.model;
                if (model.instance_set == nullptr) model_world_matrix_get(model.world_matrix_vfunc, model, frame, nullptr);
                else instance_scaled_matrix_get(*item.instance, frame.world, nullptr);
                for (int k = 0; k < 3; k++)
                    for (int l = 0; l < 4; l++) frame.surface[k][l] = frame.world[k][l];
                row1_w = frame.world[1][3];
            }

            // 0x8034d22c..0x8034d254: the index and the frame's last row
            const int32_t idx = item.model_unit == nullptr ? (int32_t)item.slot : (int32_t)(item.slot + kModelIndexBase);
            frame.index[1] = 0, frame.index[2] = 0, frame.index[3] = 0;
            frame.index[0] = (float)idx;                        // scvtf

            // 0x8034d258..0x8034d2d8: the volume's block: flip, the alignment (devirtualized: 0x100), its CPU address
            GpuBlock& blk = *list.volume_blocks[idx];
            const uint8_t state = blk.block.copy_state;
            const uint16_t stride = blk.block.copy_stride;
            const uint32_t size = blk.block.copy_size;
            const uint32_t copy = copy_flip(blk.block, state);
            uint32_t a1, a2;
            if (blk.block.alignment_vfunc == kUboAlignmentGet) {
                a1 = kUboAlignment, a2 = kUboAlignment;
            } else {
                a1 = gpu_block_alignment(blk.block.alignment_vfunc, blk);
                a2 = blk.block.alignment_vfunc == kUboAlignmentGet ? kUboAlignment : gpu_block_alignment(blk.block.alignment_vfunc, blk);
            }
            {
                const uint64_t offset = blk.block.offset;
                const uint64_t base = view::block_cpu_base(blk.block);
                const uint32_t aligned = (size + a1 - 1u) & (0u - a2);
                const uint32_t copy_elems = copy * (uint32_t)stride;
                const uint64_t addr = (uint64_t)copy_elems * (uint64_t)aligned + offset + base;
                blk.block.current_cpu = base == 0 ? 0 : addr;
                // 0x8034d2dc..0x8034d548: the slot called twice more when it is not ubo_alignment_get (results dropped)
                if (blk.block.alignment_vfunc != kUboAlignmentGet) {
                    gpu_block_alignment(blk.block.alignment_vfunc, blk);
                    if (blk.block.alignment_vfunc != kUboAlignmentGet) gpu_block_alignment(blk.block.alignment_vfunc, blk);
                }
                // 0x8034d2ec..0x8034d304: the copy into member 0 (addr even when the CPU base is 0)
                libc_memcpy_to_guest(addr + blk.block.layout->entries[0].offset, &frame, kVolumeBlockSize);
            }

            // 0x8034d308..0x8034d594: the flush's alignment, re-read (devirtualized: 0x100, or [obj+0x88])
            {
                const uint8_t state2 = blk.block.copy_state;
                const uint32_t size2 = blk.block.copy_size;
                const uint16_t stride2 = blk.block.copy_stride;
                uint64_t fn = blk.block.alignment_vfunc;
                uint32_t sum, align;
                if (fn == kUboAlignmentGet) {
                    sum = size2 + 0xffu;                        // add w27, w21, #0xff
                    align = kUboAlignment;
                } else {
                    uint32_t b1;
                    if (fn == kSsbAlignmentGet) {
                        b1 = blk.storage_alignment;
                    } else {
                        b1 = gpu_block_alignment(fn, blk);
                        fn = blk.block.alignment_vfunc;
                    }
                    sum = size2 + b1 - 1u;
                    if (fn == kUboAlignmentGet) align = kUboAlignment;
                    else if (fn == kSsbAlignmentGet) align = blk.storage_alignment;
                    else align = gpu_block_alignment(fn, blk);
                }
                // 0x8034d334..0x8034d358, 0x8034d598..0x8034d5d8
                const uint64_t pool = blk.memory_pool;
                if (pool != 0) {
                    const uint32_t size3 = blk.block.copy_size;
                    const uint64_t offset = blk.block.offset;
                    if ((nvn_memory_pool_get_flags(pool) & NvnPoolFlag::kCpuCached) != 0) {
                        const uint32_t copy_elems = ((uint32_t)state2 >> view::kCurrentCopyShift) * (uint32_t)stride2;
                        const uint64_t start = (uint64_t)copy_elems * (uint64_t)(sum & (0u - align)) + offset;
                        pool_flush(pool, start, size3);
                    }
                }
            }

            // 0x8034d35c..0x8034d394: the entry's words (flags re-read), the table's CPU address
            const uint16_t flags = item.flags;
            const int32_t fog_type = item.fog_type;
            const float caustics = item.caustics_ratio;
            const uint64_t table_cpu = table.block.current_cpu;
            float main_word = (flags & VolumeItemFlag::kIsMainVolume) != 0 ? 1.0f : 0.0f;   // fcsel ne
            main_word = (flags & VolumeItemFlag::kFollowMainHeight) == 0 ? main_word : 1.0f;  // fcsel eq
            // 0x8034d5dc..0x8034d63c: the table's slot called twice when it is not ssb_alignment_get (dropped)
            if (table.block.alignment_vfunc != kSsbAlignmentGet) {
                gpu_block_alignment(table.block.alignment_vfunc, table);
                if (table.block.alignment_vfunc != kSsbAlignmentGet) gpu_block_alignment(table.block.alignment_vfunc, table);
            }
            // 0x8034d398..0x8034d3c8: entry idx of member 0 (layout re-read after the calls)
            const uint64_t entry = table_cpu + table.block.layout->entries[0].offset + ((uint64_t)(int64_t)idx << kTableEntryShift);
            const float w01[2] = {(float)fog_type, caustics};   // scvtf; stp s2, s1
            const float w23[2] = {main_word, row1_w};           // stp s0, s3
            guest_store(entry, w01, 8);
            guest_store(entry + 8, w23, 8);

            ++it;
            remaining -= 8;
        } while (remaining != 0);
    }

    // 0x8034d424..0x8034d4c4: the table's flush (the slot called twice, no compare)
    const uint8_t state = table.block.copy_state;
    const uint16_t stride = table.block.copy_stride;
    const uint32_t size = table.block.copy_size;
    const uint32_t a1 = gpu_block_alignment(table.block.alignment_vfunc, table);
    const uint32_t a2 = gpu_block_alignment(table.block.alignment_vfunc, table);
    const uint64_t pool = table.memory_pool;
    if (pool != 0) {
        const uint32_t size2 = table.block.copy_size;
        const uint64_t offset = table.block.offset;
        if ((nvn_memory_pool_get_flags(pool) & NvnPoolFlag::kCpuCached) != 0) {
            const uint32_t copy_elems = ((uint32_t)state >> view::kCurrentCopyShift) * (uint32_t)stride;
            const uint64_t start = (uint64_t)copy_elems * (uint64_t)((size + a1 - 1u) & (0u - a2)) + offset;
            pool_flush(pool, start, size2);
        }
    }
}

}  // namespace hr::port::water
