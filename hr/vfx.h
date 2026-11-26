// NintendoWare Vfx3 effect files (romfs Effect/<name>.Nin_Ounce_NVN2.vsetb.byml.zs, vfx_resource_load 0x81272760): the
// outer BYML (Esets, Textures, PtclBin) and the PtclBin's emitter sets, emitters, channels, renderers, shader
// containers. A port of tools/dump/ptcl.py. Plus the game's channel hash (FarmHash64, ptcl.cityhash64), the TinyMT the
// Randomness module draws from, and the closed form of a one-time single-particle emitter (the scenes' Single_Smoke
// fog emitters), whose per-draw blocks are then known word for word.
#pragma once
#include <cstdint>
#include <cstdio>
#include <map>
#include <array>
#include <string>
#include <vector>
#include "bfsha.h"
#include "romfs.h"

namespace hr {

/// The game's channel-path hash (f_80882590 `cityhash64`): FarmHash64 (farmhashxo::Hash64; up to 256 bytes)
uint64_t farmhash64(const void* data, size_t n);
inline uint64_t farmhash64(const std::string& s) { return farmhash64(s.data(), s.size()); }

/// nn::util::TinyMt (tinymt32, parameters 0x8f7011ee / 0xfc78ff1f / 0x3793fdff), as vfx_random_seed 0x814e6a10 inits
/// it; f01 = vfx_random_f32 0x814e6a70: (u32 >> 8) / 2^24; f11 = 2 f01 - 1 (vfx_random_f32_signed 0x814e6ac0)
struct TinyMt {
    uint32_t s[4] = {};
    void init(uint32_t seed);
    uint32_t u32();
    float f01() { return (float)(u32() >> 8) * (1.0f / 16777216.0f); }
    float f11() { return 2.0f * f01() - 1.0f; }
};

/// A channel (ChannelResData): the hash, the descriptor's fields and, for a constant kind (< 0x33), its value
struct VfxChannel {
    uint64_t hash = 0;
    uint32_t type = 0, offset = 0, kind = 0;   // (type: 0 float, 1 float2, 2 float3, 3 float4, 6 int, 7 bool)
    bool constant = false;
    float f[4] = {};                           // (float kinds: the components; int / bool: f[0] too)
    uint32_t u = 0;                            // (int / bool kinds)
};

/// A renderer module (Vfx2ParticleRenderer and the others): its type, the three name tables and its render state
/// (vfx_particle_renderer_res_init 0x8128e0c0: the "<emitter>/<type>/<path>" channels; -1: the channel is absent)
struct VfxRenderer {
    std::string type;
    std::vector<std::pair<std::string, uint64_t>> variations;     // ("_0", "_1" -> the draw container's key)
    std::vector<std::pair<std::string, std::string>> textures;    // (sampler name -> texture GUID string)
    std::string mesh;                                              // (ParticleMesh -> static mesh GUID string)
    /// Per texture (textures' order): the channels "<sampler>/WrapTypeU", "/WrapTypeV", "/WrapTypeW", "/FilterType"
    /// (vfx_particle_renderer_res_init 0x8128e9f4..0x8128eb2c, under the renderer's prefix; -1 absent)
    std::vector<std::array<int, 4>> sampler;
    int blend_enabled = -1, blend_type = -1, ztest = -1, zfunc = -1, zwrite = -1, surface = -1, draw_pass = -1, rendering = -1;
};

struct VfxEmitter {
    std::string name;
    std::vector<VfxChannel> channels, instance, particle;   // (+0x08 the main list, +0x18 the s11 block, +0x28 the record)
    std::vector<std::string> modules;
    std::vector<VfxRenderer> renderers;
    std::vector<uint64_t> compute;   // (+0x60: the compute container's key per variation name)
    uint32_t storage = 0, instance_size = 0, stride = 0;   // (+0x78, +0x7c, +0x80)
    /// The channel "<name>/<path>" in any of the three lists; null: none
    const VfxChannel* find(const std::string& path) const;
    /// The same in one list (a name can be in two: RandomMomentum/RandomMomentum is a main-list parameter and a record field)
    const VfxChannel* find_in(const std::vector<VfxChannel>& list, const std::string& path) const;
};

struct VfxEset {
    std::string name;
    std::vector<VfxEmitter> emitters;
    std::vector<VfxChannel> channels;   // (EmitterSetResData +0x18: "<Module>/<Channel>" (no eset prefix), e.g. BoundingSphereInfo)
    const VfxChannel* find(const std::string& path) const;
};

/// A shader container (0x40): the BNSH (offset in the PtclBin) and its key (u64) -> BNSH variation index map
struct VfxShaders {
    uint64_t bnsh = 0;
    uint32_t size = 0;
    std::map<uint64_t, uint32_t> index;
};

/// A static mesh of the PtclBin (+0x90, record 0x38; its +0x28 the mesh: +0x00 name, +0x10 u32 vertex count, u32 index
/// count, +0x18 the streams {name, u8 order, u8 components - 1, ..} (0x10 each, count +0x20), +0x28 the u32 indices
/// (count +0x30, size +0x34)). The streams' floats follow the indices, stream after stream in the table's order (I: from
/// the layout; the HF capture's stream sizes, 96 B position and 64 B uv for Smoke_Fog_00's 8 vertices, agree)
struct VfxMesh {
    std::string name;
    uint32_t vertices = 0;
    std::vector<uint32_t> indices;
    std::map<std::string, std::vector<float>> streams;   // (NnVfx3VertexAttrPosition0 ... -> vertices x components floats)
    std::map<std::string, uint32_t> components;
};

class VfxFile {
public:
    /// romfs Effect/<name>.Nin_Ounce_NVN2.vsetb.byml.zs; false: error says why
    bool load(const Romfs& romfs, const std::string& name, std::string& error);
    std::string name;
    std::string bin;                                  // (the PtclBin)
    std::map<std::string, std::string> textures;      // (GUID string -> Tex/ texture name)
    std::vector<VfxEset> esets;
    VfxShaders draw, compute;                          // (+0x60, +0x70)
    std::vector<std::pair<std::string, uint64_t>> meshes;   // (GUID string, offset of its mesh record)
    /// The draw container's variation index of a renderer's variation value; -1: none
    int draw_variation(uint64_t value) const;
    /// The draw variation's reflection (bnsh_reflection: stage 0 vs / 4 fs, kind 0 inputs / 2 samplers / 3 blocks / 4 storage)
    std::vector<std::pair<std::string, int>> draw_reflection(uint32_t variation, int stage, int kind) const;
    /// The draw container's BNSH variation's stages (bfsha.h bnsh_variation_stages; pointing into bin)
    std::vector<StageBinary> draw_stages(uint32_t variation, std::string& why) const;
    /// The static mesh of a GUID string (a renderer's ParticleMesh); false: why
    bool mesh(const std::string& guid, VfxMesh& out, std::string& why) const;
};

/// An ELink curve (an asset param word with high byte 2: its low 24 bits the index) at x, as elink_param_value_resolve
/// 0x80127020 evaluates mode 0 (docs/graphics/vfx-sim.md "Curve params"): the 0x18-byte records at 0x5fda4 of the
/// decompressed elink2.Product.110.belnk (u16 first point, u16 count, u16 mode), the (x, y) points at 0x613f4. x on a
/// point: its y (the next one's when the next point has the same x); below the first: its y; between: fma((y1 - y0) /
/// (x1 - x0), x - x0, y0) (0x8012714c..0x8012715c); past the last: its y. false: why (y untouched)
bool vfx_elink_curve(const std::vector<uint8_t>& belnk, uint32_t index, float x, float& y, std::string& why);

/// The closed form of a one-time, single-particle, endless emitter (EmissionTimeBased IsOneTimeEnabled, interval and
/// duration 1, rate 1; ParticleLifetime IsInfiniteLifespanEnabled; EmitterShapePoint at radius 0; no
/// IsRandomWidthUpdateEnabled), vfx_emission_time_calc 0x8128b800 and vfx_particle_init_callbacks
/// 0x812618c0: one particle at emitter time 0 into record 0, never moving, never dying.
/// Its random values come from the Randomness module's TinyMT: RandomType 2 seeds it with RandomSeed (the only type
/// whose values are static data; 0 needs the system TinyMT's creation order)
struct VfxSingleParticle {
    bool ok = false;
    std::string why;               // (not ok: what the emitter does that the closed form does not cover)
    uint32_t seed = 0;
    float emitter_random[4] = {};  // (Randomness/EmitterRandomValueX..W: the TinyMT's draws 6-9, instance +0x60)
    float particle_random[4] = {}; // (Randomness/ParticleRandomValueX..W: draws 16-19, record +0xdc..)
    float position[3] = {}, rotation_deg[3] = {}, scale[3] = {1, 1, 1};   // (EmitterTransform/EmitterTransform*)
    /// RandomMomentum/RandomMomentum of the record: Vfx2Physics' particle init 0x81281db0 writes R + 1 - 2 R u, R the
    /// emitter channel "RandomMomentum/RandomMomentum" (read by 0x81281620 into +0x4c), u = ParticleRandomValueX (I: the
    /// float at [info+0x28]+0x18; equal on HyruleCastle FrontR_08 (seed 403) and SubPrt Mid_90 (seed 793))
    float momentum = 1;
    /// The record's Vfx2ParticleRenderer/ParticleScale/ParticleScale (+0xc0): the renderer instance's particle init
    /// f_81291250 (vtable slot +0x380 of the Vfx2ParticleRenderer instance, 0x84895fa0; called by
    /// vfx_particle_init_callbacks 0x81261e08): s_i = (BaseValue_i * eset +0x2f0_i) * fma(-r_i, Randomness_i / 100, 1),
    /// BaseValue / Randomness the main channels ".../ParticleScaleBasic/ParticleScaleBaseValue" / "...Randomness"
    /// (pointers from f_81290f40), r = ParticleRandomValueX / Y / Z ([info+0x28]+0x18..; all X when the three
    /// Randomness components are equal within 2^-23, 0x812912d4..0x812912e4); eset +0x2f0 = (1, 1, 1) as f_8126f440
    /// sets it (0x8126f524; no other writer in the Vfx3 code)
    float particle_scale[3] = {1, 1, 1};
};
/// module_seed: the Randomness module's seed when its RandomType is 0 or 1 (0: drawn from the system TinyMT, 1: the
/// eset's seed, both creation-order dependent); a seeded capture's (vfx_name_seed). Without it only RandomType 2 is
/// closed
VfxSingleParticle vfx_single_particle(const VfxEmitter& e, const uint32_t* module_seed = nullptr);
/// The Randomness module's RandomType (0, 1, 2; -1 without the channel)
int vfx_random_type(const VfxEmitter& e);
/// A seeded capture's Vfx3 seed of a name (games/oot/patches/determinism.c): MurmurHash3_x86_32 of the name with the
/// capture's debug.seed as its seed. The eset's seed (eset +0x3b4, vfx_eset_create's draw at 0x8126f500) hashes "<eset>";
/// a RandomType 0 module's (vfx_random_property_init's draw at 0x8127e494) "<eset>/<emitter>"; RandomType 1 takes the
/// eset's
uint32_t vfx_name_seed(const std::string& name, uint32_t seed);

/// The eset's bounding sphere (BoundingSphereInfo/BoundingRadius, BoundingOffset; eset +0xb4 = !IsBoundingDisabled,
/// vfx_eset_init 0x8126fc24..0x8126fcd0)
struct VfxBound {
    bool enabled = false;
    float radius = 0, offset[3] = {};
};
VfxBound vfx_eset_bound(const VfxEset& es);

/// The main view as the eset cull reads it (the view's +0x108 3x4, near +0x1c8, far +0x1cc, its four side planes +0x08..)
struct VfxCullView {
    float view[12] = {};   // (world -> view, 3x4 row-major; the camera looks down -z)
    float near = 0.1f, far = 25000, tan_half_fovy = 0, aspect = 1;
};
/// The gsys eset draw callback's frustum test (f_82bf1020, vfunc +0xf8 of the VfxSystemCallback 0x84b3ffb8, called by
/// vfx_draw 0x81270d60 through f_812ad700): culled when the sphere (eset matrix x (offset x max scale), radius x max
/// scale) is in front of the near plane, past the far plane, or outside a side plane by its radius. Not done: the
/// occlusion test after it (only when eset +0xb0 == 1, writer not found) and the extra clip planes of views with
/// +0xa8 != -1. why: which test culled it
bool vfx_eset_in_view(const VfxEset& es, const float eset_world[12], const VfxCullView& v, std::string* why = nullptr);

/// The per-draw blocks of a single-particle emitter (vfx_particle_stream_write 0x81260600, checked against the HF blockdump): c14
/// (NnVfx3EmitterInstanceNativeChannel, 0x1d0), the instance channels (0x80), the record pool (64 x stride) and the
/// live list (0x400)
struct VfxDrawBlocks {
    std::vector<uint8_t> c14, instance, records, live;
    float world[12] = {};   // (eset x emitter local, 3x4 row-major)
};
/// t: the emitter time (s11 BasicChannels/Time); c14_1c0: c14 +0x1c0..+0x1cc (the caller's, STOPGAP(vfx-wind));
/// eset_alpha: eset +0x32c (c14 +0x17c), the ELink asset's Alpha param
bool vfx_single_particle_blocks(const VfxEmitter& e, const VfxSingleParticle& sp, const float eset_world[12], float t,
                                const float c14_1c0[4], VfxDrawBlocks& out, std::string& why, float eset_alpha = 1);

/// The file's esets, emitters, render state, variation indices and single-particle closed forms, as text (zoo --vfx-dump)
void vfx_dump(const VfxFile& f, std::FILE* out);

}  // namespace hr
