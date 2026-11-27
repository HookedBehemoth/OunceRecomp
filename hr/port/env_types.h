// Verified against 0x80494700 .. 0x8049972c (the offsets, widths and strides the files above use) by line on 2026-11-27: 0 deviations fixed
// The inputs and outputs of scene_env_procedural_update 0x80494700 (hr/port/env_procedural_update.cpp and the
// sub-step files env_procedural_*.cpp, env_param_*.cpp), as plain structs.
//
// Most of the objects are read or written at dozens of offsets, so they are kept as byte images addressed by the
// engine offset (EnvMem: f(0xd94) is the float at +0xd94), with the engine pointers they hold as explicit members
// named q<offset>. Owners, per object:
//   EnvScene   a0 of scene_env_procedural_update: the scene environment (game logic: scene_env_wm_apply 0x803da7d0 and
//              wm_mgr_update 0x803ec480 write most scalars; the items at +0x990 are the c6 env blocks)
//   EnvFrame   [a1+0]: the frame / renderer context (game logic + engine)
//   EnvView    [a1+8]: the view (engine)
//   EnvCamera  [view+0x18] + n*0x480: the camera records (engine; the view block's source)
//   EnvItem    [scene+0x990] + i*0x8d0: the per-view environment item; item+0x1f0.. is gsys_environment (c6), so
//              the c6 word at +X is item +X-0x1f0 (docs/graphics/blocks-environment.md)
//   EnvSky     [scene+0xc98] / [scene+0xca0]: the sky state, source and per-frame copy (game logic / file)
//   EnvParamNode  the parameter objects ([[scene+0xd28]+0x150] and the nodes below it; game logic, from files)
//   EnvGlobals the guest globals read through pointers (g_84c9e740 the player/focus object, g_84c9e8a0, g_84c9e180,
//              g_84c9e898, g_84c9e090, g_84c9e870, g_84ca0448)
#pragma once

#include <cstdint>
#include <cstring>

namespace hr::port {

/// A byte image addressed by engine offsets (little-endian, as the guest)
template <uint32_t N>
struct EnvMem {
    alignas(16) uint8_t b[N] = {};

    float f(uint32_t o) const { float v; std::memcpy(&v, b + o, 4); return v; }
    uint32_t w(uint32_t o) const { uint32_t v; std::memcpy(&v, b + o, 4); return v; }
    int32_t sw(uint32_t o) const { int32_t v; std::memcpy(&v, b + o, 4); return v; }
    uint64_t q(uint32_t o) const { uint64_t v; std::memcpy(&v, b + o, 8); return v; }
    uint16_t h(uint32_t o) const { uint16_t v; std::memcpy(&v, b + o, 2); return v; }
    uint8_t u8(uint32_t o) const { return b[o]; }
    void setf(uint32_t o, float v) { std::memcpy(b + o, &v, 4); }
    void setw(uint32_t o, uint32_t v) { std::memcpy(b + o, &v, 4); }
    void setq(uint32_t o, uint64_t v) { std::memcpy(b + o, &v, 8); }
    void set8(uint32_t o, uint8_t v) { b[o] = v; }
};

struct EnvParamNode;
struct EnvParamObject;  // opaque: the object a link's control block points at (cast by its vfunc 0)

/// The parameter types the walks cast to. All the 0x80494700 walk sites but two name the guarded static
/// g_84ca99b8 / g_84ca99e0 / g_84ca99f0 (each set to g_84c9dbd8 + 0x10 under its guard; one type, three statics,
/// C: 0x80497634, 0x831c89e4, 0x804994a8); the handle's nodes use g_84c9e838 (= g_84c9e848 + 0x10, C: 0x80495ca0);
/// the shadow record's caster g_84c9fea0 (= g_84c9feb0 + 0x10, C: 0x80495be8).
enum class EnvParamType : uint8_t { Dbd8, E848, Feb0 };

/// HOOK (virtual: the object's vfunc 0, called as (object, &type static)): the object as a node of that type, or
/// null. The guard's first-time init (__cxa_guard_acquire / release) has no effect on the result.
const EnvParamNode* hook_env_param_cast(const EnvParamObject* object, EnvParamType type);

/// A link's control block (node+0x18 points at it)
struct EnvParamLink {
    const EnvParamObject* q00 = nullptr;  // the parent object; null: dead
    uint32_t w0c = 0;                     // the parent's generation
};

/// A group of nodes in a list (the embedded list head at node+0x48 / +0x200, and each next group)
struct EnvParamGroup {
    uint32_t w08 = 0;                        // the node count
    EnvParamNode* const* q10 = nullptr;      // the nodes
    const EnvParamGroup* q18 = nullptr;      // the next group
};

/// A parameter node. The scalar fields the code reads are in the image (offset < 0x400); the pointers and the
/// embedded groups are members.
struct EnvParamNode : EnvMem<0x400> {
    uint64_t q10 = 0;                        // non-zero: has a parent link
    const EnvParamLink* q18 = nullptr;       // the link's control block
    uint32_t w20 = 0;                        // the link's generation
    const EnvParamNode* q38 = nullptr;       // the fog-set node ([P+0x1d6 walk]+0x38, C: 0x80495f24)
    EnvParamGroup g48;                       // the light/fog node list head (f_80499730 returns node+0x48)
    const void* q168 = nullptr;              // the height map source (N+0x168, C: 0x80495d14)
    EnvParamGroup g200;                      // the handle node's list head (f_804946a0 returns node+0x200)
};

/// The handle object [[g_84c9e8a0]+0x38] (H below; game logic: a referenced parameter resource)
struct EnvHandle {
    const EnvParamObject* q150_object = nullptr;  // as cast by vfunc 0 (C: 0x80495448)
    const EnvParamNode* q150 = nullptr;           // the same pointer as a node (the walks start here)
    uint32_t w164 = 0;                            // the reference count (ldadd / cas)
    char* q38 = nullptr;                          // the name buffer
    int32_t w40 = 0;                              // the buffer size (the name is cut at q38[w40 - 1])
};

/// The release queue [*g_84ca0448] (Q): a ring of 64-bit name hashes
struct EnvReleaseQueue {
    const void* q18 = nullptr;    // the filter object (vfunc +0x20 says whether H's release is queued)
    int32_t w60 = 0;              // capacity (a power of two: the slot is head & (cap - 1))
    uint64_t* q68 = nullptr;      // the ring
    int32_t w70 = 0;              // head (written by CAS)
    int32_t w74 = 0;              // tail
};

/// A table 2 object of the hash table (0x40 bytes in the guest; vtable at +0)
struct EnvHashObj {
    const void* vtable = nullptr;    // +0x00 (vfunc +0x20: the ready count, hook_table2_ready)
    const uint32_t* q28 = nullptr;   // +0x28 → the value word
};

/// The hash table *[g_84c9e180] (T): two open-addressing tables keyed by 32-bit hash
struct EnvHashTable {
    const uint8_t* q18 = nullptr;    // table 1 values, 0x18 bytes each
    uint32_t w10 = 0;                // table 1 value count
    const uint32_t* q20 = nullptr;   // table 1 slots: {key, value index} pairs
    uint32_t w2c = 0;                // table 1 slot count
    const EnvHashObj* q78 = nullptr; // table 2 objects (index i: the guest's q78 + i * 0x40)
    uint32_t w70 = 0;                // table 2 object count
    const uint32_t* q80 = nullptr;   // table 2 slots
    uint32_t w8c = 0;                // table 2 slot count
};

/// The camera record ([view+0x18] + n * 0x480)
struct EnvCamera : EnvMem<0x480> {};

/// The sky state (c98 / ca0)
struct EnvSky : EnvMem<0xc00> {
    const uint8_t* q528 = nullptr;   // the sky fog settings (b+0, b+2, f+0xb74)
};

/// The environment item (0x8d0 bytes; the procedural struct is at +0x20, c6 at +0x1f0)
struct EnvItem : EnvMem<0x8d0> {
    const void* q08 = nullptr;       // phase 4's argument 3; [q08]+0x38 / +0x40 the fallback light position
    const void* q10 = nullptr;       // phase 4's argument 4
    float q08_f38[3] = {};           // f[[item+8]+0x38], +0x3c, w+0x40 (read only when q08 is set)
};

/// The view (a1[8])
struct EnvView : EnvMem<0x5600> {
    const EnvCamera* q18 = nullptr;  // the camera records
    const void* q600 = nullptr;      // the view's state V (w+0x14, w+0x2c, w+0x114, w+0x12c)
    EnvMem<0x130> v600;              // *q600 (valid when q600)
};

/// The frame / context (a1[0]); records are indexed by the view index, clamped to 0 when out of range
struct EnvFrame : EnvMem<0x3c00> {
    // +0x130 w count, +0x138 records
    uint32_t w130 = 0;
    EnvMem<0x5548>* q138 = nullptr;
    struct ShadowRecPtrs {
        const void* q5f0 = nullptr;          // C (h+0x8a, q+0x80, q+0x1f0 → q+0x160, q+0x78 → the light transform)
        EnvMem<0x90>* q5f0_mem = nullptr;     // *q5f0 (h+0x8a, q+0x80, q+0x1f0)
        const void* q5f0_q80 = nullptr;       // [q5f0+0x80]
        const void* q5f0_q1f0 = nullptr;      // [q5f0+0x1f0]
        const void* q5f0_q1f0_q160 = nullptr; // [[q5f0+0x1f0]+0x160]
        const float* q5f0_q78 = nullptr;      // [q5f0+0x78]: the light transform (f+8..+0x34), null: none
        uint8_t* q5f8_q100 = nullptr;         // [[rec+0x5f8]+0x100]: the light set (0x50 bytes), null: none
    };
    ShadowRecPtrs* q138_ptrs = nullptr;       // one per record
    EnvMem<0x1100>* q168 = nullptr;           // the light list (f+0x1008..+0x10a8)
    uint32_t w0d58 = 0;
    EnvMem<0x15d0>* q0d60 = nullptr;          // frame+0xd60 records (q+0x378 → 3 floats; +0x398 f_80494020's arg)
    const float* const* q0d60_q378 = nullptr; // [rec+0x378] per record
    const EnvMem<0x530>* q0cf8 = nullptr;     // f+0x528
    const EnvMem<0x1200>* q1a58 = nullptr;    // b+0x148, b+0x10e0, f+0x208, f+0x268
    EnvMem<0x2c0>* q1a70 = nullptr;           // w+0x1c0, q+0x1c8 (records 0x140: f+0x128), w+0x278
    const EnvMem<0x140>* q1a70_rec = nullptr; // [q1a70+0x1c8] records
    EnvMem<0x2c0>* q1b28 = nullptr;           // b+0x2b0
    struct ViewRecs { uint32_t w08; EnvMem<0x53d8>* q10; };
    ViewRecs* q1b70 = nullptr;                // w+8 count, q+0x10 records 0x53d8 (w+4 flags)
    uint32_t w3278 = 0;
    EnvMem<0x830>* q3280 = nullptr;           // records 0x830 (b+0x810)
    const EnvMem<0xb40>* q30f0 = nullptr;     // w+0xb30
};

/// The guest globals (pointers already dereferenced)
struct EnvGlobals {
    const EnvMem<0x300>* player = nullptr;           // *[g_84c9e740] (G): f+0x29c..+0x2ac, b+0x2e5
    const void* e8a0 = nullptr;                      // *[g_84c9e8a0] (X)
    EnvHandle* e8a0_q38 = nullptr;                   // [X+0x38] (H), null: none
    const EnvHashTable* e180 = nullptr;              // *[g_84c9e180] (T)
    const EnvMem<0x4d8>* e898 = nullptr;             // *[g_84c9e898]: b+0x4d2
    const void* e090 = nullptr;                      // *[g_84c9e090], null: none
    const void* e090_q68 = nullptr;                  // [*g_84c9e090 + 0x68]: the event name string object
    char* e090_q68_q08 = nullptr;                    // its buffer [+8]
    int32_t e090_q68_w10 = 0;                        // its size [+0x10]
    const void* e870 = nullptr;                      // *[g_84c9e870]: f_8048fee0's a0
    EnvReleaseQueue* a0448 = nullptr;                // *[g_84ca0448]
    const void* cb5848 = nullptr;                    // *[g_84cb5848] (the caster fallback)
    const void* c9dee0 = nullptr;                    // [g_84c9dee0] (f_8007b3c0's a5)
    const void* ca9d50 = nullptr;                    // [g_84ca9d50] (f_8007b3c0's a6)
    bool name_is_literal = false;                    // e090_q68_q08 == &"Dm_SY_Ocarina" (g_83cb8b71)
};

/// The scene environment (a0). Scalars by offset in the image; the engine pointers as members.
struct EnvScene : EnvMem<0x1600> {
    const void* q0b28_obj = nullptr;          // [+0xb28]: w+0x10 count, q+0x18 records 0x7408 (f+0x7358, +0x7364)
    uint32_t b28_w10 = 0;
    EnvMem<0x7408>* b28_q18 = nullptr;
    EnvMem<0x100>* q0b30 = nullptr;           // [+0xb30] the sun: f+0xb0/+0xb4, w+0x8c..+0x94, w+0x10, q+0x18
    EnvMem<0x10>* b30_q18 = nullptr;          // [b30+0x18] the per-view records (0x10 bytes)
    const void* q0b60 = nullptr;              // [+0xb60] phase 3's a0
    EnvMem<0x2900>* q0b68 = nullptr;          // [+0xb68] the fluid grid (+0x2860..+0x287f, h+0x2895, w+8)
    const void* q0b78_obj = nullptr;          // [+0xb78]: w+8 count, q+0x10 records 0x28 (f+0)
    uint32_t b78_w08 = 0;
    const EnvMem<0x28>* b78_q10 = nullptr;
    const EnvMem<0x30>* q0b90 = nullptr;      // [+0xb90] f+0x18, f+0x28
    const void* q0ba0 = nullptr;              // [+0xba0]
    EnvMem<0xc30>* q0ba8 = nullptr;           // [+0xba8] the shadow settings (f+0xb88..+0xc24)
    EnvMem<0x320>* q0c00 = nullptr;           // [+0xc00] f+0x310
    EnvMem<0x40>* q0c10 = nullptr;            // [+0xc10] b+0x20..+0x2c, f+0x30/+0x34
    const void* q0c18 = nullptr;              // [+0xc18] (+0x28 the mutex, w+0x18 count, q+0x20 the blocks)
    int32_t c18_w18 = 0;
    void* const* c18_q20 = nullptr;
    EnvMem<0x1300>* q0c50 = nullptr;          // [+0xc50] volume fog (+0xe30.. the fog sets, +0x1168..+0x125c, +0x1274..)
    EnvMem<0x200>* c50_q1250 = nullptr;       // [c50+0x1250] (+0x1d0, +0x1e0)
    const EnvMem<0x1d0>* q0c58 = nullptr;     // [+0xc58] the water surface (+0x1c0..+0x1cf)
    const EnvMem<0x2a0>* q0c60 = nullptr;     // [+0xc60] f+0x29c
    EnvSky* q0c98 = nullptr;                  // [+0xc98]
    EnvSky* q0ca0 = nullptr;                  // [+0xca0]
    void* q0ca8 = nullptr;                    // [+0xca8] (w+0x1c0, q+0x1c8 records 0x388 f+0x380, b+0x1e8)
    EnvMem<0x1f0>* ca8_mem = nullptr;
    EnvMem<0x388>* ca8_q1c8 = nullptr;
    const EnvParamNode* q0d28_q150 = nullptr; // [[+0xd28]+0x150] (P): the procedural environment parameters
    const EnvParamNode* q0d50_q150 = nullptr; // [[+0xd50]+0x150]
    const void* q0ef8 = nullptr;              // [+0xef8]
    uint32_t w0988 = 0;                       // the item count
    EnvItem* q0990 = nullptr;                 // the items
    const EnvMem<0x1b0>* q09a8 = nullptr;     // [+0x9a8] the light state L (f+0x128..+0x1a0), null: none
};

}  // namespace hr::port
