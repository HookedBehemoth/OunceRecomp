/* hr's module interface in the game's process (docs/graphics/hr-in-process.md): what games/oot/patches/hr_host.c, in
   the game's executable, calls in hookshot_hrhost.so, which links the renderer library (hr/). Plain C with no runtime or
   renderer/ types: the module includes nothing of the game's process, and the executable nothing of hr. The executable
   loads the module with os_lib_open; the module hands it its table (hr_host_register, at the end of this file). */
#ifndef HR_HOST_H
#define HR_HOST_H
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif

/* What the executable gives at init: the folders hr reads and writes, and its log */
typedef struct {
    uint32_t size;          /* sizeof(hr_host_args) */
    const char *romfs;      /* the game's RomFS folder (the one the game itself reads) */
    const char *store;      /* the prepared texture store (the game folder's prepared/tex) */
    const char *cache;      /* hr's cache folder: decompressed shader archives, and the translated SPIR-V under spirv/ */
    int validate;           /* the device with the validation layer */
    void (*log)(const char *line);   /* one line to the run's log, from any thread (null: the executable's hr_host_log) */
    int mirror_draw;        /* hr draws what the model mirror holds (hrhost/mirror_draw.h) */
    void (*quit)(int code); /* null, or: the process ends (the log flushed) once the compared present's report is written
                               (HR_COMPARE_EXIT=1: a compare run has no tail) */
} hr_host_args;

/* 0: hr is up (its device, the assets over the RomFS and the store, the translation cache); else the reason is logged.
   Called once, on a thread of the executable's that does nothing else */
int hr_host_init(const hr_host_args *args);
/* hr's state (not started, initialising, up, failed) and its validation counts, as one log line */
void hr_host_status(int64_t present);

/* ---- the model mirror (docs/graphics/injection.md "B1 stage 1: the model mirror", hr/mirror.h): what game logic
   did to its models, as plain values. The ids are the game objects' guest addresses, opaque to hr. These need no
   hr_host_init: the executable may call them from the first model on, from any thread. */
void hr_host_mirror_log(void (*log)(const char *line));   /* (the log, before hr_host_init gives it) */
void hr_host_model_created(uint64_t model);
void hr_host_model_destroyed(uint64_t model);
void hr_host_model_grouped(uint64_t group, uint64_t model, int owned, const char *name, uint64_t impl);
void hr_host_group_shown(uint64_t group, uint64_t scene);   /* (scene 0: hidden) */
void hr_host_group_destroyed(uint64_t group);
void hr_host_group_cleared(uint64_t group);   /* (its node list emptied in place) */
/* the groups now shown, for the snapshot: up to cap of them into out; returns how many there are */
uint32_t hr_host_shown_groups(uint64_t *out, uint32_t cap);

/* A call game logic made on a model (hr/mirror.h MirrorSlot: the slot is the setter's vtable offset): a, b its index
   arguments (bone, material or shape; parameter index or on flag), other a model it names, values its floats or
   words (3x4 rows then scale, or a parameter's value). From any thread, concurrently */
void hr_host_model_call(uint64_t model, uint32_t slot, uint32_t a, uint32_t b, uint64_t other, const float *values,
                        uint32_t nvalues);
/* An instanced model's instances as game logic hands them over: each instance (its record's handle, its 3x4 rows,
   scale and flags, bit 0 drawn), then commit: the set replaces the model's last one */
void hr_host_instance(uint64_t model, uint64_t record, const float rows[12], const float scale[3], uint32_t flags);
void hr_host_instances_commit(uint64_t model);
/* The camera as game logic hands it over: its view (rows, from eye, at, up) and its projection's parameters. camera: the
   game's camera object; view_object, projection_object: its two framework objects, which the engine's views take */
void hr_host_camera_view(uint64_t camera, uint64_t view_object, const float rows[12], const float eye[3], const float at[3],
                         const float up[3]);
void hr_host_camera_projection(uint64_t camera, uint64_t projection_object, float near_, float far_, float fovy, float aspect,
                               const float offset[2]);
/* Cross-check: the engine's main view took view_object's matrix and projection_object's parameters (near, far, fovy,
   aspect, offset x, y) */
void hr_host_check_camera(uint64_t view_object, const float rows[12], uint64_t projection_object, const float params[6]);
/* Game logic binding a camera to a layer (camera_layer_bind 0x83b166e0): the layer object, its index in the layer
   table, the view and projection objects it now holds (L+0x78, L+0x80) and the camera slot */
void hr_host_camera_bind(uint64_t layer, uint32_t index, uint64_t view_object, uint64_t projection_object, uint32_t slot);
/* A model scene's env set applied (env_set_apply 0x80c7b590): the scene, whether it is the Main scene, the set's name,
   its index and the data set */
void hr_host_env_set(uint64_t scene, int main, const char* name, uint32_t set, uint32_t data_set);
/* The frame's environment (scene_env_wm_apply 0x803da7d0's entry, hr::MirrorEnv): the palette values and colours (rgba)
   by index, the flags (bit 0: 0x75 HemiLightIsEnableExposureLink) and the wm words (W+0x6b0, +0x6b4, +0x6bc, +0xb2c,
   +0xb30, +0xb34, +0x8a4, +0x2ec) */
void hr_host_env_palette(const uint32_t* value_index, const float* values, uint32_t n_values, const uint32_t* color_index,
                         const float* colors, uint32_t n_colors, uint32_t flags, const float* words, uint32_t n_words);
/* The world's WorldParam the WorldMgr selects (wm_world_param_select 0x803edb40's name, each frame) */
void hr_host_world_param(const char* name);
/* The light probes' folder the bake streaming requests (f_80fd2c00's request path, Bake/Probe/Scene/<map>) */
void hr_host_probe_folder(const char* path);
/* The models' lighting inputs (hr::MirrorLighting): a shape user param (shape_user_param_write 0x800a8ae0's unit, index
   and 4 words), a probe point (probe_points_set 0x82d03360's slot and point), a pre-actor instance record's bake words
   (f_83b0dcd0: the param index and the two words), a streaming position (0 the bake grid's, 1 the probe streaming's) */
void hr_host_shape_param(uint64_t unit, uint32_t index, const uint32_t* words);
void hr_host_probe_point(uint32_t slot, const float* point);
void hr_host_instance_bake(uint64_t record, uint32_t index, uint32_t w0, uint32_t w1);
/* The precomputed culling's inputs at one update (game::PrecomputedCulling; cull_precomputed 0x82bdf4cc, before it searches
   the boxes), and the update's result, which is the check */
typedef struct hr_host_hidden_boxes {
    char stage[128];
    float eye[3], player[3];        /* the second position is (eye x, player y, eye z) */
    uint32_t second_position, event_running, flags48, flags4c;
    int32_t candidates, active, kept, entries;   /* the capacities */
    uint32_t base_count;
    float base[10][3];
} hr_host_hidden_boxes;
typedef struct hr_host_hidden_boxes_result {
    uint32_t state, flags4c, active_count, list_count;
    uint64_t active[64];
    uint64_t list_box[128];
    uint32_t list_size[128];        /* a list's placements; bit 31: active; 0x7fffffff: not loaded */
} hr_host_hidden_boxes_result;
void hr_host_instance_probe(uint64_t instance, uint32_t slot);   /* a pre-actor instance's probe point slot (f_83b0ea10) */
void hr_host_hidden_boxes_input(const hr_host_hidden_boxes *in);
void hr_host_hidden_boxes_check(const hr_host_hidden_boxes_result *r);   /* of the last input */
/* A row of the bake option table (gsys::BakeOptionTable) */
void hr_host_bake_option(uint32_t row, const char *name, uint32_t enabled);
/* The key of the bake entry whose words an owner has: kind 0 a unit, 1 a pre-actor instance record. Kind 2: a
   unit of a placement, whose id is in guid */
void hr_host_bake_key(uint64_t owner, int kind, uint64_t guid, uint32_t check);
void hr_host_stream_position(uint32_t which, const float* p);
/* A per-material parameter game logic sets on a unit (ModelUnit vfuncs +0x108..+0x178); the foliage scene's names and
   kind bits (foliage_scene_setup); a frame's foliage inputs (cull_frame_begin: the wind's 8 words, the step rate, the
   0x32 flag bytes) */
void hr_host_material_param(uint64_t unit, uint32_t material, uint32_t param, const uint8_t* bytes, uint32_t size);
void hr_host_foliage_scene(const char* a, const char* b, const char* c, uint32_t kind_bits);
void hr_host_foliage_frame(const float* wind, float step, const uint8_t* flags);
/* A model's resource: a bfres model of a loaded file (res_model: its handle; the file's and the model's names), the bfres
   model a model is made from, and the unit's actor-info words as the game set them (flags, DisplayRadius, half diagonal) */
void hr_host_resource_model(uint64_t res_model, const char *file_name, const char *model_name);
void hr_host_model_resource(uint64_t model, uint64_t res_model);
void hr_host_unit_info(uint64_t model, uint32_t flags, float display_radius, float half_diagonal);
/* model_lod_table_write 0x80516d50's entry: the unit, its Q words (q: 0x98 bytes from Q = [[mu+0x78]+0x18]), its owner
   [mu+0x88] (0: none) with the owner's vtable and words (s: w+0xe20, w+0xe30, b+0xe36 as a word, f+0xd84, +0xd88, +0xd8c, +0xd90) */
void hr_host_unit_lod(uint64_t model, const uint8_t* q, uint64_t owner, uint64_t vtable, const uint32_t* s);
/* shape_block_lod_seed_write's store of the unit's Q+0x40 / +0x44 (the placement's LOD coefficients, float bits) */
void hr_host_unit_lod_coef(uint64_t model, uint32_t q40, uint32_t q44);
/* Visibility as the setters write it: a model's views word (w[mu+8]), an instance record's drawn bit, a group's flag
   byte g+0x240 at creation and its release (g+0x241 bit 0) */
void hr_host_model_views(uint64_t model, uint32_t views);
void hr_host_instance_shown(uint64_t record, int shown);
void hr_host_group_flags(uint64_t group, uint32_t flags);
void hr_host_group_released(uint64_t group);
/* actor_model_state_update writing view bit 0 of w[mu+8]; game logic requesting a group into walk list k (the store of
   model_group_walk_list_add and its inlined copies); the host's fence closing the frame's window of requests; the
   cross-check of the window against the engine's walk lists at the fence */
void hr_host_model_view_bit0(uint64_t model, int on);
void hr_host_walk_add(uint64_t group, uint8_t list);
void hr_host_walk_frame(void);
void hr_host_check_walk(uint64_t group, uint8_t list);
void hr_host_check_walk_end(void);
/* The terrain module: a tera scene loaded from its tscb (tera_scene_load_tscb: the scene object and the load's name), and
   a view's per-frame update with its LOD scale (tera_scene_view_update) */
void hr_host_terrain_scene(uint64_t scene, const char* path);
void hr_host_terrain_view(uint64_t scene, uint32_t view, float lod_scale);
/* The LOD centre: the setter f_80b0df00 storing a view entry's pending centre, and the view update taking it; the scene's
   unload f_80a2ee50 */
void hr_host_terrain_centre_set(uint64_t scene, uint64_t entry, const float* centre);
void hr_host_terrain_centre_take(uint64_t scene, uint64_t entry);
void hr_host_terrain_scene_unload(uint64_t scene);
void hr_host_terrain_scene_placed(uint64_t scene, const float offset[3], const char *bake_variant);
/* Poses: a model's skeleton object (SK), a bone record a pose writer wrote (keyed by SK), and the engine's bone world
   matrices at the fence for the cross-check of hr's skeleton pass */
void hr_host_model_skeleton(uint64_t model, uint64_t skeleton);
void hr_host_pose_record(uint64_t skeleton, uint32_t bone, uint32_t flags, const float rows[12], const float scale[3]);
/* An animation object applied to a skeleton (guest addresses, live for the call): hr computes the pose itself. 0: not one it
   computes, the caller hands over the records */
int hr_host_pose_anim(uint64_t anim, uint64_t skeleton);
/* The game binds an animation; made_for: the skeleton file it was made for, or 0 */
void hr_host_pose_bind(uint64_t anim, uint64_t made_for);
/* Just before a callback of the game changes the animation's results */
void hr_host_pose_callback(uint64_t anim);
/* The steps of a mixed pose, each called just before the game's own (blender: the game's). reference: the animation a
   difference is against, else 0. blend_callback: before the game's callback on the mix; blend_result: after the game's
   apply; 0: not one hr computes, the caller hands over the records */
void hr_host_blend_clear(uint64_t blender);
void hr_host_blend_begin(uint64_t blender, uint32_t is_difference, uint32_t rotation_blend);
void hr_host_blend_add(uint64_t blender, float weight, uint64_t anim, uint64_t reference);
/* a bone's weight in the animation being added, after the game's callback */
void hr_host_blend_weight(int32_t bone, float weight);
void hr_host_blend_end(uint64_t blender);
void hr_host_blend_callback(uint64_t blender);
void hr_host_blend_apply(uint64_t blender);
int hr_host_blend_result(uint64_t blender, uint64_t skeleton);
/* A material animation (weight: how far it goes) or a bone visibility animation about to be applied to a unit */
void hr_host_apply_material_anim(uint64_t unit, uint64_t anim, float weight);
void hr_host_apply_bone_visibility_anim(uint64_t unit, uint64_t anim);
/* the thread's last animation is applied by the game too: a check */
void hr_host_check_applied_anim(void);
void hr_host_check_bone_world(uint64_t model, uint32_t bone, const float rows[12]);
/* hr draws the mirror's shown models now, on its own worker, into out_dir (needs hr_host_init with mirror_draw) */
void hr_host_mirror_draw(const char *out_dir, int64_t present);
/* The cross-check at the fence: the engine's fields, which must equal the calls' state. Begin, then any of these */
void hr_host_check_begin(void);
void hr_host_check_bone(uint64_t model, uint32_t bone, const float rows[12], const float scale[3], uint32_t flags);
void hr_host_check_visibility(uint64_t model, const uint32_t *bone_bits, uint32_t nbone_words, const uint32_t *shape_bits,
                              uint32_t nshape_words);

/* One placement: a world 3x4, rows (translation at [3], [7], [11]), scale included */
typedef struct {
    float world[12];
} hr_host_placement;
/* One model of a shown group, as the snapshot read it */
typedef struct {
    uint64_t model;
    const char *name;            /* (NULL or "": not named) */
    uint64_t impl;               /* (its class: the vtable's guest address) */
    uint32_t node;
    uint16_t parent, parent_bone;   /* (0xffff: a root) */
    uint8_t node_flags;
    uint8_t placed_by_group;     /* (world is the group's matrix x its scale) */
    uint8_t instanced;           /* (instances, not world) */
    int32_t scene_id;
    uint32_t shape_bits[4];      /* (the shape visibility bits [mu+0xe8], shapes 0..127) */
    uint32_t bone_bits[8];       /* (the bone visibility bits [mu+0xe0], bones 0..255) */
    hr_host_placement world;
    uint32_t ninstances, instance_slots;
    const hr_host_placement *instances;
    uint16_t unit_flags;         /* (h[mu+0x12]: bit 8, the model's placement is pending) */
} hr_host_model;
typedef struct {
    uint64_t group, scene;
    float world[12], scale[3];
    int custom_placement;
    uint32_t nmodels;
    const hr_host_model *models;
} hr_host_group;
/* The fence's snapshot of the engine's fields, a cross-check only: begin, one call per shown group (a placed model's
   world is compared with its kWorld call), end. dump: the mirror's models and the cross-check logged after the end */
void hr_host_frame_begin(int64_t frame);
void hr_host_group_state(const hr_host_group *g);
void hr_host_frame_end(int dump);

/* ---- the in-process comparator (work/handover/compare.md): at a fence frame the engine hands over each selected
   target of its own frame, and hr compares its passes with them in pass order once its frame for that present is drawn.
   Every pointer is valid during the call only: hr copies what it keeps. */
typedef struct {
    uint8_t stage;               /* the NVN stage: 0 VS, 1 FS (as the drawlog / blockdump number them), 5 compute */
    uint8_t kind;                /* 0 a uniform block (constant bank), 1 a storage buffer */
    uint16_t slot;               /* the bank (c0..c17) or the storage binding */
    uint32_t size;               /* bytes: with bytes, their count (the range the program reads, at most the bound
                                    size); without, the bound size */
    uint64_t address;            /* the guest GPU address (a key only) */
    const uint8_t *bytes;
} hr_cmp_binding;
typedef struct {
    uint32_t ls, dn;             /* the drawlog / blockdump key */
    uint64_t keys[2];            /* the VS (or mesh) and FS code keys, as the drawlog writes them (0: none) */
    uint32_t count, instances;   /* the index (or vertex) count and the instance count */
    uint32_t nbindings;
    const hr_cmp_binding *bindings;
} hr_cmp_draw;
typedef struct {
    uint32_t size;               /* sizeof(hr_cmp_target) */
    int64_t present;             /* the fence frame (the present the engine's frame is shown at, as debug.dump counts) */
    const char *name;            /* the targets.json name: "sky_lut", "nld", "fog_pre_before", "scene", ... */
    uint32_t step;               /* the pass's frame step (index.tsv step) */
    uint64_t program;            /* the pass's last program key (List::pass last_prog) */
    char att[4];                 /* "c0".."c7" or "d0" */
    uint32_t format;             /* the attachment's VkFormat */
    uint32_t width, height, level, layer;   /* the extent of that level */
    const void *texels;          /* the level / layer's texels in that format, rows tightly packed (depth: the depth aspect,
                                    D32 as float, D24 in the low 24 bits of a uint32, D16 as uint16) */
    uint64_t texel_bytes;
    uint64_t hash;               /* XXH64 (seed 0) over texels[0..texel_bytes) */
    uint32_t ndraws;
    const hr_cmp_draw *draws;    /* the draws that wrote the target in its pass, in draw order */
} hr_cmp_target;
/* The switch: compare at present `present` (-1: off), or every `every` presents from it (0: once); out_dir gets the
   two diverging targets and the report when a comparison fires (nothing otherwise). Off until called */
void hr_host_cmp_config(int64_t present, int64_t every, const char *out_dir);
/* One selected engine target of a fence frame, from any thread */
void hr_host_cmp_game_target(const hr_cmp_target *t);
/* The engine's frame `present` has handed over all its targets */
void hr_host_cmp_game_done(int64_t present);

/* (the model mirror's entries above without their declaration until now) */
void hr_host_unit_seed(uint64_t unit, float seed);
void hr_host_instance_seed(uint64_t record, float seed);
void hr_host_model_cull_flags(uint64_t model, uint32_t flags);
void hr_host_model_sphere(uint64_t model, const float *sphere);
void hr_host_model_shape_flags(uint64_t model, uint32_t unit_2fc, uint32_t count, const uint32_t *pairs);
void hr_host_engine_block(uint32_t bank, long long present, const uint8_t *bytes, uint32_t size);
/* ---- the translated frame (libs, docs/graphics/seam/frame-spine.md): called instead of the game's functions, on the
   game's threads and objects. The NVN functions are the renderer's, as the game calls them */
#ifdef __cplusplus
namespace nvn { struct Procs; }
namespace engine { struct Calls; struct Addresses; }
typedef nvn::Procs spine_nvn;
typedef engine::Calls spine_calls;
typedef engine::Addresses spine_addresses;
#else
typedef struct spine_nvn spine_nvn;               /* (libs/include/nvn/nvn_ProcList.h) */
typedef struct spine_calls spine_calls;           /* (libs/include/engine/engine_CallList.h) */
typedef struct spine_addresses spine_addresses;
#endif
void hr_host_spine_setup(const spine_nvn *procs, const spine_calls *calls, const spine_addresses *addresses);
void hr_host_spine_layer_lists_call(void *holder, const void *lists, int32_t count);
void hr_host_spine_layer_list_record_post(void *display, void *layer, int32_t sort_key);
void hr_host_spine_layer_pre_draw(void *layer, void *step);
void hr_host_spine_layer_item_step(void *layer, void *step);
void hr_host_spine_layer_step_kind0(void *pipeline, void *step, int32_t view);
void hr_host_spine_layer_decals_static_shadow(void *pipeline, void *step, int32_t view);
void hr_host_spine_record_frame(uint32_t parts);
void hr_host_spine_layer_job_run(void *job);
void hr_host_spine_layer_scene_layers(void *pipeline, void *step, int32_t view);
void hr_host_spine_layer_post_effects(void *pipeline, void *step, int32_t view);
void hr_host_spine_layer_step_kind9(void *pipeline, void *step, int32_t view);
void hr_host_spine_layer_lists_sort_and_call(void *display, void *holder, uint32_t sorts);
void hr_host_spine_layer_lists_caller(void *renderer, void *holder, uint32_t display);
void hr_host_spine_smaa(void *smaa, void *holder, void *color, uint64_t size, void *output, uint64_t offset, uint32_t flags);
void hr_host_spine_layer_target_begin(void *step);
void hr_host_spine_half_color(void *config, void *holder, uint32_t view_slot, uint32_t kind);
void hr_host_spine_scene_source_draw(void *source, void *holder, uint32_t view_slot, void *view);
void hr_host_spine_fog_reduced(void *source, void *holder, uint32_t view_slot, void *view);
void hr_host_spine_gpu_cull(void *cull, void *holder, void *input);
uint32_t hr_host_spine_color_copy_capturing(const void *pass);
void hr_host_spine_color_copy(void *pass, const void *event);
void hr_host_spine_scene_phase(void *scene, const void *event);
void hr_host_spine_cube_face(void *scene, const void *event);
void hr_host_spine_stars(void *stars, void *holder, void *view);
void hr_host_spine_scene_dispatch(void *pass, void *holder, void *config);
void hr_host_spine_copy_texture(void *from, void *holder, void *to);
void hr_host_spine_vfx_compute(void *emitter, void *command, void *info);
void hr_host_spine_before_water(void *pass, void *event);
void hr_host_spine_fluid_effects(void *fluid, void *holder, uint32_t slot, void *view, int32_t is_fog);
void hr_host_spine_vfx_scene_method(void *view, void *holder, void *views, uint32_t method, uint32_t variation, void *context, int32_t kind);
void hr_host_spine_tone_mapping(void *pass, void *holder, void *input);
uint64_t hr_host_spine_main_screen(void *screen, void *holder);
void hr_host_spine_window_blit(void *blit, void *holder, void *window);
void hr_host_spine_frame(int64_t present);   /* (each present: spine_calls.cpp) */
void hr_host_spine_pass_opaque_xlu(void *pipeline, void *step, int32_t view);
void hr_host_spine_layer_step_kind1(void *pipeline, int32_t view);
/* (the drawing helpers: spine_draw.cpp) */
void hr_host_spine_init_state(void *state);
void hr_host_spine_apply_state(const void *state, void *holder);
void hr_host_spine_bind_program(const void *program, void *holder);
uint32_t hr_host_spine_resolve_program(uint32_t *dirty, const void *program);
uint32_t hr_host_spine_bind_texture(const void *program, void *holder, uint32_t slot, void *sampler);
uint32_t hr_host_spine_bind_block(const void *block, void *holder, uint32_t location, int32_t element);
void hr_host_spine_set_viewport(const void *viewport, void *holder, const void *buffer);
void hr_host_spine_push_target(void *holder, void *target, const char *name);
void hr_host_spine_pop_target(void *target, void *holder);
void hr_host_spine_draw_indices(const void *indices, void *holder, uint32_t primitive, uint32_t instances);
void hr_host_spine_bind_vertex_buffers(const void *array, void *holder);
void hr_host_spine_bind_vertex_states(const void *array, void *holder);
void hr_host_spine_set_targets(const void *buffer, void *holder, uint32_t flags, uint32_t keep);
void hr_host_spine_begin_targets(void *buffer, void *holder, uint32_t flags);
void *hr_host_spine_texture_handle_take(void *manager, const int32_t *id);
void hr_host_spine_texture_builder_set(const void *shape, void *builder);
int32_t hr_host_spine_texture_register(void *manager, const void *texture, const void *view, const char *name);
void hr_host_spine_textures_drain(void *manager, uint32_t list);
void hr_host_spine_texture_measure(void *shape);
void hr_host_spine_texture_reset_swizzle(void *texture);
void hr_host_spine_texture_set_memory(void *texture, const void *memory, uint32_t flags);
void hr_host_spine_texture_reregister(void *texture, const void *view, uint32_t forced);
int32_t hr_host_spine_texture_view_register(void *manager, const void *memory, const void *shape, const void *view, const char *name);
uint32_t hr_host_spine_image_bind(void *image, void *holder, uint32_t location, int32_t slot);
void hr_host_spine_system_textures_write(void *view, uint32_t table);
void hr_host_spine_texture_sampler_update(void *sampler, uint32_t dirty);
uint32_t hr_host_spine_texture_sampler_refresh(uint32_t *state, void *sampler);
int32_t hr_host_spine_sampler_register(void *manager, const void *desc, const char *name);
int32_t hr_host_spine_sampler_register_at(void *manager, uint32_t index, const void *desc, uint32_t hash, const char *name);
void hr_host_spine_sampler_release(int16_t *id);
void hr_host_spine_program_create(void *program);
void hr_host_spine_program_resolve(void *program, uint32_t dirty);
void *hr_host_spine_uniform_ring_allocate(const void *data, uint64_t size);
void hr_host_spine_sampler_show(void *sampler, const void *texture, uint32_t is_new);
void hr_host_spine_sampler_show_default(void *sampler);
void hr_host_spine_image_show(void *image, const void *texture, uint32_t level, uint32_t layer);
void hr_host_spine_target_show(void *target, const void *texture, uint32_t level, uint32_t layer);
void hr_host_spine_target_init(void *target, const void *texture, uint32_t level, uint32_t layer, uint32_t is_depth);
void hr_host_spine_compute_list_begin(void *holder, void *parent, uint32_t kind, uint32_t options, int32_t sort_key);
void hr_host_spine_scene_end(void *scene, const void *event);
void hr_host_spine_depth_grid_end(void *buffer, void *holder, uint32_t has_xlu);
void hr_host_spine_depth_grid_bind(const void *grid, void *holder, const void *program, int32_t view);
void hr_host_spine_clear_target(const void *buffer, void *holder, int32_t index, uint32_t flags, const void *color, int32_t stencil, const void *viewport, float depth);
void hr_host_spine_set_up_targets(void *buffer, void *holder, const void *viewport, uint32_t flags, uint32_t clear_flags, const void *values);
void hr_host_spine_draw_texture(void *holder, const void *program, const void *draw);
void hr_host_spine_draw_reduced_texture(void *holder, const void *draw, uint32_t reduction, float value);
void hr_host_spine_wet_mask(void *pass, void *holder, uint32_t view_slot, const void *input);
void hr_host_spine_blit_copy(void *holder, const void *draw);
void hr_host_spine_reflection(void *reflection, void *holder, uint32_t view_slot, const void *buffer);
void hr_host_spine_reflection_channels(const void *reflection, void *channels);
void hr_host_spine_light_visibility(void *shadows, void *holder, const void *input);
void hr_host_spine_shadow_map(void *map, void *holder, uint32_t mode);
void hr_host_spine_shadow_bias(void *shadows, const void *draw);
void hr_host_spine_static_shadow_bias(void *shadows, const void *draw);
void *hr_host_spine_light_prepass_textures(void *receiver, void *holder, uint32_t viewSlot, uint32_t width, uint32_t height);
void hr_host_spine_skin_shading(void *pass, void *holder, void *view, void *config);
void hr_host_spine_lens_flare_occlusion(void *occlusion, void *holder, uint32_t view, void *depth);
void hr_host_spine_lens_flare(void *flare, void *holder, uint32_t view, void *buffer, const void *viewport, const void *occlusion);
void hr_host_spine_bloom(void *bloom, void *holder, uint32_t view, const void *argument, uint32_t is_kept);
void hr_host_spine_dof(void *stage, void *holder, void *draw);
void hr_host_spine_deferred_lighting(const void *pass, void *holder, const void *input);
void *hr_host_spine_dta_alloc(void *dta, void *holder, const void *desc, uint32_t flags, uint64_t caller);
typedef struct {   /* (agl::DynamicTexturePlaces::Counts) */
    uint64_t allocations, placed, slots_made, evicted, outside, parked, given_again, released, stolen;
    uint64_t slot_size, peak_slot_size, range_size, backed_size, peak_held_size;
    uint32_t slots, used_slots, parked_now;
} hr_texture_places;
void hr_host_spine_texture_places_present(void);   /* (at each present) */
void hr_host_spine_texture_places(hr_texture_places *out);
void hr_host_spine_dta_free(void *dta, void *texture);
void hr_host_spine_begin_view(const void *view, void *holder);
void hr_host_spine_barrier(const void *target, void *holder, const uint32_t *stages);
void *hr_host_spine_check_pool_make(const void *pool);   /* (a copy that a render job can be recorded from without effect) */
void hr_host_spine_check_pool_free(void *copy);
void hr_host_spine_sun_shadow_pass(void *shadow, void *holder, void *view);
void hr_host_spine_linear_depths(void *config, void *holder, uint32_t view_slot);
void hr_host_spine_reduced_depth(void *config, void *holder, uint32_t view_slot, uint32_t mask, uint32_t second, uint32_t quarter, uint32_t from_linear);
void hr_host_spine_depth_allocate_raw(void *buffer, void *holder, uint32_t level, uint32_t option);
void hr_host_spine_depth_allocate_linear(void *buffer, void *holder, uint32_t level);
void hr_host_spine_depth_draw(void *buffer, void *holder, uint32_t level, uint32_t flags);
void hr_host_spine_depth_set_texture(void *buffer, uint32_t level, uint32_t kind, void *texture);
void hr_host_spine_depth_gather_grid(void *buffer, void *holder);
void hr_host_spine_sun_occlusion_clear(void *occlusion, void *holder);
uint32_t hr_host_spine_depth_gather_is_translated(void *buffer);
void hr_host_spine_xlu_zprepass(void *groups, void *holder, void *view, uint32_t item_mask, uint32_t quiet, void *arg, uint32_t camera);
void hr_host_spine_reprojection(void *views, void *holder, uint32_t view, void *depth);
void hr_host_spine_shading_rate_image(void *part, void *holder, void *view, const void *config, const void *texture_b, const void *texture_d, uint32_t has_surface);
void hr_host_spine_scene_depth_prepare(void *config, void *holder, uint32_t view, uint32_t options, const void *frustum);
void hr_host_spine_soft_edge_depth(void *config, void *holder, uint32_t view, uint32_t in_list, uint32_t moves_format);
void hr_host_spine_foliage_culling(void *context, void *holder, void *view);
void hr_host_spine_foliage_mesh_placement(void *system, void *holder, void *view);
void hr_host_spine_foliage_shadow_impostors(void *system, void *holder, void *view);
void hr_host_spine_occlusion_depth(void *buffer, void *holder, const void *callback, const void *view);
uint32_t hr_host_spine_occlusion_queries(void *set, void *holder, uint32_t view, uint32_t report);
void hr_host_spine_pipeline_hook(void *hooks, uint32_t hook, void *holder, int32_t point, void *pipeline, void *view);
void hr_host_spine_camera_alpha(void *renderer, void *holder, uint32_t view);
void hr_host_spine_vegetation_compute(void *pass, const void *event);
void hr_host_spine_sky_tables(void *sky, void *holder, uint32_t view);
void hr_host_spine_sampled_view(void *views, void *holder, uint32_t view, void *texture);
void hr_host_spine_decal_ao(void *decals, void *holder);
void hr_host_spine_scene_clear(void *config, void *holder, void *view, const void *debug);
void hr_host_spine_depth_write_constants(void *buffer);
void hr_host_spine_gbuffer_merge(void *format, void *holder);
uint64_t hr_host_spine_use_value(const void *target);
void hr_host_spine_render_job(void *queue, void *holder, void *pool, const void *key, void *pass, const void *range,
                              void *inline_arg, uint32_t dry);
uint32_t hr_host_spine_material_bind(void *context, const void *item);
void hr_host_spine_env_block_write(void *pass, int32_t index);
uint32_t hr_host_spine_pass_jobs(void *view, void *holder, uint32_t pass);
void hr_host_spine_pass_key(void *view, void *holder, const void *key);
void hr_host_spine_pass_inline(void *queue, void *holder, const void *key, void *pass, const void *range, uint32_t flags,
                               void *out, void *inline_arg);
void hr_host_player_wind(const float *words);
void hr_host_scene_clocks(const uint8_t *bytes);

/* ---- how the module and the executable find each other (docs/graphics/hr-in-process.md). The executable opens the
   module (os_lib_open) and looks nothing up by name: the module's constructor hands the executable its table, every
   function above, through hr_host_register. The module's calls into the executable (HR_HOST_EXE_IMPORTS, and the
   image's names, games/oot/patches/image_symbols.h, built with HOS_IMAGE_IMPORT) are weak references the dynamic
   linker binds when the module is opened, to the executable's exports of those names (ounce/builder link.rs); the
   module links with --no-undefined, so nothing else may be undefined */
#define HR_HOST_API(X) \
    X(spine_draw_texture) \
    X(spine_bloom) \
    X(spine_lens_flare_occlusion) \
    X(spine_lens_flare) \
    X(spine_dof) \
    X(spine_deferred_lighting) \
    X(spine_skin_shading) \
    X(spine_wet_mask) \
    X(spine_light_visibility) \
    X(spine_shadow_map) \
    X(spine_shadow_bias) \
    X(spine_static_shadow_bias) \
    X(spine_light_prepass_textures) \
    X(spine_blit_copy) \
    X(spine_reflection) \
    X(spine_reflection_channels) \
    X(spine_draw_reduced_texture) \
    X(spine_program_create) \
    X(spine_program_resolve) \
    X(spine_texture_reregister) \
    X(spine_texture_view_register) \
    X(spine_image_bind) \
    X(spine_system_textures_write) \
    X(spine_texture_sampler_update) \
    X(spine_texture_sampler_refresh) \
    X(spine_sampler_register) \
    X(spine_sampler_register_at) \
    X(spine_sampler_release) \
    X(spine_init_state) \
    X(spine_apply_state) \
    X(spine_bind_program) \
    X(spine_resolve_program) \
    X(spine_bind_texture) \
    X(spine_bind_block) \
    X(spine_set_viewport) \
    X(spine_push_target) \
    X(spine_pop_target) \
    X(spine_draw_indices) \
    X(spine_bind_vertex_buffers) \
    X(spine_bind_vertex_states) \
    X(spine_barrier) \
    X(spine_set_targets) \
    X(spine_begin_targets) \
    X(spine_begin_view) \
    X(spine_dta_alloc) \
    X(spine_dta_free) \
    X(spine_texture_places_present) \
    X(spine_texture_places) \
    X(spine_uniform_ring_allocate) \
    X(spine_sampler_show) \
    X(spine_sampler_show_default) \
    X(spine_image_show) \
    X(spine_target_show) \
    X(spine_target_init) \
    X(spine_clear_target) \
    X(spine_set_up_targets) \
    X(spine_compute_list_begin) \
    X(spine_depth_grid_bind) \
    X(spine_depth_grid_end) \
    X(spine_scene_end) \
    X(spine_setup) \
    X(spine_half_color) \
    X(spine_scene_dispatch) \
    X(spine_color_copy) \
    X(spine_color_copy_capturing) \
    X(spine_gpu_cull) \
    X(spine_cube_face) \
    X(spine_stars) \
    X(spine_scene_phase) \
    X(spine_scene_source_draw) \
    X(spine_fog_reduced) \
    X(spine_copy_texture) \
    X(spine_fluid_effects) \
    X(spine_before_water) \
    X(spine_vfx_compute) \
    X(spine_vfx_scene_method) \
    X(spine_tone_mapping) \
    X(spine_main_screen) \
    X(spine_window_blit) \
    X(spine_layer_lists_caller) \
    X(spine_smaa) \
    X(spine_layer_target_begin) \
    X(spine_texture_handle_take) \
    X(spine_texture_builder_set) \
    X(spine_texture_register) \
    X(spine_textures_drain) \
    X(spine_texture_measure) \
    X(spine_texture_reset_swizzle) \
    X(spine_texture_set_memory) \
    X(spine_layer_lists_sort_and_call) \
    X(spine_layer_scene_layers) \
    X(spine_layer_post_effects) \
    X(spine_layer_step_kind9) \
    X(spine_material_bind) \
    X(spine_env_block_write) \
    X(spine_sun_shadow_pass) \
    X(spine_use_value) \
    X(spine_linear_depths) \
    X(spine_reduced_depth) \
    X(spine_depth_allocate_raw) \
    X(spine_depth_allocate_linear) \
    X(spine_depth_draw) \
    X(spine_depth_set_texture) \
    X(spine_depth_gather_grid) \
    X(spine_sun_occlusion_clear) \
    X(spine_depth_gather_is_translated) \
    X(spine_xlu_zprepass) \
    X(spine_gbuffer_merge) \
    X(spine_scene_clear) \
    X(spine_scene_depth_prepare) \
    X(spine_reprojection) \
    X(spine_vegetation_compute) \
    X(spine_sky_tables) \
    X(spine_sampled_view) \
    X(spine_decal_ao) \
    X(spine_foliage_culling) \
    X(spine_foliage_mesh_placement) \
    X(spine_foliage_shadow_impostors) \
    X(spine_occlusion_depth) \
    X(spine_occlusion_queries) \
    X(spine_pipeline_hook) \
    X(spine_camera_alpha) \
    X(spine_shading_rate_image) \
    X(spine_soft_edge_depth) \
    X(spine_depth_write_constants) \
    X(spine_render_job) \
    X(spine_check_pool_make) \
    X(spine_check_pool_free) \
    X(spine_pass_inline) \
    X(spine_pass_jobs) \
    X(spine_layer_pre_draw) \
    X(spine_pass_key) \
    X(spine_layer_lists_call) \
    X(spine_layer_list_record_post) \
    X(spine_layer_item_step) \
    X(spine_layer_step_kind0) \
    X(spine_layer_decals_static_shadow) \
    X(spine_record_frame) \
    X(spine_frame) \
    X(spine_layer_job_run) \
    X(spine_pass_opaque_xlu) \
    X(spine_layer_step_kind1) \
    X(init) \
    X(mirror_log) \
    X(model_created) \
    X(model_destroyed) \
    X(model_grouped) \
    X(group_shown) \
    X(group_destroyed) \
    X(group_cleared) \
    X(shown_groups) \
    X(model_call) \
    X(check_begin) \
    X(check_bone) \
    X(check_visibility) \
    X(instance) \
    X(instances_commit) \
    X(camera_view) \
    X(camera_projection) \
    X(check_camera) \
    X(camera_bind) \
    X(env_set) \
    X(env_palette) \
    X(world_param) \
    X(probe_folder) \
    X(shape_param) \
    X(probe_point) \
    X(instance_bake) \
    X(bake_key) \
    X(bake_option) \
    X(instance_probe) \
    X(hidden_boxes_input) \
    X(hidden_boxes_check) \
    X(stream_position) \
    X(material_param) \
    X(unit_seed) \
    X(instance_seed) \
    X(model_cull_flags) \
    X(model_sphere) \
    X(model_shape_flags) \
    X(engine_block) \
    X(player_wind) \
    X(scene_clocks) \
    X(foliage_scene) \
    X(foliage_frame) \
    X(resource_model) \
    X(model_resource) \
    X(unit_lod) \
    X(unit_lod_coef) \
    X(unit_info) \
    X(model_views) \
    X(instance_shown) \
    X(group_flags) \
    X(group_released) \
    X(model_view_bit0) \
    X(walk_add) \
    X(walk_frame) \
    X(check_walk) \
    X(check_walk_end) \
    X(terrain_scene) \
    X(terrain_view) \
    X(terrain_centre_set) \
    X(terrain_centre_take) \
    X(terrain_scene_unload) \
    X(terrain_scene_placed) \
    X(model_skeleton) \
    X(pose_record) \
    X(pose_anim) \
    X(pose_bind) \
    X(pose_callback) \
    X(blend_clear) \
    X(blend_begin) \
    X(blend_add) \
    X(blend_weight) \
    X(blend_end) \
    X(blend_callback) \
    X(blend_apply) \
    X(blend_result) \
    X(apply_material_anim) \
    X(apply_bone_visibility_anim) \
    X(check_applied_anim) \
    X(check_bone_world) \
    X(frame_begin) \
    X(group_state) \
    X(frame_end) \
    X(mirror_draw) \
    X(cmp_config) \
    X(cmp_game_target) \
    X(cmp_game_done) \
    X(status)
#define HR_HOST_API_FIELD_(n) __typeof__(hr_host_##n) *n;
typedef struct hr_host_api {
    uint32_t size;   /* sizeof(hr_host_api) */
    HR_HOST_API(HR_HOST_API_FIELD_)
} hr_host_api;
/* What the module calls in the executable: X(return type, name, (parameters), (arguments)) */
#define HR_HOST_EXE_IMPORTS(X)                                                                                        \
    X(void, hr_host_register, (const hr_host_api *api), (api))   /* the module's table, at its load */                \
    X(void, hr_host_log, (const char *line), (line))             /* one line to the run's log, from any thread */

#ifdef __cplusplus
}
#endif
#endif
