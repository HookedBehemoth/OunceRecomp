#pragma once

#include "engine/engine_Boundary.h"
#include "agl/agl_Draw.h"
#include "agl/agl_DrawContext.h"
#include "agl/agl_DrawHolder.h"
#include "agl/agl_DynamicTextureAllocator.h"
#include "agl/agl_OcclusionDepth.h"
#include "agl/agl_RenderTarget.h"
#include "agl/agl_SystemPrograms.h"
#include "engine/engine_Calls.h"
#include "vk/vk_Buffer.h"

// agl's drawing calls recorded into the holder's NVN command buffer. The same calls declared with their classes are what
// hr's own drawing takes instead

namespace sead {
struct ProjectionRoot;
struct CameraRoot;
}  // namespace sead

namespace agl::lyr {
struct LayerStep;
}  // namespace agl::lyr

namespace agl::record {

/// The state a draw state starts with (f_802a2bf0)
GUEST_REPLACE(draw_state_init) void Initialize(DrawState& state);
GUEST_REPLACE(draw_state_blend) void Apply(const DrawState& state, DrawHolder& holder);
/// Parts of it: the blending without its color, the color mask, the depth and stencil tests
void ApplyBlend(const DrawState& state, DrawHolder& holder);       // draw_state_blend_only
void ApplyColorMask(const DrawState& state, DrawHolder& holder);   // draw_state_color_mask
GUEST_REPLACE(draw_state_depth) void ApplyDepth(const DrawState& state, DrawHolder& holder);   // draw_state_depth

/// The program, made or resolved first when it is out of date, and the constants it asks for (shader_program_bind)
GUEST_REPLACE(shader_program_bind) void BindProgram(const ShaderProgram& program, DrawHolder& holder);
/// Resolves a program's locations when the word is set; true when it did (f_80654cc0)
GUEST_REPLACE(shader_program_resolve_dirty) bool ResolveProgram(u32& dirty, const ShaderProgram& program);
/// The texture at a program's texture slot; false when the program or the sampler has none (shader_program_texture_bind)
GUEST_REPLACE(shader_program_texture_bind) bool BindTexture(const ShaderProgram& program, DrawHolder& holder, u32 slot, TextureSampler& sampler);
/// The same at a location
bool BindTextureAt(DrawHolder& holder, u32 location, TextureSampler& sampler);
/// An element of a block's current copy at a location; false for no location (ubo_object_bind_uniform, ubo_object_bind)
GUEST_REPLACE(ubo_object_bind) bool BindBlock(const UniformBlock& block, DrawHolder& holder, u32 location, s32 element);
/// The same with the location read from where it is kept (ubo_object_bind_uniform)
GUEST_REPLACE(ubo_object_bind_uniform) bool BindBlockAt(const UniformBlock& block, DrawHolder& holder, const u32& location, s32 element);
/// A range of the block's memory, from a base address and an offset, at a location by the block's bind; false for no
/// location (agl_block_range_bind)
GUEST_REPLACE(agl_block_range_bind) bool BindBlockRange(const UniformBlock& block, DrawHolder& holder, const u64& baseAddress,
                                                        u32 location, u32 offset, u64 size);

/// What drawing with the depth grid binds (depth_grid_pass_bind)
struct DepthGridBlocks {
    static constexpr s32 AllViews = -1;

    u8 reserved0000[0x2a98] = {};
    UniformBlock constants;   // +0x2a98: at uniform slot 0
    UniformBlock grid;        // +0x2b20: at storage slot 0
    u8 reserved2ba8[8] = {};
    struct View {
        UniformBlock block;
        u8 reserved88[8] = {};
    } views[1];               // +0x2bb0: by the view (how many is not known), at storage slot 1

    GUEST_REPLACE(depth_grid_pass_bind) void Bind(DrawHolder& holder, const ShaderProgram& program, s32 view) const;
};
static_assert(NN_OFFSETOF(DepthGridBlocks, constants) == 0x2a98);
static_assert(NN_OFFSETOF(DepthGridBlocks, grid) == 0x2b20);
static_assert(NN_OFFSETOF(DepthGridBlocks, views) == 0x2bb0);
static_assert(sizeof(DepthGridBlocks::View) == 0x90);

/// The viewport's rectangle as scissor and viewport, and its depth range (draw_viewport_scissor)
GUEST_REPLACE(draw_viewport_scissor) void SetViewport(const Viewport& viewport, DrawHolder& holder, const RenderBuffer& buffer);

/// The same where the game's code does it in place (a cube's face)
void SetPlainViewport(const Viewport& viewport, DrawHolder& holder, const RenderBuffer& buffer);

/// The rectangle as viewport alone, and its depth range (agl_viewport_set)
GUEST_REPLACE(agl_viewport_set) void SetViewportAlone(const Viewport& viewport, DrawHolder& holder, const RenderBuffer& buffer);

/// The rectangle as scissor alone
GUEST_REPLACE(agl_scissor_set) void SetScissor(const Viewport& viewport, DrawHolder& holder, const RenderBuffer& buffer);

/// The target becomes the holder's; the one before ends (draw_target_push)
GUEST_REPLACE(draw_target_push) void PushTarget(DrawHolder& holder, RenderBuffer& target, const char* pName);
/// A buffer of targets, or the window's, becomes the holder's target again
void BeginBuffer(DrawHolder& holder, void* pBuffer);
/// The holder's target ends, and the one under it begins again (draw_target_end)
void PopTarget(DrawHolder& holder);
/// The same as a target's own function, which does not read the target (draw_target_end)
GUEST_REPLACE(draw_target_end) void PopTarget(const RenderBuffer& target, DrawHolder& holder);
/// The functions of the engine's viewport class: the game calls a viewport's through them
u64 GetViewportVirtuals();
/// The whole area of a target of this size
Viewport MakeViewport(f32 width, f32 height);
Viewport MakeViewport(const RenderBuffer& buffer);
/// A viewport of the rectangle from the corner at (x, y) (f_80dd9840)
inline Viewport MakeRectangle(f32 x, f32 y, f32 width, f32 height) {
    const f32 x1 = width + x;
    const f32 y1 = height + y;
    Viewport viewport;
    viewport.vtable = GetViewportVirtuals();
    viewport.bounds.x0 = x1 <= x ? x1 : x;
    viewport.bounds.y0 = y1 <= y ? y1 : y;
    viewport.bounds.x1 = x1 <= x ? x : x1;
    viewport.bounds.y1 = y1 <= y ? y : y1;
    viewport.bounds.mode = s_ViewportMode;
    viewport.bounds.depthNear = 0.0f;
    viewport.bounds.depthFar = 1.0f;
    return viewport;
}

namespace TargetFlag {
constexpr u32 ClearDepthToZero = 1u << 10;   // a depth target's first clear: to 0, not 1
}  // namespace TargetFlag
/// The NVN view of a color target, made when it is out of date
void UpdateTargetView(RenderTargetColor& target);
namespace KeepFlag {
constexpr u32 Depth = 3u << 8;   // (bit t: color target t is not cleared at its first use, only marked used)
}  // namespace KeepFlag
/// The buffer's targets are the ones drawn to; those used for the first time are cleared (draw_set_render_targets)
GUEST_REPLACE(draw_set_render_targets) void SetTargets(const RenderBuffer& buffer, DrawHolder& holder, u32 flags, u32 keep);
/// The buffer pushed and its targets set (f_809ebaf0)
void BeginTargets(RenderBuffer& buffer, DrawHolder& holder, u32 flags);
/// The same as the game's function, which has a parameter before the flags it does not read (draw_targets_begin)
GUEST_REPLACE(draw_targets_begin) void BeginTargets(RenderBuffer& buffer, DrawHolder& holder, const void* pUnused, u32 flags);
/// The same with no flags (pass_set_rt_b, a target's own function)
GUEST_REPLACE(pass_set_rt_b) void BeginTargets(RenderBuffer& buffer, DrawHolder& holder);
/// A viewport's corner in the buffer, as the device is turned
struct ViewportCorner {
    f32 left;
    f32 top;
};
ViewportCorner CalcTurnedCorner(const Viewport& viewport, const RenderBuffer& buffer);
/// Whether the viewport lies on its side: its width goes down the buffer
bool IsTurned(const Viewport& viewport);
namespace ClearFlag {
constexpr u32 Color = 1u << 0;
constexpr u32 Depth = 1u << 1;
constexpr u32 Stencil = 1u << 2;
}  // namespace ClearFlag
/// Clears the viewport's part of a color target, and of the depth target (pass_clear_helper). ClearFlag
GUEST_REPLACE(pass_clear_helper) void ClearTarget(const RenderBuffer& buffer, DrawHolder& holder, s32 index, u32 flags, const f32* pColor,
                                                 s32 stencil, const Viewport& viewport, f32 depth);
/// The same on the targets as they are bound, with no viewport (ClearFlag); a target the buffer lacks is not cleared
GUEST_REPLACE(render_buffer_clear_bound) void ClearBoundTarget(f32 depth, const RenderBuffer& buffer, DrawHolder& holder, s32 index, u32 flags,
                                                               const f32* pColor, s32 stencil);
/// The buffer pushed and its targets set and cleared (pass_rt_setup). clearFlags: a bit for each color target, then the
/// depth's and the stencil's
GUEST_REPLACE(pass_rt_setup) void SetUpTargets(RenderBuffer& buffer, DrawHolder& holder, const Viewport& viewport, u32 flags, u32 clearFlags,
                  const RenderBufferClearValues& values);
/// What drawing a view needs of it: its viewport and its targets
struct ViewTargets {
    struct Options {
        u8 reserved000[0x46a] = {};
        u8 flags = 0;   // +0x46a
        static constexpr u8 Flag_ClearDepthToZero = 1u << 2;
    };
    static_assert(NN_OFFSETOF(Options, flags) == 0x46a);

    u8 reserved000[0x18] = {};
    const Options* pOptions = nullptr;     // +0x018
    u8 reserved020[0x500] = {};
    RenderBuffer* pBuffer = nullptr;       // +0x520: null: nothing to do
    const Viewport* pViewport = nullptr;   // +0x528
};
static_assert(NN_OFFSETOF(ViewTargets, pOptions) == 0x18);
static_assert(NN_OFFSETOF(ViewTargets, pBuffer) == 0x520);
GUEST_REPLACE(draw_viewport) void BeginView(const ViewTargets& view, DrawHolder& holder);
void BeginView(RenderBuffer* pBuffer, DrawHolder& holder, const Viewport* pViewport, bool clearsToZero);

GUEST_REPLACE(agl_index_mesh_draw) void DrawIndices(const IndexStream& indices, DrawHolder& holder, nn::gfx::DrawPrimitive primitive,
                                                    u32 instances);
GUEST_REPLACE(agl_vertex_array_buffers_bind) void BindVertexBuffers(const VertexArray& array, DrawHolder& holder);
GUEST_REPLACE(vertex_states_bind) void BindVertexStates(const VertexArray& array, DrawHolder& holder);

/// The constants of the whole system, which a program may ask for (its class is not known)
struct SystemConstants {
    u8 reserved00[0x38] = {};
    u64 size = 0;      // +0x38
    u8 reserved40[0x38] = {};
    u64 address = 0;   // +0x78
};
static_assert(NN_OFFSETOF(SystemConstants, size) == 0x38);
static_assert(NN_OFFSETOF(SystemConstants, address) == 0x78);
/// The engine's system constants
__attribute__((weak)) extern SystemConstants* s_pSystemConstants;

/// What a barrier waits for
struct BarrierStages {
    static constexpr u32 Primitives = 1u << 0;
    static constexpr u32 Fragments = 1u << 1;
    static constexpr u32 IndirectData = 1u << 2;   // (draw_barrier passes it on as is, agl_stage_barrier as indirect data)
    static constexpr u32 OrderMask = Primitives | Fragments | IndirectData;
    static constexpr u32 ZCull = 1u << 3;
    static constexpr u32 Shader_Primitives = 1u << 0;   // (shaderFlags)
    static constexpr u32 Shader_Indirect = 1u << 1;

    u32 flags = 0;
    u32 shaderFlags = 0;   // +0x04: what is to see a shader's writes (the buffer's barrier alone reads it)
};
static_assert(sizeof(BarrierStages) == 8);
/// What the barrier is for: without a pool there is nothing to wait for
GUEST_REPLACE(draw_barrier) void Barrier(const GPUMemAddress& address, DrawHolder& holder, const BarrierStages& stages);
inline void Barrier(const TextureData& texture, DrawHolder& holder, const BarrierStages& stages) {
    Barrier(texture.memory, holder, stages);
}
/// A barrier for stage bits given by value (BarrierStages::flags; bit 2 orders indirect data here), none for 0
GUEST_REPLACE(agl_stage_barrier) void Barrier(DrawHolder& holder, u32 stages);
/// A barrier for both of the stages' words, whatever the targets
GUEST_REPLACE(agl_stages_barrier) void BarrierWithShaders(DrawHolder& holder, const BarrierStages& stages);
/// The bound compute program over the groups
GUEST_REPLACE(agl_compute_dispatch) void Dispatch(DrawHolder& holder, u32 groupsX, u32 groupsY, u32 groupsZ);
/// A dispatch of the groups a block's element holds, at the offset in it (agl_dispatch_indirect)
GUEST_REPLACE(agl_dispatch_indirect) void DispatchIndirect(DrawHolder& holder, const UniformBlock& block, s32 element, u64 offset);
/// The point size and the line width (the first argument is not read)
GUEST_REPLACE(agl_point_size_set) void SetPointSize(const void* pUnused, DrawHolder& holder, f32 size);
GUEST_REPLACE(agl_line_width_set) void SetLineWidth(const void* pUnused, DrawHolder& holder, f32 width);
/// Primitive restart at index 0xffff, or none: two virtual functions of the terrain's and the deformable models'
/// vertex stream tables (the first argument, their object, is not read)
GUEST_REPLACE(stream_primitive_restart_on) void EnablePrimitiveRestart(const void* pUnused, DrawHolder& holder);
GUEST_REPLACE(stream_primitive_restart_off) void DisablePrimitiveRestart(const void* pUnused, DrawHolder& holder);
/// A debug font's flags
enum class DebugFontFlag : u8 {
    BufferFull = 1u << 0,   // a print found its buffer full: its begin binds nothing, its prints draw nothing
};
/// What the debug fonts' classes share (sead's debug font managers; virtual +0x20 is a character's width, +0x38 the
/// begin before text is drawn, +0x40 the end, +0x48 a print)
struct GUEST_CLASS() DebugFontBase {
    const void* pVtable = nullptr;                // +0x00

    /// (the game calls DebugFont::BeginOwn itself when the slot holds it: the slot's call reaches the same port)
    GUEST_VIRTUAL(0x38) void Begin(DrawHolder& holder) const;
    /// (DebugFont's does nothing: the game skips the call then)
    GUEST_VIRTUAL(0x40) void End(DrawHolder& holder) const;
};
/// The debug text writer's font, which holds its program and a ring buffer of its prints' blocks (its class is not
/// named)
struct GUEST_CLASS() DebugFont : DebugFontBase {
    nn::gfx::Program program;                     // +0x08
    u8 reserved_0xa8[0x128 - 0xa8] = {};
    nn::gfx::DescriptorHandle textureHandle{};    // +0x128: the glyphs' texture, the fragment block's after the colour
    u8 reserved_0x130[0x460 - 0x130] = {};
    const char16_t* pGlyphCodes = nullptr;        // +0x460: glyph i's character, sorted from glyph 0x5e on
    vk::Buffer nativeBuffer = {};               // +0x468: the buffer of the prints' blocks
    u8* pBufferMemory = nullptr;                  // +0x498: its mapping
    DebugFontFlag flags = {};                     // +0x4a0
    u8 reserved_0x4a1[3] = {};
    u32 writtenSize = 0;                          // +0x4a4: the bytes taken from the ring so far
    u32 bufferSize = 0;                           // +0x4a8
    u32 inUseFrom = 0;                            // +0x4ac: the written size the GPU may still read from

    bool Has(DebugFontFlag flag) const { return (static_cast<u8>(flags) & static_cast<u8>(flag)) != 0; }
    /// The begin of its own class: the program on every graphics stage but compute, unless it is not to be bound
    GUEST_REPLACE(debug_font_begin) void BeginOwn(DrawHolder& holder) const;
    /// At most 128 characters of the text as quads in the colour (sead's DebugFontMgr print): their glyphs and pen
    /// positions and the matrix (projection * view * model) as the vertex block, the colour and the texture as the
    /// fragment block, both in the ring buffer
    GUEST_REPLACE(debug_font_print) void Print(DrawHolder& holder, sead::ProjectionRoot& projection, const sead::CameraRoot& camera,
                                               const nn::util::MatrixRowMajor4x3f& model, const nn::util::Float4& color,
                                               const char16_t* pText, s32 length);
};
static_assert(NN_OFFSETOF(DebugFont, program) == 0x08);
static_assert(NN_OFFSETOF(DebugFont, textureHandle) == 0x128);
static_assert(NN_OFFSETOF(DebugFont, pGlyphCodes) == 0x460);
static_assert(NN_OFFSETOF(DebugFont, pBufferMemory) == 0x498);
static_assert(NN_OFFSETOF(DebugFont, flags) == 0x4a0);
static_assert(NN_OFFSETOF(DebugFont, inUseFrom) == 0x4ac);

/// The default debug font: another class than DebugFont, its ring 8 bytes lower and the written size at the last frame's
/// end after it, which the frame's end moves (frame_proc_draw; the class is not named)
struct DefaultDebugFont : DebugFontBase {
    u8 reserved_0x8[0x498 - 0x8] = {};
    DebugFontFlag flags = {};                     // +0x498
    u8 reserved_0x499[3] = {};
    u32 writtenSize = 0;                          // +0x49c: the bytes taken from the ring so far
    u32 bufferSize = 0;                           // +0x4a0
    u32 inUseFrom = 0;                            // +0x4a4: the written size the GPU may still read from
    u32 frameEndSize = 0;                         // +0x4a8: the written size at the last frame's end
};
static_assert(NN_OFFSETOF(DefaultDebugFont, flags) == 0x498);
static_assert(NN_OFFSETOF(DefaultDebugFont, frameEndSize) == 0x4a8);

/// The font set in place of the default one (none: the default), and the default (sead's debug font managers'
/// instances)
__attribute__((weak)) extern const DebugFont* const s_pDebugFont;
__attribute__((weak)) extern DefaultDebugFont* const s_pDefaultDebugFont;
/// The debug text's font, as the text writer takes it
inline const DebugFontBase& GetDebugFont() {
    if (s_pDebugFont != nullptr) return *s_pDebugFont;
    return *s_pDefaultDebugFont;
}
/// A game object that draws debug text in a layer's step (its class is not named, its fields are not known)
struct DebugTextDrawer {
    /// Its step with no prints left in it (its virtual +0x88): the step's viewport, then the debug font begun and ended
    GUEST_REPLACE(debug_text_step_draw) void DrawStep(const lyr::LayerStep* const& pStep) const;
};

/// The debug text writer, as far as its drawing goes
struct TextWriter {
    u8 reserved_0x00[0x20] = {};
    DebugFont* pFont = nullptr;                   // +0x20
    u8 reserved_0x28[0x6c - 0x28] = {};
    bool beginsEachPrint = false;                 // +0x6c: each print begins and ends the font itself
    u8 reserved_0x6d[3] = {};
    DrawHolder* pHolder = nullptr;                // +0x70
};
static_assert(NN_OFFSETOF(TextWriter, pFont) == 0x20);
static_assert(NN_OFFSETOF(TextWriter, beginsEachPrint) == 0x6c);
static_assert(NN_OFFSETOF(TextWriter, pHolder) == 0x70);
/// Begins its font once for the prints that follow
GUEST_REPLACE(text_writer_begin) void BeginDraw(TextWriter& writer);
/// The same for a buffer's targets, with the stages' shader flags: without a target there is nothing to wait for
GUEST_REPLACE(agl_buffer_barrier) void Barrier(const RenderBuffer& buffer, DrawHolder& holder, const BarrierStages& stages);
/// The shapes the system keeps, and its own programs
const PrimitiveShapeMeshes& GetShapeMeshes();
const PrimitiveShapeVertexArrays& GetShapeVertexArrays();
inline const SystemPrograms& GetSystemPrograms() { return *s_pSystemPrograms; }
inline const ShaderProgram& GetSystemProgram(SystemShaderProgram index) {
    return *GetSystemPrograms().programs.data()[static_cast<s32>(index)];
}
inline const ShaderProgramVariations& GetSystemProgramVariations(SystemShaderProgram index) {
    return *GetSystemProgram(index).pVariations;
}

/// After a dispatch that wrote the block (the block's own virtual function)
void Barrier(const ShaderStorageBlock& block, DrawHolder& holder, const ShaderStorageBlock::BarrierOption& option);
/// Before the block is read as a draw's or dispatch's arguments
void FlushForRead(DrawHolder& holder, const ShaderStorageBlock& block);

}  // namespace agl::record
