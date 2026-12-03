/* Game patch: gsys's GPU culling lists of OoT's culling objects (docs/direct/engine-classes.md, "The gsys GPU culling
   lists"): the indirect records in Vulkan's layout. The lists live in the GPU heap's CPU-cached pools, which the CPU and
   the GPU share (renderer/api/nvn_pool_role.h): the game's own flips, reads and resets run as they are. NVN reads an
   indirect mesh-draw record as {count, first}, Vulkan as {x, y, z} (docs/direct/task-mesh.md): after cull_gpu_lists_reset
   zeroed the records of the copies it made current, their y and z are set to 1 (a dispatch record's fourth word to 0), so
   the culling shaders' counts in x are valid Vulkan records. actor_records_read_b's own indirect records (CPU data) get
   y = z = 1 where the game leaves both 0.

   Check that it applies: the 600-present line "direct patch culling lists". */
#include <stddef.h>
#include <string.h>
#include "patches.h"
#include "os.h"
#include "rx_nvn.h"
#include "image_symbols.h"
#include "spine_check.h"
#include "../../../hrhost/hr_host.h"

const hr_host_api *frame_spine(void);   /* frame_spine.c */

/* the game's objects in guest memory; a uint64_t field holds a guest address */
typedef struct { uint32_t count, offset, size; } Member;   /* a declared member */
typedef struct { uint64_t members; } Decl;
typedef struct {              /* agl::UniformBlock (agl::ShaderStorageBlock), 0x90 bytes */
    uint64_t vtable, _08;
    uint64_t decl;            /* Decl */
    uint64_t cpu;             /* the CPU address of the block (report_reader_b: of its current copy) */
    uint64_t offset;          /* in its memory */
    uint64_t _28, pool;
    uint64_t mem;             /* the GPUMemBlockBase: [+0x10] its owner, whose [+0x100] is the CPU base */
    uint32_t size, _44;
    uint16_t elements;
    uint8_t copy;             /* the current copy in the high nibble */
    uint8_t _4b[0x88 - 0x4b];
    uint32_t ssb_align;       /* (ShaderStorageBlock) */
    uint32_t _8c;
} Block;
typedef struct {              /* a culling list: a ring of single-copy blocks */
    uint8_t first;            /* (gather lists: 1 = two more counts) */
    uint8_t _01[0x13];
    uint32_t copies, cur, _1c;
    uint32_t ring_n, _24;
    uint64_t ring;            /* Block[ring_n] */
    uint32_t count, head;     /* the game's reads of the copy the GPU filled */
    uint32_t value;
} List;
typedef struct {              /* report_reader_b's header list */
    uint32_t all, _04;        /* 1: the second member's three counts are read too */
    Block ubo;                /* two copies */
    uint32_t counts[5];
} Header;
typedef struct { uint32_t w[4]; } Record;
_Static_assert(offsetof(Block, cpu) == 0x18 && offsetof(Block, mem) == 0x38 && offsetof(Block, copy) == 0x4a &&
               offsetof(Block, ssb_align) == 0x88 && sizeof(Block) == 0x90, "Block");
_Static_assert(offsetof(List, copies) == 0x14 && offsetof(List, ring) == 0x28 && offsetof(List, value) == 0x38, "List");
_Static_assert(offsetof(Header, ubo) == 8 && offsetof(Header, counts) == 0x98, "Header");

#define M(n) (1u << (n))
enum { LIST, HEADER };
static const struct list_op {
    uint8_t kind;
    uint16_t at;          /* offset in object a */
    uint16_t records;     /* members the game resets that are mesh draw records */
    uint8_t dispatch;     /* the first record a dispatch record */
} ops[] = {   /* the lists cull_gpu_lists_reset resets (the list at 0xb8 never is) */
    {LIST, 0x000, M(0), 0},
    {LIST, 0x180, M(0), 0},   /* (cull_gpu_list_reset_one) */
    {LIST, 0x1b8, M(0), 0},
    {LIST, 0x030, M(0) | M(2) | M(4) | M(6) | M(8), 0},
    {LIST, 0x068, 0, 1},
    {LIST, 0x090, 0, 1},
    {LIST, 0x0e0, 0, 1},
    {LIST, 0x108, M(0) | M(2) | M(4), 0},
    {LIST, 0x140, M(0) | M(2) | M(4), 0},
    {HEADER, 0x1f0, 0, 0}, {HEADER, 0x2a0, 0, 0}, {HEADER, 0x350, 0, 0},
    {HEADER, 0x400, 0, 0}, {HEADER, 0x4b0, 0, 0}, {HEADER, 0x560, 0, 0},   /* (report_reader_b) */
    {LIST, 0x608, 0, 1},
};
#define NOPS (sizeof ops / sizeof ops[0])

/* the blocks' virtual methods the game calls, as the game compares them (its GOT's words): +0x28 the alignment
   (ShaderStorageBlock's f_80365940, UniformBlock's f_8002a580: 0x100), +0x40 the invalidate (f_834bc140, empty) */
#define SSB_ALIGN CODE_PTR(f_ssb_alignment_get)
#define UBO_ALIGN CODE_PTR(f_ubo_alignment_get)
#define NO_INVALIDATE CODE_PTR(f_ssb_invalidate_none)

static struct { volatile int64_t resets, fixed; } n;

static void *at(uint64_t a, uint64_t size) {
    if (!hos_guest_range(a, size)) hos_fatal_lr(0, "culling lists: 0x%llx outside guest memory", (unsigned long long)a);
    return GP(a);
}
static uint64_t block_at(const List *l, uint32_t i) { return l->ring + (uint64_t)i * sizeof(Block); }
static uint32_t cur(const List *l) { return l->cur < l->ring_n ? l->cur : 0; }
static Block *block(const List *l) { return at(block_at(l, cur(l)), sizeof(Block)); }
static uint64_t member(const Block *b, uint64_t base, int m) {
    const Decl *d = at(b->decl, sizeof(Decl));
    return base + ((const Member *)at(d->members + (uint64_t)m * sizeof(Member), sizeof(Member)))->offset;
}
static uint64_t record(const Block *b, int m) { return member(b, b->cpu, m); }
static void methods(const Block *b, uint64_t align) {
    const uint64_t *vt = at(b->vtable, 0x48);
    if (vt[5] != align || vt[8] != NO_INVALIDATE)
        hos_fatal_lr(0, "culling lists: a block's methods are 0x%llx 0x%llx, not the alignment and the empty invalidate",
                     (unsigned long long)vt[5], (unsigned long long)vt[8]);
}

/* a header's copy: its memory's CPU base + offset + the aligned size x copy x elements */
static uint64_t header_copy(const Header *h, uint32_t copy) {
    const Block *u = &h->ubo;
    const uint32_t align = ((const uint64_t *)at(u->vtable, 0x30))[5] == SSB_ALIGN ? u->ssb_align : 0x100;
    uint64_t base = u->mem ? *(uint64_t *)at(u->mem + 0x10, 8) : 0;
    if (base) base = *(uint64_t *)at(base + 0x100, 8);
    if (!base) hos_fatal_lr(0, "culling lists: a header list has no memory");
    return base + u->offset + (uint64_t)((u->size + align - 1) & -align) * (copy * u->elements);
}
static uint32_t header_cur(const Header *h) { return (h->ubo.copy >> 4) & 1; }
/* a header's four dispatch records: the first member's, the second member's three */
static uint64_t header_record(const Header *h, uint64_t base, int i) {
    return i ? member(&h->ubo, base, 1) + (uint64_t)(i - 1) * sizeof(Record) : member(&h->ubo, base, 0);
}

/* a mesh draw record {x, 1, 1, w3}, a dispatch record {x, 1, 1, 0}: Vulkan's indirect layout, x the game's */
static void mesh_record(uint64_t a) {
    Record *r = at(a, sizeof(Record));
    r->w[1] = 1, r->w[2] = 1;
}
static void dispatch_record(uint64_t a) {
    mesh_record(a);
    ((Record *)at(a, sizeof(Record)))->w[3] = 0;
}

/* the records of the copies cull_gpu_lists_reset made current: Vulkan's y and z */
static void give_vulkan_records(uint64_t obj) {
    for (size_t i = 0; i < NOPS; i++) {
        const struct list_op *o = &ops[i];
        if (o->kind == HEADER) {
            const Header *h = at(obj + o->at, sizeof(Header));
            const uint64_t align = ((const uint64_t *)at(h->ubo.vtable, 0x30))[5];
            methods(&h->ubo, align == SSB_ALIGN ? SSB_ALIGN : UBO_ALIGN);
            const uint64_t base = header_copy(h, header_cur(h));
            for (int r = 0; r < 4; r++) dispatch_record(header_record(h, base, r));
            continue;
        }
        const List *l = at(obj + o->at, sizeof(List));
        if (!l->ring_n || l->ring_n > 2) hos_fatal_lr(0, "culling lists: list 0x%x of object a has %u blocks", o->at, l->ring_n);
        const Block *b = block(l);
        methods(b, SSB_ALIGN);
        for (int m = 0; m < 12; m++)
            if (o->records & M(m)) mesh_record(record(b, m));
        if (o->dispatch) dispatch_record(record(b, 0));
    }
}

/* what cull_gpu_lists_reset writes: the object and the start of the copies it makes current */
static void check_places(uint64_t obj) {
    enum { OBJECT = 0x638, START = 0x100 };
    spine_check_state_add("the lists", obj, OBJECT);
    for (size_t i = 0; i < NOPS; i++) {
        if (ops[i].kind == HEADER) {
            const Header *h = at(obj + ops[i].at, sizeof(Header));
            const uint64_t base = header_copy(h, 1 - header_cur(h));
            spine_check_state_add("a placement's first record", header_record(h, base, 0), sizeof(Record));
            spine_check_state_add("a placement's three records", header_record(h, base, 1), 3 * sizeof(Record));
            continue;
        }
        const List *l = at(obj + ops[i].at, sizeof(List));
        const uint32_t next = l->copies > 1 ? 1 - l->cur : l->cur;
        const Block *b = at(block_at(l, next < l->ring_n ? next : 0), sizeof(Block));
        spine_check_state_add("a list's start", b->cpu, b->size < START ? b->size : START);
    }
}

/* cull_gpu_lists_reset (cull_frame_begin, once a frame), x0 culling object a: the game flips each list, reads the counts of
   the copy now current and zeroes it; then that copy's records are given Vulkan's y and z. With hr.spine libs' function, which writes them so itself */
PATCH_FUNC(0x80361c80, word(0xd503237f), body(0x22d8228b3a3f672d), aapcs, none, cull_lists_reset, orig, as(x0, obj)) {
    const hr_host_api *api = frame_spine();
    if (api) {
        const int checked = spine_check_state_begin();
        if (checked) {
            check_places(obj);
            guest_orig(orig, obj);
            give_vulkan_records(obj);
            spine_check_state_libs();
        }
        api->spine_foliage_lists_reset(GP(obj));
        if (checked) spine_check_state_end("foliage lists' reset");
        return;
    }
    guest_orig(orig, obj);
    give_vulkan_records(obj);
    os_atomic_inc(&n.resets);
}

/* actor_records_read_b (object b's CPU-built indirect mesh records, in f_80c5f870's pool), after its three records
   {0, n, n, 0} (x8 the first): n = 0 becomes 1, Vulkan's y and z */
PATCH_AT(0x82c1d4c8, word(0xb9402a68), before, none, cull_lists_cpu_records, as(x8, rec)) {
    for (int i = 0; i < 3; i++) {
        Record *r = at(rec + (uint64_t)i * sizeof(Record), sizeof(Record));
        if (!r->w[1] && !r->w[2]) r->w[1] = 1, r->w[2] = 1, os_atomic_inc(&n.fixed);
    }
}

void cull_lists_log(double frames) {
    static int64_t last[2];
    const int64_t now[2] = {n.resets, n.fixed};
    hos_log("direct patch culling lists: %.2f resets given Vulkan's record layout, %.2f CPU records given y = z = 1 a frame",
            (now[0] - last[0]) / frames, (now[1] - last[1]) / frames);
    for (int i = 0; i < 2; i++) last[i] = now[i];
}
