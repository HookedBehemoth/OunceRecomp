/* Game patch: agl::utl::DepthBufferEx, the coarse occlusion grid, and the query object's records, as host code over the
   game's objects (docs/direct/pool-users.md, "The depth grid"). Only GPU work writes the grid's two slots: the camera
   the grid programs read from a slot reaches it by a buffer copy recorded on the grid pass's command buffer, before its
   first dispatch, from a CPU-written staging area; the CPU reads a slot only through the replaced reader, from what the
   back end copied out of the last completed submission that wrote it (the slot's stamp says which frame that was).

   An A/B switch since the shared memory model (bf93d99f), debug.depthgridgpu, read once: on, the above (as before that
   commit; the reader now reads the slot in the shared memory itself, not a copy out); off, the game's own camera write,
   reader and invalidate, the constants block at its own size.

   Check that it applies: the 600-present line "direct patch depth grid". */
#include <stddef.h>
#include <string.h>
#include "hos.h"
#include "patches.h"
#include "os.h"
#include "image_symbols.h"

/* the game's objects in guest memory; a uint64_t field holds a guest address */
typedef struct { uint32_t count, offset, size; } Member;
typedef struct { uint64_t members; } Decl;
typedef struct {              /* agl::UniformBlock, 0x88 bytes */
    uint64_t vtable, _08;
    uint64_t decl;            /* Decl */
    uint64_t cpu;             /* the CPU address of its current copy */
    uint64_t offset;          /* in its memory */
    uint64_t _28, pool;
    uint64_t mem;             /* the GPUMemBlockBase: [+0x10] its owner, whose [+0x100] is the CPU base */
    uint32_t size, _44;
    uint16_t elements;
    uint8_t copy;             /* the current copy in the high nibble */
    uint8_t _4b[0x80 - 0x4b];
    uint64_t gpu;             /* the GPU address of copy 0 */
} UniformBlock;
typedef struct { UniformBlock u; uint32_t align, _8c; } StorageBlock;   /* agl::ShaderStorageBlock */
typedef struct {              /* a grid slot (0x3970 bytes): written by the grid programs but for the camera */
    uint8_t head[0x40], view[0xe0], more[0x120];
    float pairs[0x260][2];    /* the grid: gw x gh pairs */
    uint32_t stamp, _1544[3]; /* the frame the grid programs wrote it in */
    uint8_t camera[0x2420];   /* what depth_grid_camera_write gives, read by the grid programs (which write 0x900 bytes of
                                 it at +0x20) */
} Slot;
typedef struct {              /* agl::utl::DepthBufferEx (a view's +0x1c0) */
    uint8_t _000[8];
    uint8_t on;               /* bit 3: the grid is on */
    uint8_t _009[7];
    uint16_t state;           /* bit 0: read this frame's slot; bit 1: read a slot */
    uint8_t _012, idx, prev;  /* the slot the frame writes, the one before */
    uint8_t _015[3];
    uint32_t frame;
    uint8_t _01c[0x2a98 - 0x1c];
    UniformBlock constants;   /* two copies; the camera's staging past the game's 0x390 bytes (the word patch below) */
    StorageBlock block;       /* 0x5b40 */
    StorageBlock slot[2];
    uint32_t grid_cap, _2cd4;
    uint64_t grid;            /* float[grid_cap][2] */
    uint8_t head[0x40], view[0xe0], more[0x120];
    uint8_t _2f20[0x37bc - 0x2f20];
    uint32_t gw, gh;
} Grid;
_Static_assert(offsetof(UniformBlock, cpu) == 0x18 && offsetof(UniformBlock, mem) == 0x38 && offsetof(UniformBlock, size) == 0x40 &&
               offsetof(UniformBlock, elements) == 0x48 && offsetof(UniformBlock, copy) == 0x4a && offsetof(UniformBlock, gpu) == 0x80 &&
               sizeof(UniformBlock) == 0x88, "UniformBlock");
_Static_assert(offsetof(StorageBlock, align) == 0x88 && sizeof(StorageBlock) == 0x90, "StorageBlock");
_Static_assert(offsetof(Slot, pairs) == 0x240 && offsetof(Slot, stamp) == 0x1540 && offsetof(Slot, camera) == 0x1550 &&
               sizeof(Slot) == 0x3970, "Slot");
_Static_assert(offsetof(Grid, on) == 8 && offsetof(Grid, state) == 0x10 && offsetof(Grid, idx) == 0x13 && offsetof(Grid, frame) == 0x18 &&
               offsetof(Grid, constants) == 0x2a98 && offsetof(Grid, block) == 0x2b20 && offsetof(Grid, slot) == 0x2bb0 &&
               offsetof(Grid, grid_cap) == 0x2cd0 && offsetof(Grid, grid) == 0x2cd8 && offsetof(Grid, head) == 0x2ce0 &&
               offsetof(Grid, view) == 0x2d20 && offsetof(Grid, more) == 0x2e00 && offsetof(Grid, gw) == 0x37bc && offsetof(Grid, gh) == 0x37c0,
               "Grid");

/* the blocks' virtual methods, as the game compares them (its GOT's words): +0x28 the alignment (ShaderStorageBlock's,
   UniformBlock's: 0x100), +0x40 a storage block's invalidate (empty) */
#define SSB_ALIGN CODE_PTR(f_ssb_alignment_get)
#define UBO_ALIGN CODE_PTR(f_ubo_alignment_get)
#define NO_INVALIDATE CODE_PTR(f_ssb_invalidate_none)
enum { CONSTANTS = 0x390, STAGED = CONSTANTS + sizeof(((Slot *)0)->camera) };

static void *at(uint64_t a, uint64_t size) {
    if (!hos_guest_range(a, size)) hos_fatal_lr(0, "depth grid: 0x%llx outside guest memory", (unsigned long long)a);
    return GP(a);
}
static uint32_t member0(const UniformBlock *b) {
    const Decl *d = at(b->decl, sizeof(Decl));
    return ((const Member *)at(d->members, sizeof(Member)))->offset;
}
/* a block's stride between copies: its size aligned to its alignment method's value */
static uint64_t stride(const UniformBlock *b, int storage) {
    const uint64_t *vt = at(b->vtable, 0x48);
    if (vt[5] != (storage ? SSB_ALIGN : UBO_ALIGN) || (storage && vt[8] != NO_INVALIDATE))
        hos_fatal_lr(0, "depth grid: a %s block's methods are 0x%llx 0x%llx", storage ? "storage" : "uniform", (unsigned long long)vt[5],
                     (unsigned long long)vt[8]);
    const uint64_t a = storage ? ((const StorageBlock *)b)->align : 0x100;
    return ((uint64_t)b->size + a - 1) & -a;
}
/* a slot's data as the CPU sees it, and its GPU address */
static const Slot *slot_cpu(const Grid *o, uint32_t i) {
    const UniformBlock *b = &o->slot[i].u;
    stride(b, 1);
    return at(b->cpu + member0(b), sizeof(Slot));
}
static uint64_t slot_gpu(const Grid *o, uint32_t i) {
    const UniformBlock *b = &o->slot[i].u;
    return b->gpu + stride(b, 1) * ((b->copy >> 4) * b->elements) + member0(b);
}
/* slot i's camera staging: copy i of the constants block, past the game's constants */
static uint64_t staging(const Grid *o, uint32_t i, int gpu) {
    const UniformBlock *b = &o->constants;
    if (b->size < STAGED) hos_fatal_lr(0, "depth grid: the constants block is 0x%x bytes, less than 0x%x (the word patch)", b->size, STAGED);
    const uint64_t off = stride(b, 0) * (i * b->elements) + member0(b) + CONSTANTS;
    if (gpu) return b->gpu + off;
    uint64_t base = b->mem ? G64(b->mem + 0x10) : 0;
    if (base) base = G64(base + 0x100);
    if (!base) hos_fatal_lr(0, "depth grid: the constants block has no memory");
    return base + b->offset + off;
}
static uint32_t idx_of(const Grid *o) {
    if (o->idx > 1) hos_fatal_lr(0, "depth grid: slot index %u", o->idx);
    return o->idx;
}

/* the slots whose camera staging the CPU wrote since the last grid pass (host state per grid) */
enum { GRIDS = 8 };
static struct { uint64_t obj; uint32_t due; } grids[GRIDS];
static int grid_slot(uint64_t obj) {
    for (int i = 0; i < GRIDS; i++) {
        uint64_t a = __atomic_load_n(&grids[i].obj, __ATOMIC_ACQUIRE);
        if (a == obj) return i;
        if (!a && (__atomic_compare_exchange_n(&grids[i].obj, &a, obj, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE) || a == obj)) return i;
    }
    hos_fatal_lr(0, "depth grid: more than %d grids", GRIDS);
}
static struct { volatile int64_t reads, current, older, none, cameras, passes, copies; } n;

/* debug.depthgridgpu */
static int gpu_on(void) {
    static int on = -1;
    if (on < 0) {
        on = setting_bool(SET_DBG_DEPTHGRIDGPU);
        if (on) hos_log("depth grid: debug.depthgridgpu: the grid's camera reaches its slot by a copy on the grid pass, in GPU order");
    }
    return on;
}

/* depth_grid_slots_create's constants block: room for the cameras' staging after its 0x390 bytes (a copy each, so
   slot i's staging is in copy i). The game writes 0x390 bytes of it (f_80680730), the grid programs read as much */
PATCH_AT(0x80c5a8c0, word(0x52807203), instead, w3, depth_grid_constants_size) {   /* mov w3, #0x390 */
    return gpu_on() ? 0x27b0 : 0x390;   /* (0x390 + the camera's 0x2420) */
}

/* depth_grid_camera_write (x0 the grid, x1 the camera; calc job, after depth_grid_frame_begin chose the slot): the
   camera into the slot's staging, the slot due for a copy at the next grid pass */
PATCH_FUNC(0x80365b70, word(0xd503237f), body(0xba16667e4f324222), aapcs, none, depth_grid_camera, orig, as(x0, obj), as(x1, camera)) {
    if (!gpu_on()) {
        guest_orig(orig, obj, camera);
        return;
    }
    const Grid *o = at(obj, sizeof(Grid));
    const uint32_t i = idx_of(o);
    stride(&o->slot[i].u, 1);
    memcpy(at(staging(o, i, 0), sizeof(((Slot *)0)->camera)), at(camera, sizeof(((Slot *)0)->camera)), sizeof(((Slot *)0)->camera));
    __atomic_fetch_or(&grids[grid_slot(obj)].due, 1u << i, __ATOMIC_ACQ_REL);
    os_atomic_inc(&n.cameras);
}

/* pass_occlusion_grid_gather, once its command buffer is chosen (x20 the pass context: the scene's, or its own compute
   list's; the command buffer at +0xd8) and before its first dispatch: the due slots' cameras copied in, in list order */
uint64_t nvn_native_proc(const char *name);   /* nvn_native.c */
GUEST_FN_PTR(nvn_copy_buffer, none, as(x0, uint64_t, cmd), as(x1, uint64_t, src), as(x2, uint64_t, dst), as(x3, uint64_t, size),
             as(x4, uint64_t, flags));
static uint64_t p_copy;
/* (by hand for the pass drawn by libs, frame_spine.c) */
void depth_grid_copy_by_hand(uint64_t obj, uint64_t ctx) {
    if (!gpu_on()) return;
    if (!p_copy) p_copy = nvn_native_proc("nvnCommandBufferCopyBufferToBuffer");
    const Grid *o = at(obj, sizeof(Grid));
    const uint32_t due = __atomic_exchange_n(&grids[grid_slot(obj)].due, 0, __ATOMIC_ACQ_REL);
    for (uint32_t i = 0; i < 2; i++)
        if (due >> i & 1) {
            nvn_copy_buffer(p_copy, G64(ctx + 0xd8), staging(o, i, 1), slot_gpu(o, i) + offsetof(Slot, camera), sizeof(((Slot *)0)->camera), 0);
            os_atomic_inc(&n.copies);
        }
    os_atomic_inc(&n.passes);
}
PATCH_AT(0x8067d944, word(0xb0023168), after, none, depth_grid_pass, guest(computed), sp, as(x19, obj), as(x20, ctx)) { depth_grid_copy_by_hand(obj, ctx); }

/* report_reader_a (x0 the grid; calc job, once a frame): the slot stamped the frame before, else the other one stamped
   two frames before, into the grid's own arrays; neither: the frame culls without it */
static void slot_take(Grid *o, const Slot *s) {
    memcpy(o->head, s->head, sizeof o->head);
    memcpy(o->view, s->view, sizeof o->view);
    memcpy(o->more, s->more, sizeof o->more);
    const int32_t m = (int32_t)(o->gw * o->gh);
    if (m > (int32_t)(sizeof s->pairs / sizeof s->pairs[0]))
        hos_fatal_lr(0, "depth grid: %d grid cells, a slot holds %zu", m, sizeof s->pairs / sizeof s->pairs[0]);
    float(*grid)[2] = m > 0 ? at(o->grid, 8ull * (o->grid_cap ? o->grid_cap : 1)) : NULL;
    for (int32_t i = 0; i < m; i++) {
        const uint32_t j = (uint32_t)i < o->grid_cap ? (uint32_t)i : 0;
        grid[j][0] = s->pairs[i][0], grid[j][1] = s->pairs[i][1];
    }
}
PATCH_FUNC(0x80365f00, word(0xd503237f), body(0x7f2d99cdf2bfd4bf), aapcs, none, depth_grid_read, orig, as(x0, obj)) {
    if (!gpu_on()) {
        guest_orig(orig, obj);
        return;
    }
    Grid *o = at(obj, sizeof(Grid));
    if (!(o->on & 8)) return;
    os_atomic_inc(&n.reads);
    o->state &= 0xfffc;
    const uint32_t i = idx_of(o);
    const Slot *s = slot_cpu(o, i);
    if (s->stamp == o->frame - 1) {
        slot_take(o, s);
        o->state |= 3;
        os_atomic_inc(&n.current);
        return;
    }
    s = slot_cpu(o, 1 - i);
    if (s->stamp == o->frame - 2) {
        slot_take(o, s);
        o->state |= 2;
        os_atomic_inc(&n.older);
        return;
    }
    os_atomic_inc(&n.none);
}

/* the query object (depth_grid_buffers_create): cull_gpu_dispatch writes its query records into the +0xf0 block, flushes
   them and binds them for the culling dispatch, which only reads them (CPU data, an Upload claim). The invalidate after
   the flush is the unified-memory protocol only: no CPU code reads that block */
/* (the call it replaces: a proc of three arguments) */
GUEST_FN_PTR(query_invalidate_proc, none, as(x0, uint64_t, a0), as(x1, uint64_t, a1), as(x2, uint64_t, a2));
PATCH_AT(0x80364738, word(0xd63f0100), instead, none, depth_grid_query_invalidate, guest(computed), sp, as(x8, fn), x0, x1, x2) {
    if (!gpu_on()) query_invalidate_proc(fn, x0, x1, x2);
}

void depth_grid_log(double frames) {
    if (!gpu_on()) return;
    static int64_t last[7];
    const int64_t now[7] = {n.reads, n.current, n.older, n.none, n.cameras, n.passes, n.copies};
    hos_log("direct patch depth grid: %.2f reads a frame (%lld of the frame before, %lld of two before, %lld of none), %.2f cameras, "
            "%.2f grid passes and %.2f camera copies a frame",
            (now[0] - last[0]) / frames, (long long)(now[1] - last[1]), (long long)(now[2] - last[2]), (long long)(now[3] - last[3]),
            (now[4] - last[4]) / frames, (now[5] - last[5]) / frames, (now[6] - last[6]) / frames);
    for (int i = 0; i < 7; i++) last[i] = now[i];
}
