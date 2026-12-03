/* Game patch: the foliage (docs/graphics/seam/nvn-ownership.md, section E): with hr.spine, libs' functions instead of the
   game's. Off: the game's own functions. With hr.spine_check=1 both run from the same state and what they write is
   compared (spine_check.h) */
#include "hos.h"
#include "os.h"
#include "patches.h"
#include <string.h>
#include "image_symbols.h"
#include "spine_check.h"
#include "../../../hrhost/hr_host.h"

const hr_host_api *frame_spine(void);               /* frame_spine.c */
void cull_lists_check_places(uint64_t objects);     /* cull_lists.c */

/* ---- the grass and the trees at the frame's start (gsys::FoliageScene): the counters, what the GPU cut and gathered, the
   next cut. What game logic reads is in it: the cuts' messages, the units' cut flags, the gathered things and plants */
/* (gsys::StorageBlockList: +0xc the copies, +0x10 the current one, +0x20 the blocks: the one that will be current) */
static uint64_t next_block(uint64_t list) {
    const uint32_t cur = G32(list + 0x10), next = G32(list + 0xc) > 1 ? 1 - cur : cur;
    return G64(list + 0x20) + 0x90 * (uint64_t)(next < G32(list + 0x18) ? next : 0);
}
static uint32_t at_most(uint32_t a, uint32_t b) { return a < b ? a : b; }
static void add_block_start(const char *name, uint64_t list, uint32_t size) {
    const uint64_t block = next_block(list);
    spine_check_state_add(name, G64(block + 0x18), at_most(G32(block + 0x40), size));
}
/* (a message pool: its ring's slots, its messages) */
static void add_messages(const char *name, uint64_t pool, uint32_t size) {
    spine_check_state_add(name, G64(pool + 8), 16 * G32(pool));
    spine_check_state_add(name, G64(pool + 0x28), size * G32(pool));
}
/* (a record pool: its index of the records in use, and the records, used and free) */
static void add_records(const char *name, uint64_t pool, uint32_t size) {
    const uint32_t count = G32(pool), capacity = G32(pool + 4);
    uint64_t low = ~0ull, high = 0;
    for (uint32_t i = 0; i < count && i < capacity; i++) {
        const uint64_t r = G64(G64(pool + 8) + 8 * (uint64_t)i);
        if (r && r < low) low = r;
        if (r > high) high = r;
    }
    uint32_t k = 0;
    for (uint64_t r = G64(pool + 0x10); r && k < capacity; r = G64(r), k++) {
        if (r < low) low = r;
        if (r > high) high = r;
    }
    spine_check_state_add(name, G64(pool + 8), 8 * capacity);
    if (high) spine_check_state_add(name, low, (uint32_t)(high - low) + size);
}
static void check_scene(uint64_t scene) {
    const uint64_t random = G64(*(const uint64_t *)IMG_PTR(0x84c9df08)), receiver = G64(scene + 0x18);
    spine_check_state_add("the scene", scene, 0x3f8);
    spine_check_state_add("the scene's units and lists", scene + 0x598, 0xf98 - 0x598);
    /* (other threads draw too: only when plants are taken by chance, as more than 128 were cut) */
    const uint64_t gathered = next_block(scene + 0x80 + 8);
    if (G32(G64(gathered + 0x18) + G32(G64(G64(gathered + 0x10)) + 12 + 4)) > 128) spine_check_state_add("the random numbers", random, 0x10);
    if (receiver) {
        spine_check_state_add("the receiver's ring", receiver + 0x80, 0x38);
        spine_check_state_add("the receiver's cut plants", receiver + 0x1b8, 1);
        add_messages("a cut's message", receiver + 0x80, 0x20);
    }
    add_messages("a cut asked for", scene + 0x20, 0x3c);
    add_block_start("the cut block", scene + 0x58, 0x1100);
    for (int kind = 0; kind < 2; kind++) {
        const uint64_t tasks = scene + 0x3f8 + 0x98 * (uint64_t)kind, unit = scene + 0x598 + 0x48 * (uint64_t)kind;
        for (uint32_t i = 0; i < G32(tasks + 0x70); i++) spine_check_state_add("a unit's flags", G64(G64(tasks + 0x78) + 8 * (uint64_t)i) + 0xc, 4);
        if ((G32(scene + 8) & 1) && !G32(unit + 0x10) && G64(unit + 0x40)) {
            const uint32_t next = 1 - G32(unit + 0x1c);
            const uint64_t list = G64(unit + 0x40) + 0x28 * (uint64_t)(next < G32(unit + 0x38) ? next : 0);
            const uint32_t cur = G32(list + 0x10);
            const uint64_t block = G64(list + 0x20) + 0x90 * (uint64_t)(cur < G32(list + 0x18) ? cur : 0);
            spine_check_state_add("the units' block", G64(block + 0x18), at_most(G32(block + 0x40), 0x10100));
        }
    }
    static const uint16_t counters[] = {0x6b8, 0x6f8, 0x968, 0xa98, 0xbc8, 0xcf8, 0xe28, 0xf58};
    for (int i = 0; i < 8; i++) add_block_start("a list's counters", scene + counters[i] + 0x18, 0x60);
    for (int i = 0; i < 3; i++) {
        const uint64_t gather = scene + 0x80 + 0x128 * (uint64_t)i;
        const uint64_t block = next_block(gather + 8);
        for (int m = 0; m < 12; m++) spine_check_state_add("the gathered things' counts", G64(block + 0x18) + G32(G64(G64(block + 0x10)) + 12 * (uint64_t)m + 4), 4);
        for (int b = 0; b < 2; b++) {
            add_records("a gathered thing", gather + 0x68 + 0x20 * (uint64_t)b, 0x4c);
            add_records("a gathered point", gather + 0xe8 + 0x20 * (uint64_t)b, 0x28);
        }
        spine_check_state_add("the things' keys", G64(gather + 0xa8), 8 * G32(gather + 0xb4));
        const uint32_t plants = G32(gather + 0xb8) < 2 ? G32(gather + 0xb8) : 0;
        spine_check_state_add("the cut plants", G64(gather + 0xc8 + 0x10 * (uint64_t)plants + 8), 0x44 * G32(gather + 0xc8 + 0x10 * (uint64_t)plants));
    }
}

/* (a context of a view: the uniform blocks' copies it writes) */
static void check_contexts(uint64_t context) {
    for (uint32_t i = 0; i < G32(context + 0x298); i++) {
        const uint64_t view = G64(context + 0x2a0) + 0x498 * (uint64_t)i;
        for (uint32_t k = 0; k < G32(view + 0x480); k++) {
            const uint64_t block = G64(view + 0x488) + 0x88 * (uint64_t)k;
            spine_check_state_add("a view's block", block, 0x88);
            const uint64_t memory = G64(block + 0x38) ? G64(G64(block + 0x38) + 0x10) : 0;
            if (!memory || !G64(memory + 0x100)) continue;
            const uint32_t size = G32(block + 0x40), copy = (*(const uint8_t *)GP(block + 0x4a) >> 4) ^ 1;
            spine_check_state_add("a view's constants", G64(memory + 0x100) + G64(block + 0x20) + (uint64_t)((size + 0xff) & ~0xffu) * copy * *(const uint16_t *)GP(block + 0x48), size);
        }
    }
}
static void check_context(uint64_t context) {
    spine_check_state_add("the context", context + 0x118, 0x27);
    spine_check_state_add("the context's numbers", context + 0x2a3c, 0x54);
    spine_check_state_add("the frame's argument", context + 0x2a98, 0x38);
    spine_check_state_add("the query's ring", context + 0x2af8, 0x28);
    spine_check_state_add("the addresses' block", context + 0x2a8, 0x88);
    const uint64_t block = context + 0x2a8, memory = G64(block + 0x38) ? G64(G64(block + 0x38) + 0x10) : 0;
    if (memory && G64(memory + 0x100)) {
        const uint32_t size = G32(block + 0x40), copy = (*(const uint8_t *)GP(block + 0x4a) >> 4) ^ 1;
        spine_check_state_add("the addresses", G64(memory + 0x100) + G64(block + 0x20) + (uint64_t)((size + 0xff) & ~0xffu) * copy * *(const uint16_t *)GP(block + 0x48), size);
    }
    check_contexts(context);
    check_scene(G64(context + 0x338));
    cull_lists_check_places(G64(context + 0x340));
}

/* ---- the foliage's frame start (gsys::FoliageCullContext): the scene, the GPU lists, the views' constants, the gather
   query's result */
PATCH_FUNC(0x805879e0, word(0xd503237f), body(0x5ed4ff0e5a85294b), aapcs, none, spine_foliage_frame_begin, orig, as(x0, context), as(x1, views), as(w2, count)) {
    const hr_host_api *api = frame_spine();
    if (!api) {
        guest_orig(orig, context, views, count);
        return;
    }
    static volatile int32_t n, cuts;
    const int32_t k = os_atomic_inc(&n);
    if (k % 10000 == 1) hos_log("frame spine: cull_frame_begin: %d calls by libs", k);
    const uint64_t cut = next_block(G64(context + 0x338) + 0x58);
    const uint32_t cut_count = G32(G64(cut + 0x18) + G32(G64(G64(cut + 0x10)) + 4 * 12 + 4));
    const int checked = spine_check_state_begin();
    if (checked) {
        check_context(context);
        guest_orig(orig, context, views, count);
        spine_check_state_libs();
    }
    api->spine_foliage_frame_begin(GP(context), views ? GP(views) : NULL, (int32_t)count);
    if (checked) spine_check_state_end("foliage's frame start");
    if (cut_count && os_atomic_inc(&cuts) <= 20) hos_log("frame spine: the grass cut record: %u cuts read back", cut_count);
}

/* ---- the foliage's draws (gsys::FoliageDrawer): the delegate of their shapes, which calls its object's member function.
   The member function of all the drawers is one; the delegates of other classes run the game's */
/* (a delegate: +8 the object, +0x10 the function, +0x18 the function's kind) */
PATCH_FUNC(0x82c015e0, word(0xd503237f), body(0x7127bc6a47a7f827), aapcs, none, spine_foliage_shape_draw, orig, as(x0, delegate), as(x1, draw)) {
    const hr_host_api *api = frame_spine();
    if (!api || !G64(delegate + 8) || G64(delegate + 0x18) || G64(delegate + 0x10) != *(const uint64_t *)IMG_PTR(0x84ca3008)) {
        guest_orig(orig, delegate, draw);
        return;
    }
    static volatile int32_t n;
    const int32_t k = os_atomic_inc(&n);
    if (k % 1000000 == 1) hos_log("frame spine: the foliage's draws: %d by libs", k);
    api->spine_foliage_draw_shape(GP(G64(delegate + 8)), GP(draw));
}
