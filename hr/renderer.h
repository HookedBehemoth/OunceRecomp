// The renderer: models' draws into an offscreen colour + depth target of the game's opaque-pass formats (B10G11R11
// HDR colour, D32 depth: the game's opaque colour pass, systex 0xf, pass key 0x15), bound the way the translated programs read
// (docs/direct/shader-contract.md): per stage an address table of its constant buffers (driver banks c0 / c2 with the
// storage-buffer table and the texture handles, c1 the program's constants, c3 + L the uniform block at location L
// through the program's own location table), the vertex formats and the generics in the push data. Presenting blits
// the colour target into an RGBA8 image and reads it back. Synchronous: each frame is submitted and waited for.
#pragma once

#include <cstdint>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "dof_port.h"
#include "agl/agl_Draw.h"
#include "assets.h"
#include "foliage.h"
#include "gpu.h"
#include "model.h"
#include "camera_alpha_inputs.h"
#include "env_cube_port.h"
#include "occlusion_inputs.h"
#include "pool.h"
#include "scene_inputs.h"
#include "vfx_port.h"

namespace hr {

struct TargetDesc {
    uint32_t width = 640, height = 360;
    // (the scene target: the game's HDR colour, R11G11B10F (the HF capture's #4605, drawlog format 122: no alpha, no
    // negatives); the tonemap's target RGBA16F; the presented image the window's sRGB RGBA8 (NVN format 43, sRGB, I))
    VkFormat color = VK_FORMAT_B10G11R11_UFLOAT_PACK32, depth = VK_FORMAT_D32_SFLOAT, tonemapped = VK_FORMAT_R16G16B16A16_SFLOAT;
    VkFormat present = VK_FORMAT_R8G8B8A8_SRGB;
    // (the shadow mask's format and swizzle, ShadowPrePassParam::full: 1 RGBA8 (G, A, B, R), 0 RG8 (G, 1, 1, R); -1 not
    // handed over (the in-game host makes its targets before the stage's set: STOPGAP(env-set-switch)), taken as 1)
    int shadow_prepass_full = -1;
    // (the env set's ShadowPrePassParam IsUseStaticDepthShadow: 1 cascade 0 draws with the code's bias (units 6, factor 7),
    // 0 with the parameter pair; -1 not handed over (the game's host): STOPGAP(cascade-bias), taken as 1)
    int use_static_depth_shadow = -1;
};

struct FrameStats {
    uint64_t vs_invocations = 0, clip_primitives = 0, fs_invocations = 0;   // (pipeline statistics of the last frame)
    uint32_t draws = 0, translucent = 0, water = 0;   // (water: opaque draws that read gsys_color_buffer, drawn after its copy)
    uint64_t arena_bytes = 0;   // (the frame's arena use, of Renderer::arena_capacity())
    uint64_t arena_shared = 0;  // (the bytes the frame's identical uniform blocks and storage buffers did not take again)
    uint32_t foliage_draws = 0, foliage_tasks = 0;   // (the foliage's mesh draws and task steps recorded (foliage.h))
    // (the main view's per-instance cull: the instances tested (Instance::view_cull), and those left out by step 2 (the draw
    // bit, the view bit) and by the near, side-plane or occluder test)
    uint32_t view_tested = 0, view_flag = 0, view_culled = 0;
    uint32_t lod_ruled = 0, lod_above0 = 0;   // (instances the LOD choice gave a LOD; of them above LOD 0)
};

/// The tonemap's parameters: the colour matrix rows, the bloom exponent, the
/// exposure scale (hdr_compose's HdrComposeParam: cColorTransformRow0..2, cBaseParam .y p, .z k)
struct Tonemap {
    float m[12] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0};
    float p = 1, k = 1;
    bool standin = false;   // (also run the stand-in, shaders/tonemap.comp, and compare: the zoo's --standin)
    // (the bloom chain before it (pass_bloom_stage 0x8027e6c0): off, cBloom reads black (the zoo's --no-bloom); the palette's
    // BloomThreshold, BloomIntensity, BloomClampedLuminance (defaults: SageRoom's))
    bool bloom = true;
    float bloom_threshold = -0.4f, bloom_intensity = 0.15f, bloom_clamp = 10.0f;
    // (the depth of field before the bloom (pass_dof_stage 0x8027f550, agl_technique_pfx dof_mipmap var 1 and dof_final var 208):
    // off: the zoo's --no-dof; the camera's near and far planes (its cNearFarParam: the depth to a view distance))
    bool dof = true;
    float dof_near = 0.1f, dof_far = 25000.0f;
    // (its final draw's numbers (hr/dof_port.h); not ran, the zoo's: Sage Room's, as captured)
    DofRun dof_run;
    // (SMAA after the tonemap (pass_smaa 0x80270da0: agl_ndsr_vr.pck's three computes, edges, blend weights, neighbourhood)
    // into the B10G11R11 output the present copy reads; off: the copy reads the tonemap's target (the zoo's --no-smaa))
    bool smaa = true;
};

/// A post target read back (Renderer::read_post): its Vulkan format and texels as stored
struct PostImage {
    VkFormat format = VK_FORMAT_UNDEFINED;
    uint32_t width = 0, height = 0;
    std::vector<uint8_t> bytes;
};

/// The presented frame: the game's tonemap and present programs' RGBA8 (sRGB-encoded) rows; per pixel whether a draw
/// wrote its depth (the coverage); and the stand-in tonemap's frame (shaders/tonemap.comp), for a cross-check
struct Presented {
    std::vector<uint8_t> rgba;
    std::vector<uint8_t> covered;   // (1: the depth differs from the cleared depth)
    std::vector<float> depth;
    size_t covered_pixels = 0;
    std::vector<uint8_t> standin;
    size_t standin_differ = 0;   // (colour bytes where the stand-in differs from the game's programs)
    int standin_max = 0;         // (the largest difference)
};

/// A model placed in the world: its draws' world matrices and skeleton palette are this matrix times the model's own
/// (bind pose, model world = identity)
struct Instance {
    const GpuModel* model = nullptr;
    float world[12] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0};   // (3x4 rows)
    // (left out of the sun cascades when the frame has the static depth shadow: the banc's Bakeable actors (I))
    bool static_cascade_skip = false;
    /// The shape block's world offset (c4 +0x40, blocks-camera.md): the draws' root 3x4 takes the translation less it,
    /// and the shape block carries it in member 5 (model_world_matrix_set 0x802ce300's cell split, or f_80828170's
    /// full path: the offset the whole translation)
    float world_offset[3] = {0, 0, 0};
    float shape_seed = 0;   // (c4 +0x34, the per-model random (blocks-camera.md))
    /// The main view's per-instance cull (libs/docs/gsys-culling.md, cull_instances_view 0x8363c470),
    /// for an instance of an instanced model (a pre-actor type's: actor_preactor_model_build 0x83b08450). Off: always drawn.
    /// sphere: its world sphere [I+0x28] (instance_world_sphere); draw_bit: I+0x86 bit 0 (actor_preactor_render_update,
    /// pre-actor.md step 4); view_mask: [I+0x70] (instance_array_alloc 0x80ed7770 sets 0xffffffff, no other writer found)
    bool view_cull = false;
    float sphere[4] = {0, 0, 0, -1};
    /// A model without an instance set: its cull flags F = h[model+0x10] & cull_cpu_shapes's w1 as the engine had them
    /// (bit 4: the occluder path; engine-read at cull_cpu_shapes 0x8009bb80). cull_flags_given false: not handed over
    uint32_t cull_flags = 0;
    bool cull_flags_given = false;
    /// The unit's h[unit+0x2fc] and its shape items' path flags w[SI+0x54] by shape index (engine-read at cull_cpu_shapes
    /// 0x8009bb80; ~0u: the shape has no item handed over). shape_flags_given false: not handed over
    uint16_t unit_2fc = 0;
    std::vector<uint32_t> path_flags;
    /// By shape index, beside path_flags: 1 when the shape's item is instanced ([SI] == 0x84c324d0, the instanced drawer:
    /// the whole LOD per instance; 0: the record loop's run path). has_instance_set: [model+0x48] is set. Both
    /// engine-read at cull_cpu_shapes 0x8009bb80 with path_flags
    std::vector<uint8_t> instanced_items;
    bool has_instance_set = false;
    /// The per-shape cascade mask's inputs as the main view's cascade test read them (cull_cpu_shapes 0x800a0470;
    /// engine-computed by model_cascade_mask_build 0x805100d0 and model_shape_pass_bits_build 0x8051f560, not ported):
    /// the model's per-view record R's byte +0x1b (bit 6: its cascade bits apply) and word +0x10 (bits 5..8: the cascade
    /// bits), and by shape index beside path_flags the variant byte e+5 and T = ((R+0x10 >> 5) & 0xf when R+0x1b bit 6,
    /// else 0) & e+5, the cascades the test runs for (0 for a shape the test did not reach). cascade_mask_given false:
    /// not handed over
    uint8_t cascade_r1b = 0;
    uint32_t cascade_r10 = 0;
    std::vector<uint8_t> cascade_e5, cascade_t;
    bool cascade_mask_given = false;
    /// cascade_e5_given: cascade_e5 holds e+5 for every shape item of the model (as cull_cpu_shapes 0x800a0448 reads
    /// it, in view 0), also when its per-shape cache was reused this present (then cascade_t stays 0); false: e+5 only
    /// for the shapes cascade_mask_given covers
    bool cascade_e5_given = false;
    /// The main view's shape loop inputs (cull_cpu_shapes 0x800a033c..; cull_cpu_shapes.cpp), by shape index, for every
    /// shape item of a model that reaches 0x800a0058 in view 0: the variant byte e+4 (VariantFlag: kLodTests, the
    /// queues), the item's flags h[SI+0x1e] (bits 4..7 the LOD limit) and the variant's camera mask w[e+8]
    /// (engine-computed by the material setup). hr runs the LOD, near and side plane tests itself. shape_loop_given
    /// false: not handed over
    std::vector<uint8_t> shape_e4;
    std::vector<uint16_t> shape_si_1e;
    std::vector<uint32_t> shape_e8;
    bool shape_loop_given = false;
    /// The shapes whose material or bone is hidden (1), by shape index; empty: none
    std::vector<uint8_t> hidden_shapes;
    bool is_hidden(uint32_t shape) const { return shape < hidden_shapes.size() && hidden_shapes[shape]; }
    /// The images its animations put in place of its materials' own: by (material, the material's sampler)
    std::map<std::pair<uint32_t, uint32_t>, int32_t> textures;
    /// The view loop's index inputs at cull_cpu_shapes 0x8009bd3c (cull_cpu_shapes_views_index; engine-read): F (the
    /// cull flags & the model's), w[[model+0x38]+0x2c] (bit 5) and the first view's flags byte (bit 0). view_index_given
    /// false: not handed over
    uint32_t view_index_F = 0, view_index_pass_2c = 0;
    uint8_t view_index_view0_flags = 0;
    bool view_index_given = false;
    /// An instanced model's instance (its record I) as cull_cpu_shapes read it at 0x8009bd3c, after update_instance_set:
    /// the world sphere [I+0x28], w[I+0x6c] (the LOD nibbles), w[I+0x70] (the view mask), w[I+0x80], h[I+0x84],
    /// h[I+0x86] (bit 0 drawn, bit 6 the view records valid). The inputs of cull_instances_view and
    /// cull_cascade_mask_instance. inst_given false: not handed over. inst_vis0 / inst_lod0: the check value only (view 0's
    /// record visibility mask and LOD after the cull, at the dump present; inst_vis_given)
    float inst_sphere[4] = {0, 0, 0, 0};
    uint32_t inst_6c = 0, inst_70 = 0, inst_80 = 0;
    uint16_t inst_84 = 0, inst_86 = 0;
    bool inst_given = false;
    uint64_t inst_record = 0;   // the record I (guest; 0: not known)
    uint32_t inst_vis0 = 0;
    uint8_t inst_lod0 = 0;
    bool inst_vis_given = false;
    /// The instanced drawer's index inputs per call of draw_occlusion_gated_b 0x800955a0 for this model (engine-read at
    /// 0x800955c4): the shape, the pass byte and camera of the draw context, the draw flags, the item's path flags
    /// w[SI+0x54], the context flags w[ctx+0x5c], the pass's queue byte b[[ctx+0x18]+0xa] and LOD 0's list byte
    /// b[[[SI+0x68]+0x638]+0x58] (gsys::DrawOcclusionGated computes the 9 bits from them)
    struct DrawerInputs {
        uint16_t shape = 0;
        uint8_t pass = 0, camera = 0;
        uint32_t draw_flags = 0, path_flags = 0, ctx_flags = 0;
        uint8_t queue = 0, list0 = 0;
    };
    std::vector<DrawerInputs> drawer_inputs;
    /// The per-view record VR (R above) for every model that reaches cull_cpu_shapes 0x800a0058, also those whose
    /// shapes never reach the per-shape test: b[VR+0x1b] (bits 3 / 4 skip the cascade part, 0x800a0060..0x800a0068),
    /// x[VR+0x10], w[VR+0x18], the model's view entry byte b[e+0x74] (bit 0 skips it, 0x800a005c; e = [[model+0x38]] +
    /// h[[VR]]·0x78) and h[model+0x10] (engine-computed). view_record_given false: not handed over
    uint8_t vr_1b = 0, vr_entry_74 = 0;
    uint64_t vr_10 = 0;
    uint32_t vr_18 = 0;
    uint16_t model_h10 = 0;
    bool view_record_given = false;
    bool shape_flags_given = false;
    /// The game's model is instanced ([model+0x48] set: a pre-actor type's instance set): its matrix buffer is the
    /// template's, so its shapes' records, which the per-cascade CPU cull tests, are in model space (GpuModel::shape_rec)
    bool template_matrices = false;
    bool draw_bit = true;
    uint32_t view_mask = 0xffffffff;
    /// The model unit's LOD inputs from files (hr::Placed): Q+0x88's bits from the GameActorInfo row (bit 0 and 0x800 always,
    /// model_unit_actor_info_flags 0x80511c64 / 0x80511ce0), Q+0x20 the ActorInfo DisplayRadius (-1: no row), Q+0x24 its
    /// AABB half diagonal (lod_half_diag_set: written)
    uint32_t unit_flags = 0x801;
    float lod_display = -1, lod_half_diag = 0;
    bool lod_half_diag_set = false;
    /// The placement's LOD coefficients (hr::Placed: Q+0x40 LodStartDistCoef, Q+0x44 LodMaxLevelDistScale; 1.0 when unset)
    float lod_start_coef = 1, lod_max_level_scale = 1;
    /// A posed skeleton (the mirror's handover, hr/skeleton.h), in world space with the translation less world_offset (the
    /// engine's matrix buffer). palette: the skeleton palette, 12 floats (3x4 rows) an entry; shape_world: per shape index,
    /// 12 floats, the world of a shape without skin weights (its bone's). Empty: the bind pose through world
    std::vector<float> palette, shape_world;
    /// The probe light's slot and point as game logic gave them (the in-game mirror: shape param 6 by
    /// shape_user_param_write 0x800a8ae0, the point by probe_points_set 0x82d03360). When any instance of the frame has
    /// one, the renderer takes these slots and points and gives the others none; otherwise it allocates its own
    /// (STOPGAP(probe-slot-owner))
    bool probe_given = false;
    uint32_t probe_slot = 0;
    float probe_point[3] = {};
};

/// What a frame's draws bound, per draw (the zoo's --dump-draws): for a numeric comparison with a capture's block dump
struct DrawRecord {
    std::string model, label;
    uint32_t instance = 0, program = 0;
    uint64_t vs_key = 0, fs_key = 0;
    bool translucent = false;
    int lod = -1;   // (the instance LOD the draw took (Item::lod); -1: the draw's own mesh)
    uint32_t index_count = 0;   // (the mesh's index count)
    float world[12] = {};
    struct Block {
        int stage = 0;       // (0 vertex, 1 fragment)
        uint32_t bank = 0;   // (c3 + location)
        std::string name;
        std::vector<uint8_t> bytes;
    };
    std::vector<Block> blocks;
    struct Tex {
        int stage = 0;
        uint32_t location = 0;
        std::string sampler, desc;   // (desc: the material texture's, or "system <neutral>" / "neutral <kind>")
    };
    std::vector<Tex> textures;
    std::vector<std::pair<int, std::string>> storage;   // (stage, name)
    std::string state;   // (cull, depth, blend)
};

/// One vfx emitter draw: DrawPass 3 / 5 into the fog pre-pass pair (vfx_draw_by_method 0x8027bfe0), or DrawPass 5 into the
/// env cube's faces (cube)
struct VfxDraw {
    std::string name;                                    // (file/eset/emitter, for reports)
    std::vector<uint8_t> vs_control, vs_code, fs_control, fs_code;   // (the variation's stages, copied out of the PtclBin)
    // (the variation's reflection, name -> location: vs inputs, vs / fs uniform blocks, vs storage, fs / vs samplers)
    std::vector<std::pair<std::string, int>> vs_in, vs_cb, fs_cb, vs_ss, vs_smp, fs_smp;
    std::vector<uint8_t> c14, instance, records, live;   // (vfx_single_particle_blocks)
    std::vector<uint8_t> u7;                             // (NnVfx3CustomShaderConstantBuffer3: the caller's)
    std::vector<uint8_t> u16;                            // (NnVfx3CustomShaderConstantBuffer2: the caller's; empty: none)
    struct Tex {
        std::string sampler, stored;   // (NnVfx3SamplerTexture0 .. -> the prepared store's name)
        int wrap[3] = {1, 1, 1}, filter = 0;   // (the file's WrapTypeU/V/W, FilterType)
    };
    std::vector<Tex> textures;
    // (the static mesh: indices and the file's streams (name -> vertices x components floats); empty indices: a 4-vertex
    // draw without attributes)
    std::vector<uint32_t> indices;
    std::map<std::string, std::vector<float>> streams;
    uint32_t vertices = 0;
    int blend_type = 0, surface = 0, ztest = 1, zfunc = 5, zwrite = 0, blend_enabled = 1;
    // (an env cube face's draw (scene_listener_draw 0x80279e10: draw_method_dispatch with the DrawPass 5 mask 0x20 and
    // variation 1): the renderer's variation "_1", drawn into each face after the sky with the file's state; false: the
    // fog pre-pass pair's)
    bool cube = false;
};

class Renderer {
public:
    /// The scene's DrawPass 3 vfx draws, in the game's order (the caller's sort as vfx_draw_list_sort 0x8027ce10's): translated, their textures
    /// and meshes uploaded; drawn into the fog pre-pass pair each frame the fog runs. false: why (nothing kept)
    uint32_t vfx_drawn() const { return vfx_drawn_; }
    /// ZOO_INDIRECT_LOG: the last frame's foliage indirect reads, one line each ({x, y, z} as read, the limits), those
    /// over a limit marked "OVER"; empty when the log is off. Call after the frame's fence
    std::vector<std::string> indirect_report() const;
    bool set_vfx(std::vector<VfxDraw> draws, Assets& assets, std::string& why);
    /// The effects' draw path of the compared present on its port (hr/vfx_port.h): run on the handed-over calls, the
    /// programs translated from their handed-over shader binaries, the store textures uploaded by their record names, the
    /// samplers made from their handed-over parameters. The fog pre-pass draws pass_fog_water's calls from it (methods 5
    /// and 3 through vfx_draw_by_method 0x8027bfe0) in place of set_vfx's. false: no calls (why); call before render
    /// (go null: none this frame, the fog pre-pass draws set_vfx's)
    bool set_vfx_port(const GuestObjects* go, Assets& assets, std::string& why);
    /// W1, the light clusters: view_frustum_cluster_dispatch 0x80295f30's game-logic inputs of the compared present
    /// (GuestTag::kCluster: the cluster object's CPU state, the light counters and the gather's records; the occlusion
    /// depth, a previous frame's). render runs the header writer and the dispatch on their ports
    /// (hr/port/render/view_frustum_cluster_header.h, view_frustum_cluster_dispatch.h) into hr's blocks where the worker
    /// list records it, and binds hr's ClusterData as gsys_view_proj_data and the eod records as gsys_env_obj_data. The
    /// programs: agl_common.sharcb's view_frustum_cluster (loaded on the first call). false: no inputs or no programs
    /// (why); go null: none this frame
    bool set_cluster(const GuestObjects* go, Assets& assets, std::string& why);
    /// After render: hr's ClusterData of that frame into path ({u32 bytes, the bytes}; the check against
    /// cluster_engine.bin). false: the frame ran no cluster pass
    bool cluster_dump(const std::string& path) const;
    /// gsys_context m21 (+0x940, 0x90 bytes) = the frame's cluster header when the cluster pass ran (ubo_view_camera_write
    /// 0x806dcf00..0x806dcf18 copies [view+0x2d8]+0x390 there in layer step 1, after f_803637c0 -> ubo_model_scene_view_write
    /// wrote the 1x1x1 default in calc bit 3 (0x803651f4), into the same copy the draws bind). For a cube face's draws
    /// (cube_face_) the face's: ubo_view_pool_write 0x80354ff4..0x803552d4's copy of its view's cluster header, as
    /// SetupFrame's entry held it (EnvCubeFaceCamera::header, cube_m21_), else the default)
    void cluster_m21(const std::string& block, std::vector<uint8_t>& bytes) const;
    /// W3, the occlusion depth: pass_occlusion_depth 0x802ad740's and the queries' game-logic inputs of the compared
    /// present (GuestTag::kOcclusion, hr/occlusion_inputs.h). render runs the pass and the queries on libs
    /// (agl::DepthBufferEx::DrawOcclusionDepth, agl::OcclusionQueryContext::DrawQueries; hr/pass_draw_sink.h) into hr's own
    /// 256x144 D32F target where the worker list records it. The programs: agl_common.sharcb's
    /// depth_buffer_ex_draw_occlusion (variation 0) and agl_technique.sharcb's occlusion_query (variation 2), the geometry
    /// load_primitive_shapes' (loaded on the first call). false:
    /// no inputs or no programs (why)
    bool set_occlusion(const GuestObjects* go, Assets& assets, std::string& why);
    /// The last frame's occlusion depth (D32F) and its query counts (object order; -1 not drawn). false: not drawn
    bool read_occlusion_depth(PostImage& out, std::vector<int64_t>& counts, std::string& error);
    /// W4, the camera alpha renderer: f_80291fc0's game-logic inputs of the compared present (GuestTag::kCameraAlpha,
    /// hr/camera_alpha_inputs.h). render runs the pass on libs (gsys::CameraAlphaRenderer::Draw): the compute reset of
    /// the result block every frame, and with items the depth items then the colour items into hr's own colour (RGBA8) and
    /// depth (D32F) targets of the view's size. The programs: AglShader.sharcb's active_camera_alpha_renderer
    /// (variations 0, 1) and active_camera_alpha_renderer_cs (variation 0) (loaded on the first call)
    /// The frame's local shadows: their maps and programs made (before the frame)
    bool set_local_shadows(const std::vector<SceneInputs::LocalShadowDraw>* draws, Assets& assets, std::string& error) {
        return !draws || draws->empty() || prepare_local_shadows(*draws, assets, error);
    }
    bool set_camera_alpha(const GuestObjects* go, Assets& assets, std::string& why);
    /// The last frame's camera alpha targets (which 0 colour, 1 depth) and the result block's words; false: not drawn
    bool read_camera_alpha(int which, PostImage& out, std::string& error);
    const std::vector<uint32_t>& camera_alpha_results() const { return ca_results_; }
    bool create(Device& dev, const TargetDesc& t, std::string& error);
    /// The game's own tonemap and present programs from the agl archives: AglShader's
    /// hdr_compose variation 1920 (code keys 7429ff0f03692b43 / 73320e720a317817) and agl_common's texture copy
    /// (f2f1fee734612e86 / 8a0f095aef5b62f2), translated; checked by their code keys
    bool load_post(Assets& assets, std::string& error);
    void destroy();
    Pool& pool() { return pool_; }
    ProgramCache& programs() { return programs_; }
    /// The foliage the scene's frames run and draw (foliage.h; null: none); kept by the caller while set
    void set_foliage(Foliage* f) { foliage_ = f; }

    /// One frame of the models' draws: the opaque ones, then the translucent ones back to front from the scene's eye
    bool render(const std::vector<const GpuModel*>& models, SceneInputs& scene, FrameStats& st, std::string& error);
    /// The same for placed models (a scene); dump: when given, what each draw bound
    bool render(const std::vector<Instance>& instances, SceneInputs& scene, FrameStats& st, std::string& error,
                std::vector<DrawRecord>* dump = nullptr);
    /// The last frame through the game's tonemap and present programs into the presented image, read back
    bool present(const Tonemap& tm, Presented& out, std::string& error);
    /// The verify trace of what follows (until trace_end): DIR/trace.tsv, trace.bin, trace_names.tsv (renderer.cpp Trace)
    bool trace_begin(const std::string& dir);
    /// The same trace into memory (no files): trace_take after trace_end hands over the tsv's text and the bin's bytes
    bool trace_begin_memory();
    void trace_end();
    void trace_take(std::string& tsv, std::string& bin);
    /// Isolation mode (tools/verify/verify.py inputs --isolate): the game's words for the traced frame's draws, by trace
    /// number, written over the zoo's in bind_stages; false: unreadable (error says why)
    bool isolate_load(const std::string& path, std::string& error);
    /// Captured draw set (tools/verify/verify.py drawset; sample input, never the default): per trace pass the game's
    /// draws (code keys, world position). In a listed pass of the traced frame a model draw is drawn only when it matches
    /// an unused entry, and the prepass's, colour pass's and cascades' culls are not applied (renderer.cpp DrawSet);
    /// false: unreadable (error says why)
    bool drawset_load(const std::string& path, std::string& error);
    /// After a present with SMAA: the edge pass's count and the blend-weight pass's grid (s9 as the edge pass left it)
    uint32_t smaa_edges() const { return smaa_count_; }
    uint32_t smaa_groups() const { return smaa_groups_; }
    /// After present: the scene colour (which 0), the bloom mask (1) or bloom level 1..4 (2..5), SMAA's edges (6), blend
    /// weights (7) or output (8), read back
    bool read_post(int which, PostImage& out, std::string& error);
    const TargetDesc& target() const { return t_; }

    /// The comparator's substitution (work/handover/compare.md "Substitution"): a game image a pass sampled, uploaded as
    /// a pool image (its format, extent and layers; level 0 only). Views: 2D, 2D array, cube and cube array when the
    /// layers are a multiple of 6 and the extent square, and a 3D view of a twin image with the layers as its depth when
    /// there are several colour layers. -1: not made (error says why). Freed by clear_inputs
    int upload_input(uint32_t format, uint32_t width, uint32_t height, uint32_t layers, const std::vector<uint8_t>& texels, std::string& error);
    /// A handle bind_stages writes in place of another: in a draw whose code keys are vs / fs, in a rendering of `extent`
    /// ("WxH"; empty, or a draw bound before its rendering begins: any), a handle of image `from` reads image `to` (the
    /// sampler kept). hits: the handles replaced
    struct InputSub {
        uint64_t vs = 0, fs = 0;
        std::string extent;
        uint32_t from = 0, to = 0;
        uint64_t hits = 0;
    };
    void set_input_subs(std::vector<InputSub> subs);   // (empty: off)
    const std::vector<InputSub>& input_subs() const;
    /// The uploaded inputs freed and the substitution off (after the frames that read them)
    void clear_inputs();

private:
    struct Input {
        int id = -1;
        Image image, volume;
    };
    std::vector<Input> inputs_;
    Device* dev_ = nullptr;
    Pool pool_;
    ProgramCache programs_;
    uint32_t frame_ = 0;
    float clear_depth_ = 1.0f;
    TargetDesc t_;
    Image color_, depth_, tonemapped_, present_, standin_;
    // (gsys_color_buffer, which the renderer makes itself: the opaque draws' colour at half size, copied before the
    // translucent ones (the game's is the previous frame's whole scene at 960x540, render_buffer_color; texdump2_sage))
    Image half_;
    int half_id_ = -1;
    VkImageView color_view_ = VK_NULL_HANDLE, depth_view_ = VK_NULL_HANDLE, tonemapped_view_ = VK_NULL_HANDLE, present_view_ = VK_NULL_HANDLE;
    Buffer arena_, readback_, depth_readback_, standin_readback_, quad_;
    uint64_t arena_guest_ = 0;   // (the arena's guest range in the window table: storage buffers live in it)
    Image neutral_[(int)Neutral::Count], neutral3d_[(int)Neutral::Count];
    int neutral_id_[(int)Neutral::Count] = {};
    VkQueryPool query_ = VK_NULL_HANDLE;
    VkShaderEXT tonemap_ = VK_NULL_HANDLE;   // (the stand-in)
    Program post_tonemap_, post_present_;
    // (the bloom chain, pass_bloom_stage 0x8027e6c0: agl_technique_pfx's bloom_mask var 3, bloom_compose var 2 (reduce),
    // bloom_gaussian var 0 / 1 (x / y), bloom_compose var 0 (upsample); its targets B10G11R11 as the game's: [0] the mask
    // at a quarter of the frame, [1..4] the levels (each half the one before), [5..8] the Gaussian's ping images)
    // (the depth of field, pass_dof_stage 0x8027f550: dof_mipmap var 1 (the scene colour box-filtered into dof_, half size,
    // B10G11R11 like the game's) and dof_final var 208 (dof_ blended back over the scene colour by view distance, with
    // the scene depth as a read-only attachment and sampled (depth_id_), both in GENERAL))
    enum { kDofMipmap, kDofFinal, kDofPrograms };
    Program post_dof_[kDofPrograms];
    Image dof_;
    VkImageView dof_view_ = VK_NULL_HANDLE;
    int dof_id_ = -1, depth_id_ = -1;
    enum { kBloomMask, kBloomReduce, kBloomGaussX, kBloomGaussY, kBloomUp, kBloomPrograms };
    Program post_bloom_[kBloomPrograms];
    static constexpr int kBloomImages = 9;
    Image bloom_[kBloomImages];
    VkImageView bloom_view_[kBloomImages] = {};
    int bloom_id_[kBloomImages] = {-1, -1, -1, -1, -1, -1, -1, -1, -1};
    int color_id_ = -1, tonemapped_id_ = -1, standin_id_ = -1, clamp_sampler_ = 0;
    // (SMAA, pass_smaa 0x80270da0: the three compute programs; edges (W/4 x H/4 RG16_UINT, i0 / t4), blend weights (W x H
    // R32_UINT storage, i1, read as RGBA8 at t5), the output #649 (B10G11R11, i2); the area texture (192x128 RG8, t6);
    // s8 the edge list (W*H/8 u32, rounded to whole window granules) and s9 = u10 the counter and the weight pass's
    // grid {count, groups_x, 1, 1} (host-visible: checked on the CPU before the weight pass); each with its guest range)
    enum { kSmaaEdges, kSmaaWeights, kSmaaBlend, kSmaaPrograms };
    ComputeProgram smaa_[kSmaaPrograms];
    Image smaa_edges_, smaa_weights_, smaa_out_, smaa_area_;
    Buffer smaa_list_, smaa_args_;
    uint64_t smaa_list_guest_ = 0, smaa_args_guest_ = 0;
    uint32_t smaa_list_cap_ = 0;   // (u32 entries)
    int smaa_edges_img_ = -1, smaa_edges_tex_ = -1, smaa_weights_img_ = -1, smaa_weights_tex_ = -1, smaa_out_img_ = -1, smaa_out_tex_ = -1;
    int smaa_area_tex_ = -1, nearest_sampler_ = 0;
    uint32_t smaa_count_ = 0, smaa_groups_ = 0;
    bool smaa_ready_ = false;
    bool load_smaa(Assets& assets, std::string& error);
    bool targets_fresh_ = true;
    // (the sun's shadow (pass_sun_shadow 0x80668fc0, shadow_pre_pass_merge), when the scene gives one (SceneInputs::sun_shadow): the depth prepass
    // into depth_ with the materials' zprepass programs; the linear depth chain (below);
    // the cascades cascade_ (1600x1600x3 D16, cleared 1.0) with their depthshadow programs; the mask mask_ (RGBA8, white,
    // AglShader shadow_pre_pass_merge var 48, blend MIN into R|G), which the colour pass binds as gsys_shadow_prepass)
    Image cascade_, nld_, mask_;
    VkImageView cascade_view_[SunShadow::kCascades] = {}, mask_view_ = VK_NULL_HANDLE;
    // (the local shadows (SceneInputs::local_shadow_draws): a depth map each, and the program local_depth_shadow by variation)
    static constexpr uint32_t kLocalShadows = 6, kLocalShadowSize = 2048;
    Image local_map_[kLocalShadows];
    VkImageView local_map_view_[kLocalShadows] = {};
    int local_map_id_[kLocalShadows] = {-1, -1, -1, -1, -1, -1};
    std::map<uint32_t, Program> local_shadow_prog_;
    bool prepare_local_shadows(const std::vector<SceneInputs::LocalShadowDraw>& draws, Assets& assets, std::string& error);
    int cascade_id_ = -1, nld_id_ = -1, mask_id_ = -1, shadow_sampler_ = 0;
    // (the linear depth chain, pass_linear_depth_grid 0x8067d7a0, after the prepass whatever the shadow: agl_common's
    // depth_buffer_ex_to_linear_full into nld_ (1920 R32F), _half_quat 209 into nld_half_ + depth_half_ (960, R32F + D32F)
    // and 216 into nld_quarter_ + depth_quarter_ (480, from the half depth; its storage the 0x5b40-byte work buffer))
    Image nld_half_, nld_quarter_, depth_half_, depth_quarter_;
    VkImageView nld_view_ = VK_NULL_HANDLE, nld_half_view_ = VK_NULL_HANDLE, nld_quarter_view_ = VK_NULL_HANDLE, depth_half_view_ = VK_NULL_HANDLE,
                depth_quarter_view_ = VK_NULL_HANDLE;
    int nld_half_id_ = -1, nld_quarter_id_ = -1, depth_half_id_ = -1;
    Program nld_full_, nld_half_prog_, nld_quarter_prog_;
    bool nld_frame_ = false;   // (while recording: the chain ran this frame; gsys_normalized_linear_depth reads nld_)
    // (SSAO, pass_ssao_chain 0x802a0590's five dispatches, ssao_compute_detect var 1 then
    // ssao_compute_gaussian V, H, V, H over three 960x540 R8 images; ssao_[2] is what the mask samples)
    Image ssao_[3];
    int ssao_tex_[3] = {-1, -1, -1}, ssao_img_[3] = {-1, -1, -1};
    ComputeProgram ssao_detect_, ssao_blur_[2];
    bool ssao_ready_ = false, ssao_frame_ = false;
    bool load_ssao(Assets& assets, std::string& error);
    // (the screen-space shadow, pass_scene_pipeline's f_8065e9a0: AglShader screen_space_shadow over the scene depth into
    // ss_ (the scene target's size, R8, storage); the mask then takes shadow_pre_pass_merge variation 120
    // (SS_SHADOW_TYPE 1), which reads ss_ at c2 +0x38)
    Image ss_;
    int ss_tex_ = -1, ss_img_ = -1, ss_depth_sampler_ = -1;
    ComputeProgram ss_prog_;
    Program shadow_merge_ss_;
    bool ss_ready_ = false, ss_frame_ = false;
    std::map<std::string, std::pair<float, float>> lod_tables_;
    std::vector<uint8_t> ss_words_;   // (the last dispatch's context block (0x80) then its size block (0x30))
    bool load_ss_shadow(Assets& assets, std::string& error);

public:
    /// The last screen-space shadow dispatch's blocks: the context block (0x80 bytes) then the size block (0x30); empty
    /// when none ran
    const std::vector<uint8_t>& ss_shadow_words() const { return ss_words_; }
    /// The last frame's LOD tables by model (T+0, T+8 of the last instance the distance rule reached)
    const std::map<std::string, std::pair<float, float>>& lod_tables() const { return lod_tables_; }

private:
    VkShaderEXT task_prep_ = VK_NULL_HANDLE;   // (shaders/task_prep.comp: a foliage draw's task header from its draw list's record)
    VkShaderEXT list_sort_ = VK_NULL_HANDLE;   // (ZOO-ONLY: shaders/list_sort.comp, the foliage lists sorted before the draws)
    VkShaderEXT slot_sum_ = VK_NULL_HANDLE;   // (ZOO-ONLY: shaders/slot_sum.comp, the analyses' float adds summed in order)
    Foliage* foliage_ = nullptr;
    Program shadow_merge_;
    Program shadow_merge_nodyn_;   // (variation 36 (SSAO 2, DYNAMIC_DEPTH_SHADOW 0): the merge when the cascades are not drawn)
    bool shadow_frame_ = false;   // (while recording: the mask is drawn, the colour pass binds it)
    bool cascade_frame_ = false;   // (while recording: the cascades are drawn, the colour pass binds them)
    // (the static depth shadow ("Model(StaticDepthShadow/ZOnly)", f_80555e40), when the scene gives one (SceneInputs::static_shadow): the fine map
    // static_fine_ (12288^2 D16) and the coarse map static_coarse_ (4096^2 D32F, gsys_static_depth_shadow), made on first
    // use and drawn once per StaticShadow (a submission of their own before the frame, as the game draws them at load:
    // SeqOneShotUpdateStaticDepthShadow) with the materials' depthshadow programs; the mask then takes variation 51
    // (STATIC_DEPTH_SHADOW_TYPE 1), which writes the map's term into A)
    Image static_fine_, static_coarse_;
    VkImageView static_fine_view_ = VK_NULL_HANDLE, static_coarse_view_ = VK_NULL_HANDLE;
    int static_fine_id_ = -1, static_coarse_id_ = -1;
    Program shadow_merge_static_;
    std::vector<uint8_t> static_drawn_;   // (the StaticShadow the maps hold, as bytes; empty: not drawn)
    bool static_frame_ = false;           // (while recording: the maps are drawn and the mask reads them)
    bool make_static_maps(std::string& error);

    // (the water-volume pass: pass_closest_surface 0x80299510's targets, all a quarter of the view
    // (dta_alloc, viewport / 4): kWaterSurfaceDepth "closest_surface_depth" (agl 0x14, R32F, the capture's id5194),
    // kWaterFrontInfo "closest_front_info" (agl 9, R16F, id5195), kWaterFrontDepth "closest_front_depth" (0x14, R32F,
    // id5196), kWaterAddition "addition" (0x19, RG16F, id5197), kWaterMerge "merge" (0x2f, RGBA32F, id5193: what
    // gsys_gbuffer_albedo and the fog read when the pass ran), and the sub-passes' depth "depth" (agl 0x5c: D32F here, I).
    // The four programs: AglShader water_volume variations 2, 5, 8, 11 (DRAW_TYPE 0-3)
    enum { kWaterSurfaceDepth, kWaterFrontInfo, kWaterFrontDepth, kWaterAddition, kWaterMerge, kWaterDepth, kWaterTargets };
    Image water_t_[kWaterTargets];
    VkImageView water_view_[kWaterTargets] = {};
    int water_id_[kWaterTargets] = {-1, -1, -1, -1, -1, -1};
    Program water_prog_[4];
    Program water_plain_prog_[4];   // (the plain items' variations: DRAW_TYPE 0 SHAPE_TYPE 1, DRAW_TYPE 1..3 SHAPE_TYPE 0)
    bool water_frame_ = false;   // (while recording: the pass ran (obj+0x290 bit 4); the merge target replaces the dummy)

    // (the volume fog (the froxel chain f_802b22a0 at 0x80661a90, the composite f_802a7380 at stage 0x10), when the scene gives a SceneContext (SceneInputs::volume_fog): AglShader
    // volume_fog's four computes without clustered lights or occlusion culling (variations 0, 8, 16, 24: 879, 881, 882,
    // 889) into the froxel volumes, then fog_pre_pass TYPE 2 (variation 2) over the scene colour (cDstBuffer: its copy
    // fog_src_). Volumes: set A (accumulated: 889 writes, the composite reads) and set B (per froxel: 882 writes) of
    // in-scatter, extinction (128x72x96 B10G11R11) and shadow (R16F); the light probe and its raw twin (64x36x96
    // B10G11R11); HalfInfoRaw / HalfInfo (64x36x48 RG8); the noise #582 (64^3 R8, drawn once by noise generator 2;
    // mid-grey when its program is missing). Each id is both
    // the 3D texture and the 3D storage image)
    enum { kFog879, kFog881, kFog882, kFog889, kFogComputes };
    enum { kVolAddA, kVolMulA, kVolShadowA, kVolAddB, kVolMulB, kVolShadowB, kVolProbe, kVolProbeRaw, kVolHalfRaw, kVolHalf, kVolNoise, kFogVolumes };
    ComputeProgram fog_cs_[kFogComputes];
    Program fog_composite_;
    Image fog_vol_[kFogVolumes], fog_src_;
    int fog_vol_id_[kFogVolumes] = {-1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1};
    int fog_src_id_ = -1;
    bool fog_ready_ = false, fog_frame_ = false;
    bool fog_chain_ = false;
    bool fog_pre_frame_ = false;   // (the fog pre-pass pair cleared and drawn this frame, before the colour pass)
    // (noise generator 2 (noise_gen_holder_render, on the first pass_vegetation_compute): agl_technique_proc's noise_gradient variation 4 drawn once, slice by slice,
    // into a 64-layer R8 2D array, then copied into kVolNoise (the game renders into the 3D texture's layers directly))
    Program fog_noise_prog_;
    Image fog_noise_rt_;
    VkImageView fog_noise_rt_view_[64] = {};
    bool fog_noise_ready_ = false, fog_noise_drawn_ = false;   // (this frame's froxel chain ran before the colour pass: set A is view slots 11 / 2 / 27)
    std::string fog_why_;
    // (noise generator 1 (texdata_noise_generators 0x809eb4a0: the cellular generator, texdata_noise_cellular_ctor
    // 0x80cff070), system slot 25 gsys_user1 (view_system_slots_env_write 0x803503c0): agl_technique_proc's noise_cellular
    // variation 0 drawn once, slice by slice, into a 64-layer R8 2D array, then copied into cell_noise_ (64^3 R8, sampled
    // with wrap repeat))
    Program cell_noise_prog_;
    Image cell_noise_rt_, cell_noise_;
    VkImageView cell_noise_rt_view_[64] = {};
    int cell_noise_id_ = -1, wrap_sampler_ = 0;
    bool cell_noise_ready_ = false, cell_noise_drawn_ = false;
    std::string trace_dir_;   // (trace_begin's)
    std::string mem_tsv_, mem_bin_;   // (trace_begin_memory's, after trace_end)
    // (the vfx draws (set_vfx): per draw its program, its textures' pool ids and samplers, its mesh's place
    // in vfx_mesh_ (positions, uvs, indices))
    struct VfxGpu {
        VfxDraw d;
        Program prog;
        std::vector<std::pair<int, uint32_t>> fs_tex;   // (location, pool handle)
        std::map<std::string, VkDeviceSize> stream_off;   // (the streams' offsets in vfx_mesh_)
        VkDeviceSize idx_off = 0;
    };
    std::vector<VfxGpu> vfx_;
    std::vector<std::pair<int, Image>> vfx_images_;   // (pool id, image)
    Buffer vfx_mesh_{};
    VkImageView fog_pre_view_[2] = {VK_NULL_HANDLE, VK_NULL_HANDLE};
    uint32_t vfx_drawn_ = 0;
    // (set_vfx_port's: the port's frame, the programs by their nvn_prog's guest address (vs.object null: not translated),
    // the engine's texture / sampler descriptor ids as pool image ids (-1: not a store texture) and pool sampler ids)
    struct VfxPortGpu {
        VfxPortFrame frame;
        bool valid = false;
        std::map<uint64_t, Program> programs;
        std::map<uint32_t, int> texture_ids;
        std::map<uint32_t, uint32_t> sampler_ids;
    } vfx_port_;
    std::map<std::string, std::pair<int, Image>> vfx_port_images_;   // (store record name -> pool id, image; kept)
    // (set_cluster's: the frame's inputs (model_mirror.c struct cluster_rec's parts), the programs (variation 0, 1, 2) with
    // their location words (uniform 0, storage 0..4 by the setup's slot names), hr's ClusterData buffer (kept; its guest
    // address mapped))
    struct ClusterInputs {
        bool valid = false;
        std::vector<uint8_t> object, cluster_data, bounding_obj, index, bounding, eod, occlusion;
        uint32_t counters[16] = {};
        uint32_t eod_capacity = 0;
    } cluster_;
    bool cluster_loaded_ = false, cluster_ran_ = false, cluster_fresh_ = false;
    ComputeProgram cluster_prog_[3];
    uint32_t cluster_ubo_word_[3] = {}, cluster_ssbo_words_[3][5 * 4] = {}, cluster_set_count_ = 0;
    Buffer cluster_data_{};
    uint64_t cluster_data_guest_ = 0;
    uint32_t cluster_header_[0x24] = {};   // (the frame's header (obj+0x390) for c3 m21)
    // (set_occlusion's: the inputs, the programs and their location words (16-byte entries: the word first), the
    // geometry (one buffer: the box's vertices and u16 indices, the cylinder's vertices and its three meshes), the target
    // and the query pool)
    // (load_primitive_shapes': the geometry buffer, hr's mesh and vertex array objects, each index stream's indices and
    // each vertex array's attributes (format, offset, stride) over its vertices)
    bool load_primitive_shapes(std::string& why);
    bool prim_loaded_ = false;
    Buffer prim_geo_{};
    VkDeviceSize prim_box_vb_ = 0, prim_cyl_vb_ = 0;
    std::unique_ptr<agl::PrimitiveShapeMeshes> prim_meshes_;
    std::unique_ptr<agl::PrimitiveShapeVertexArrays> prim_arrays_;
    struct PrimIndex {
        VkDeviceSize offset = 0;
        uint32_t count = 0;
        bool lines = false;
    };
    struct PrimLayout {
        uint32_t count = 0, attr[2][3] = {};
        VkDeviceSize vb = 0;
    };
    std::map<const agl::IndexStream*, PrimIndex> prim_index_;
    std::map<const agl::VertexArray*, PrimLayout> prim_layout_;
    OcclusionInputs occ_;
    bool occ_loaded_ = false, occ_ran_ = false;
    Program occ_prog_{}, occq_prog_{};
    uint32_t occ_uniform_[1 * 4] = {}, occ_storage_[2 * 4] = {}, occq_uniform_[4 * 4] = {};
    uint32_t occ_set_count_ = 0, occq_set_count_ = 0;
    Image occ_depth_{};
    VkImageView occ_depth_view_ = VK_NULL_HANDLE;
    VkQueryPool occ_queries_ = VK_NULL_HANDLE;
    std::vector<int64_t> occ_query_of_;   // (per object: its query index, -1 none)
    uint32_t occ_query_n_ = 0;
    // (set_camera_alpha's: the inputs, the programs (draw variations 0, 1; compute 0) with their location words (16-byte
    // entries: uniform ContextUBO, ObjectUBO; storage ResultSSBO, as f_80b7caa0 registers them), the geometry (the box
    // and the cylinder's level-2 meshes), the targets, the result block's words after the frame)
    CameraAlphaInputs ca_;
    bool ca_loaded_ = false, ca_ran_ = false, ca_drew_ = false;
    Program ca_prog_[2]{};
    ComputeProgram ca_cs_{};
    uint32_t ca_uniform_[2][2 * 4] = {}, ca_storage_[2][1 * 4] = {}, ca_cs_uniform_[2 * 4] = {}, ca_cs_storage_[1 * 4] = {}, ca_sampler_[2] = {0xffffffffu, 0xffffffffu};
    uint32_t ca_set_count_ = 0, ca_cs_set_count_ = 0;
    Image ca_colour_{}, ca_depth_{};
    VkImageView ca_colour_view_ = VK_NULL_HANDLE, ca_depth_view_ = VK_NULL_HANDLE;
    int ca_colour_id_ = -1;
    Buffer ca_results_buf_{};
    std::vector<uint32_t> ca_results_;
    // (ZOO_INDIRECT_LOG: the foliage indirect reads of the last frame, their 16 bytes in indirect_log_ in order)
    static constexpr size_t kIndirectLogEntries = 1024;
    struct IndirectRead {
        std::string what;
        uint32_t limit[3];
    };
    Buffer indirect_log_{};
    std::vector<IndirectRead> indirect_reads_;
    bool load_fog(Assets& assets, std::string& error);
    // (the fog object's per-view targets: pass_fog_prepass_depth 0x8028a7f0's
    // " Depth For FogPrePass " (fog_water_depth_, 1920 D32F, cleared 1.0: the composite's cWaterDepth) and pass_fog_water
    // 0x8028b110's "FogPrePass BeforeWataer" / "FogPrePass AfterWater" (fog_pre_[0] / [1], 960x540 RGBA16F, cleared to the
    // fog object's +0x28 colour (0, 0, 0, 1), f_80dd9800: cFogPrePassBeforeWater / cFogPrePass). Their draws (the water
    // depth key draws, the fluid fog f_80295650, the vfx) are not made: the targets keep their clears)
    Image fog_water_depth_, fog_pre_[2];
    VkImageView fog_water_depth_view_ = VK_NULL_HANDLE;
    int fog_water_depth_id_ = -1, fog_pre_id_[2] = {-1, -1};
    // (pass_sun_occlusion_clear 0x80660190 at stage 8: effect_sun_occlusion_cs's clear variation (82a3a0b9, 1x1x1)
    // writes the item's 16-byte Occlusion storage (1000, 0, 0, 0); its reader, pass_scene_dispatch 0x8065fa70's effect_sun_occlusion_cs, is not run (its cParameters' writer
    // is untraced))
    ComputeProgram sun_clear_;
    bool sun_ready_ = false, sun_frame_ = false;
    bool load_sun_occlusion(Assets& assets, std::string& error);
    // (the agl sky (SceneInputs::sky): pass_sky_lut 0x802a1ab0's sky_bake_inscatter
    // variation 3 (agl_technique_pfx) over agl's fullscreen triangle (tri_, f_8090d600) into the main view set's 256x256
    // RGBA16F (sky_lut_), from the skybin's 256x32x16 part (sky_vol_); exposure_record_pass's sky_analyze (AglShader,
    // 499dbfd0) adding the sky SH into gsys_user1; sky_draw 0x802a5e20's sky_postfx_sky variation 16 into the HDR
    // colour before the opaque draws)
    Program sky_bake_, sky_draw_;
    ComputeProgram sky_analyze_;
    Image sky_lut_, sky_vol_;
    VkImageView sky_lut_view_ = VK_NULL_HANDLE;
    int sky_lut_id_ = -1, sky_vol_id_ = -1;
    Buffer tri_;
    const std::vector<uint16_t>* sky_vol_src_ = nullptr;   // (the skybin part sky_vol_ holds)
    bool sky_ready_ = false, sky_frame_ = false;
    std::string sky_why_;
    float sky_record_[16] = {};   // (gsys_user1 +0x30..+0x6c after the last frame's sky_analyze)
    bool load_sky(Assets& assets, std::string& error);
    // (the env cube (SceneInputs::env_cube), gated as pass_env_cube_capture_gate 0x80288be0 gates it (view +0x54dc bit 2,
    // [scene+0x30f0], [[x0+8]+0x540] == 1, faces [entry+0x1b8..0x1b9]): the six faces (pass_env_cube_capture_face 0x80288e50)
    // into the raw cube cube_raw_ (128^2 x 6, 8 mips, B10G11R11 as the game's #637) on the 128^2 D32F cube_depth_, the
    // cube sky [ca0]'s LUT (sky_lut_cube_, pass_vegetation_compute +0x63c) and its sky draw per face; pass_env_cubemap 0x8025fee0's
    // cubemap_mipmap (agl_common, USE_CUBEARRAY 0) for mips 1..7 and texture_cube_map (1edafd48) into the probe cube
    // cube_probe_ (gsys_cube_map, #469 / #467); env_cube_exposure_pass 0x802952b0's cube_map_probe_analyze (ab7699ee) into gsys_user1 +0x80..+0x8c)
    static constexpr uint32_t kCubeSize = 128, kCubeMips = 8;
    Image cube_raw_, cube_depth_, cube_probe_, sky_lut_cube_;
    VkImageView cube_raw_rt_[6][kCubeMips] = {}, cube_probe_rt_[6][kCubeMips] = {}, cube_depth_view_ = VK_NULL_HANDLE, sky_lut_cube_view_ = VK_NULL_HANDLE;
    int cube_raw_id_ = -1, cube_probe_id_ = -1, sky_lut_cube_id_ = -1, cube_sampler_ = 0;
    Program cube_mipmap_, cube_copy_;
    ComputeProgram cube_analyze_;
    bool cube_ready_ = false, cube_frame_ = false;
    bool cube_kept_ = false;   // (the raw cube has all six faces, of an earlier frame or of this one)
    bool cube_face_ = false;   // (while recording a cube face's draws: the cube context's system textures, renderer.cpp)
    const EnvCubeFaceCamera* cube_m21_ = nullptr;   // (the port's face being drawn: its gsys_context m21, cluster_m21; null the default)
    bool cube_static_ = false;   // (while recording: the static depth shadow's maps are drawn for this frame's key)
    uint32_t cube_face_draws_[6] = {}, cube_face_kept_[6] = {}, cube_face_culled_[6] = {};   // (instances kept / culled by the cube cull)
    uint32_t cube_face_vfx_[6] = {};   // (each face's vfx draws)
    EnvCubeRun ec_port_;               // (set_env_cube_port's run: its ops drawn in place of the six faces when it ran)
    std::vector<EnvCubeFaceCamera> ec_frame_cameras_;   // (set_env_cube_frame: hr's SetupFrame face cameras, the port's faces take them)
    std::string ec_frame_why_;         // (why there are none: the faces then take the mirrored entry's)
    // (N11: set_env_cube_frame's clusters (hr's objects; the capture's manager takes them), the faces' ClusterData buffer
    // (kept; its guest address mapped; zeroed when made) and the last frame's dispatched / skipped face clusters)
    std::shared_ptr<EnvCubeClusters> ec_frame_clusters_;
    Buffer cube_cluster_data_{};
    uint64_t cube_cluster_data_guest_ = 0;
    bool cube_cluster_fresh_ = false;
    uint32_t ec_clusters_dispatched_ = 0, ec_clusters_skipped_ = 0;
    uint32_t ec_frame_used_ = 0, ec_frame_fallback_ = 0;   // (the last frame's port faces on hr's camera / on the mirrored one)
    uint32_t ec_port_faces_ = 0;       // (the faces the port's ops drew in the last frame)
    int ec_port_drawn_ = -1;           // (the last of them, -1 none)
    std::string cube_why_;
    float cube_record_[4] = {};   // (gsys_user1 +0x80..+0x8c after the last frame's analyze)
    bool load_cube(Assets& assets, std::string& error);
    // (the per-model probe light: the manager [[g_84c9e740]+0x1e8]+0xc80 (depth_grid_buffers_create 0x80366600, N = 5000)
    // and its light_probe_interpolator (AglShader 4b03b3040d7cf076, local 128x1x1), run by cull_gpu_dispatch 0x80364080;
    // its ResultBuffer (+0x8, N x 0x90) is the draws' storage gsys_user6)
    static constexpr uint32_t kProbePoints = 5000;
    ComputeProgram probe_interp_;
    bool probe_ready_ = false, probe_frame_ = false;
    std::string probe_why_;
    uint32_t probe_points_ = 0;   // (the points the last frame's dispatch interpolated)
    bool load_probe_interp(Assets& assets, std::string& error);
    bool upload_sky_volume(const std::vector<uint16_t>& texels, std::string& error);

public:
    /// The sky passes: loaded (else why not); whether the last frame ran them, and the sky SH sky_analyze added there
    /// (gsys_user1 +0x30..+0x6c as 16 floats)
    bool sky_ready(std::string& why) const { return why = sky_why_, sky_ready_; }
    bool sky_ran() const { return sky_frame_; }
    const float* sky_record() const { return sky_record_; }
    /// The per-model probe light: loaded (else why not); the points the last frame's light_probe_interpolator ran over (0: not run)
    bool probe_ready(std::string& why) const { return why = probe_why_, probe_ready_; }
    uint32_t probe_points() const { return probe_frame_ ? probe_points_ : 0; }
    /// The env cube: loaded (else why not); whether the last frame ran it, its record words +0x80..+0x8c, each face's draws
    bool cube_ready(std::string& why) const { return why = cube_why_, cube_ready_; }
    bool cube_ran() const { return cube_frame_; }
    const float* cube_record() const { return cube_record_; }
    const uint32_t* cube_face_draws() const { return cube_face_draws_; }
    const uint32_t* cube_face_kept() const { return cube_face_kept_; }
    const uint32_t* cube_face_culled() const { return cube_face_culled_; }
    const uint32_t* cube_face_vfx() const { return cube_face_vfx_; }
    /// The probe cube (which 0) or the raw cube (1), every layer and mip: layer-major, each layer's mips in order
    bool read_cube(int which, PostImage& out, std::string& error);
    /// W6, the env cube capture: runs its port (hr/env_cube_port.h) on the compared present's hand-over; render then draws
    /// the port's ops (the engine's faces of the frame, the filter) in place of hr's six faces. Null go, or a run that
    /// did not complete, keeps hr's six faces. false: not run (why)
    bool set_env_cube_port(const GuestObjects* go, std::string& why);
    /// N11: the face cameras of hr's CubeManager::SetupFrame (hr/env_cube_port.h env_cube_frame_run) for the port's faces
    /// (each by its entry and face); a face with none takes the mirrored entry's eye and the face table's look-at (logged)
    void set_env_cube_frame(const EnvCubeFrameRun& run);
    /// The last frame's port faces drawn on hr's face camera and on the mirrored one
    uint32_t env_cube_frame_used() const { return ec_frame_used_; }
    uint32_t env_cube_frame_fallback() const { return ec_frame_fallback_; }
    /// The last frame's port faces' cluster dispatches on hr's clusters, and those not dispatched (logged)
    uint32_t env_cube_clusters_dispatched() const { return ec_clusters_dispatched_; }
    uint32_t env_cube_clusters_skipped() const { return ec_clusters_skipped_; }
    const EnvCubeRun& env_cube_port() const { return ec_port_; }
    /// The faces the port's ops drew in the last frame and the last one (-1: none)
    uint32_t env_cube_port_faces() const { return ec_port_faces_; }
    int env_cube_port_face() const { return ec_port_drawn_; }
    /// The raw cube's layer face at mip 0 (B10G11R11)
    bool read_cube_face(int face, PostImage& out, std::string& error);
    bool cell_noise_ran() const { return cell_noise_drawn_; }   // (noise generator 1 drawn: read_fog(kFogVolumes) reads it)
    /// The volume fog: loaded and ready (else why not); whether the last frame ran it
    bool fog_ready(std::string& why) const { return why = fog_why_, fog_ready_; }
    bool fog_ran() const { return fog_frame_; }
    /// Whether the last frame ran the sun occlusion clear (pass_sun_occlusion_clear)
    bool sun_clear_ran() const { return sun_frame_; }
    /// The last frame read the static depth shadow (its maps drawn, the mask variation 51)
    bool static_ran() const { return static_frame_; }
    /// After a frame with the volume fog: a volume (kVolAddA.. as above) read back
    bool read_fog(int which, PostImage& out, std::string& error);
    /// pass_closest_surface's colour targets (0 closest_surface_depth .. 4 merge) after the frame; water_ran: the last frame ran the pass
    bool read_water(int which, PostImage& out, std::string& error);
    bool water_ran() const { return water_frame_; }
    /// After a frame with the sun's shadow: the mask (which 0, RGBA8) or the linear depth (1, R32F), or with the static
    /// depth shadow its coarse map (2, D32F), or a cascade layer (3 + i, D16, two bytes a texel), read back
    bool read_shadow(int which, PostImage& out, std::string& error);
    /// The comparator's scene depth as the main view's prepass leaves it (before the colour pass): with the switch on, the
    /// frame copies it into a readback buffer after the prepass (no pass or target of the frame changes)
    void set_keep_prepass_depth(bool on) { keep_prepass_ = on; }
    bool read_prepass_depth(PostImage& out, std::string& error);
    /// With the same switch, the prepass's draw ids (a check aid: the comparator's pixel attribution): the prepass's draws
    /// replayed onto its final depth (EQUAL, no depth write) with shaders/draw_id.frag, each writing its trace number + 1;
    /// R32_UINT, 0 where no draw's fragment lands on the final depth. Only in a traced frame without a captured draw set
    bool read_prepass_ids(PostImage& out, std::string& error);
    /// The same for sun-shadow cascade c (0..2): its depthshadow draws replayed onto the cascade's final depth
    bool read_cascade_ids(int c, PostImage& out, std::string& error);
    /// The foliage tie mark, a diagnostic of the zoo's scene mode only (--tie-mark: no
    /// longer part of the checks, which are exact since the foliage lists are sorted). When on, a frame
    /// that drew foliage replays its foliage colour draws (the same programs, banks and indirect headers) once more after
    /// their own rendering into a target of the mark's own: a D32 + S8 image holding a copy of the colour pass's depth,
    /// depth test EQUAL without writes (as the colour programs test), stencil INCREMENT_AND_CLAMP on pass. Per pixel the
    /// stencil then counts the foliage colour fragments that passed (not discarded, depth equal). No target, pass or block
    /// of the frame is touched (the depth is only copied)
    void set_tie_mark(bool on) { tie_mark_ = on; }
    bool tie_mark_ran() const { return tie_mark_frame_; }
    const std::vector<uint8_t>& tie_mark() const { return tie_counts_; }   // (width x height counts, row 0 the top as read back)
    /// The same replays also blend every passing fragment's colour (the colour target's format) with MIN into one target
    /// and MAX into another: per pixel 1 where they differ in a channel, i.e. where two foliage fragments that both pass
    /// give different colours, so that the order of the draws decides the pixel; else 0
    const std::vector<uint8_t>& tie_colour() const { return tie_colour_; }
private:
    bool keep_prepass_ = false, prepass_kept_ = false;
    Buffer prepass_buf_;
    /// The draw-id targets: 0 the prepass's, 1 + c cascade c's
    struct IdTarget {
        bool kept = false;
        std::string why;   // (not kept: why)
        uint32_t width = 0, height = 0;
        Image img;
        VkImageView view = VK_NULL_HANDLE;
        Buffer buf;
    };
    IdTarget ids_[4];
    VkShaderEXT id_fs_ = VK_NULL_HANDLE;
    bool read_draw_ids(int k, PostImage& out, std::string& error);
    bool tie_mark_ = false, tie_mark_frame_ = false;
    Image mark_ds_, mark_lo_, mark_hi_;
    VkImageView mark_view_ = VK_NULL_HANDLE, mark_lo_view_ = VK_NULL_HANDLE, mark_hi_view_ = VK_NULL_HANDLE;
    // (the depth copy (4 bytes a texel), then the stencil (1), then the replays' least and greatest colours (8 + 8))
    Buffer mark_buf_;
    std::vector<uint8_t> tie_counts_, tie_colour_;
    bool make_tie_mark(std::string& error);
    bool make_draw_ids(int k, uint32_t width, uint32_t height, std::string& error);
};

}  // namespace hr
