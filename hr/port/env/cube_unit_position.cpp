// env_cube_unit_position 0x8034d860 and f_8034d790: see cube_unit_position.h.
#include "port/env/cube_unit_position.h"

#include <cstring>

#include "port/math/a64_arith.h"

namespace hr::port::env {

namespace {

bool linkable(const EnvCubeUnit& u) {
    if ((u.unk_188 | u.unk_180) == 0) return false;
    if ((u.unk_198 | u.unk_190) != 0) return false;
    return true;
}

}  // namespace

bool env_cube_request_link(EnvCubeUnitPool& l, EnvCubeUnit& u) {
    if (!linkable(u) || u.entry != 0) return false;   // 0x8034d790..0x8034d7b4
    env_cube_pool_lock(l);
    bool linked = false;
    if (linkable(u) && u.entry == 0) {                 // 0x8034d7d8..0x8034d7fc
        auto* node = reinterpret_cast<EnvCubeListNode*>(reinterpret_cast<uint8_t*>(&u) +
                                                        static_cast<int64_t>(l.request_node_offset));
        EnvCubeListNode* const last = l.requests.prev;
        l.requests.prev = node;
        node->prev = last;
        node->next = &l.requests;
        if (last) last->next = node;                     // (a sead list's sentinel is never null: always taken)
        l.request_count += 1;
        linked = true;
    }
    env_cube_pool_unlock(l);
    return linked;
}

bool env_cube_unit_position(EnvCubeProbeCopy& o) {
    const uint32_t oflags = o.flags;
    if (!(oflags & EnvCubeCopyFlag::kEnabled)) return false;
    EnvCubeUnitPool* const l = o.owner;
    const uint32_t count = l->unit_count;
    if (count < 2) return false;
    const uint32_t b = o.source_index;
    EnvCubeListNode* node = &l->units;
    if (b < (count >> 1)) {
        for (uint32_t i = b + 1; i != 0; i--) node = node->next;
    } else {
        const int32_t back = static_cast<int32_t>(count + ~b);           // count - b - 1
        const uint32_t steps = (~(b - count) & ~static_cast<uint32_t>(back >> 31)) + 1;
        for (uint32_t i = steps; i != 0; i--) node = node->prev;
    }
    auto* const u = reinterpret_cast<EnvCubeUnit*>(reinterpret_cast<uint8_t*>(node) -
                                                   static_cast<int64_t>(l->unit_node_offset));
    // x9 = node ? u : 0 for the +0x2d78 accesses (a null node faults in the engine)
    const uint32_t uflags = u->flags;
    if (!(uflags & EnvCubeUnitFlag::kEnabled)) return false;
    if ((u->unk_198 | u->unk_190) != 0) return false;
    const int32_t delay = static_cast<int32_t>(o.delay) - 1;
    if (delay >= 0) {
        o.delay = static_cast<int8_t>(delay);
        return false;
    }
    if (oflags & EnvCubeCopyFlag::kDisabled) return false;
    std::memcpy(u->eye, o.position, 8);                  // ldr x / str x: a word copy
    std::memcpy(&u->eye[2], &o.position[2], 4);
    u->flags = uflags & 0xfffffffdu;
    env_cube_request_link(*o.owner, *u);
    const float w = a64::fadd(o.weight, -1.0f);
    const float floor_ = o.weight_floor;
    o.source_index = static_cast<uint8_t>(o.source_index ^ 1u);
    o.weight = w > floor_ ? w : floor_;
    return true;
}

}  // namespace hr::port::env
